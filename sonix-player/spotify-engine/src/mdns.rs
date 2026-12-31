// The player's line in the phone's list of devices: one service, announced and answered
// for over multicast DNS (RFC 6762). IPv4 only, like the player's kernel.
use std::{io, net::{Ipv4Addr, SocketAddr, SocketAddrV4, UdpSocket}, sync::Arc, time::Duration};
use socket2::{Domain, Protocol, Socket, Type};
use tokio::task::JoinSet;

const PORT: u16 = 5353;
const GROUP: Ipv4Addr = Ipv4Addr::new(224, 0, 0, 251);
const SERVICE: &str = "_spotify-connect._tcp.local";
const EVERYTHING: &str = "_services._dns-sd._udp.local";
const TTL: u32 = 120;
const A: u16 = 1;
const PTR: u16 = 12;
const TXT: u16 = 16;
const SRV: u16 = 33;
const ANY: u16 = 255;

// The address the network knows the player by; it may change while the page is open.
fn address() -> io::Result<Ipv4Addr> {
    let probe = UdpSocket::bind((Ipv4Addr::UNSPECIFIED, 0))?; probe.connect((GROUP, PORT))?;
    match probe.local_addr()? { SocketAddr::V4(own) if !own.ip().is_unspecified() => Ok(*own.ip()), _ => Err(io::ErrorKind::AddrNotAvailable.into()) }
}

struct Names { instance: String, host: String, port: u16 }
#[derive(Default, PartialEq, Debug)]
struct Wanted { everything: bool, service: bool, instance: bool, host: bool, directly: bool }
impl Wanted { fn anything(&self) -> bool { self.everything || self.service || self.instance || self.host } }

// The name at `at` in lower case without the last dot, and where the packet goes on.
fn read_name(packet: &[u8], mut at: usize) -> Option<(String, usize)> {
    let (mut name, mut after, mut jumps) = (Vec::new(), None, 0);
    loop {
        let length = *packet.get(at)? as usize;
        match length {
            0 => return Some((String::from_utf8_lossy(&name).to_lowercase(), after.unwrap_or(at + 1))),
            1..=63 => {
                if !name.is_empty() { name.push(b'.'); }
                name.extend_from_slice(packet.get(at + 1..at + 1 + length)?);
                if name.len() > 255 { return None; }
                at += 1 + length;
            },
            192..=255 => {
                after.get_or_insert(at + 2); jumps += 1;
                if jumps > 16 { return None; }
                at = (length & 63) << 8 | *packet.get(at + 1)? as usize;
            },
            _ => return None,
        }
    }
}

fn number(packet: &[u8], at: usize) -> Option<u16> { Some(u16::from_be_bytes(packet.get(at..at + 2)?.try_into().ok()?)) }

impl Names {
    fn asked(&self, packet: &[u8]) -> Wanted {
        let mut wanted = Wanted::default();
        if number(packet, 2).is_none_or(|flags| flags & 0xf800 != 0) { return wanted; } // an answer, not a question
        let mut at = 12;
        for _ in 0..number(packet, 4).unwrap_or(0).min(64) {
            let Some((name, next)) = read_name(packet, at) else { break; };
            let (Some(kind), Some(class)) = (number(packet, next), number(packet, next + 2)) else { break; };
            at = next + 4;
            let is = |kinds: &[u16]| kind == ANY || kinds.contains(&kind);
            let before = wanted.anything();
            wanted.everything |= name == EVERYTHING && is(&[PTR]);
            wanted.service |= name == SERVICE && is(&[PTR]);
            wanted.instance |= name == format!("{}.{SERVICE}", self.instance).to_lowercase() && is(&[SRV, TXT]);
            wanted.host |= name == format!("{}.local", self.host).to_lowercase() && is(&[A]);
            wanted.directly |= wanted.anything() && (!before || wanted.directly) && class & 0x8000 != 0;
        }
        wanted
    }

    fn answer(&self, id: u16, wanted: &Wanted, own: Ipv4Addr, ttl: u32) -> Vec<u8> {
        fn name(out: &mut Vec<u8>, first: &str, rest: &str) {
            for label in std::iter::once(first).chain(rest.split('.')).filter(|label| !label.is_empty()) { out.push(label.len() as u8); out.extend(label.as_bytes()); }
            out.push(0);
        }
        let mut records: Vec<Vec<u8>> = Vec::new();
        let mut add = |first: &str, rest: &str, kind: u16, shared: bool, data: Vec<u8>| {
            let mut out = Vec::new(); name(&mut out, first, rest);
            out.extend(kind.to_be_bytes()); out.extend((if shared { 1u16 } else { 0x8001 }).to_be_bytes()); out.extend(ttl.to_be_bytes());
            out.extend((data.len() as u16).to_be_bytes()); out.extend(data); records.push(out);
        };
        if wanted.service { let mut data = Vec::new(); name(&mut data, &self.instance, SERVICE); add("", SERVICE, PTR, true, data); }
        if wanted.service || wanted.instance {
            let mut data = [0, 0, 0, 0].to_vec(); data.extend(self.port.to_be_bytes()); name(&mut data, &self.host, "local"); add(&self.instance, SERVICE, SRV, false, data);
            let mut data = Vec::new(); for text in ["VERSION=1.0", "CPath=/"] { data.push(text.len() as u8); data.extend(text.as_bytes()); } add(&self.instance, SERVICE, TXT, false, data);
        }
        if wanted.service || wanted.instance || wanted.host { add(&self.host, "local", A, false, own.octets().to_vec()); }
        if wanted.everything { let mut data = Vec::new(); name(&mut data, "", SERVICE); add("", EVERYTHING, PTR, true, data); }
        let mut packet = Vec::new();
        for field in [id, 0x8400, 0, records.len() as u16, 0, 0] { packet.extend(field.to_be_bytes()); }
        packet.extend(records.concat()); packet
    }
}

// Listed for as long as this lives; says goodbye when it goes.
pub struct Listed { socket: Arc<UdpSocket>, names: Arc<Names>, _task: JoinSet<()> }

const ALL: Wanted = Wanted { everything:false, service:true, instance:true, host:true, directly:false };
fn tell(socket: &UdpSocket, names: &Names, ttl: u32) {
    if let Ok(own) = address() { let _ = socket.send_to(&names.answer(0, &ALL, own, ttl), (GROUP, PORT)); }
}

impl Listed {
    pub fn new(instance: &str, host: &str, port: u16) -> io::Result<Self> {
        let own = address()?;
        let socket = Socket::new(Domain::IPV4, Type::DGRAM, Some(Protocol::UDP))?;
        // AirPlay's responder and the player's own hold the same port.
        socket.set_reuse_address(true)?; let _ = socket.set_reuse_port(true); socket.set_nonblocking(true)?;
        socket.bind(&SocketAddrV4::new(Ipv4Addr::UNSPECIFIED, PORT).into())?;
        socket.join_multicast_v4(&GROUP, &own)?; socket.set_multicast_if_v4(&own)?; socket.set_multicast_ttl_v4(255)?;
        let socket: UdpSocket = socket.into();
        let listening = tokio::net::UdpSocket::from_std(socket.try_clone()?)?;
        let (socket, names) = (Arc::new(socket), Arc::new(Names { instance:instance.into(), host:host.into(), port }));
        let mut task = JoinSet::new();
        let (sending, known) = (socket.clone(), names.clone());
        task.spawn(async move {
            let answering = async {
                let mut packet = [0u8; 9000];
                loop {
                    let Ok((count, from)) = listening.recv_from(&mut packet).await else { tokio::time::sleep(Duration::from_millis(100)).await; continue; };
                    let wanted = known.asked(&packet[..count]);
                    if !wanted.anything() { continue; }
                    let Ok(own) = address() else { continue; };
                    // Whoever does not listen to the group is answered in person.
                    if from.port() != PORT { let _ = sending.send_to(&known.answer(number(&packet, 0).unwrap_or(0), &wanted, own, 10), from); continue; }
                    let answer = known.answer(0, &wanted, own, TTL);
                    if wanted.directly { let _ = sending.send_to(&answer, from); }
                    let _ = sending.send_to(&answer, (GROUP, PORT));
                }
            };
            let announcing = async { for wait in [0, 1, 2, 4] { tokio::time::sleep(Duration::from_secs(wait)).await; tell(&sending, &known, TTL); } std::future::pending::<()>().await };
            tokio::join!(answering, announcing);
        });
        Ok(Self { socket, names, _task:task })
    }
}

impl Drop for Listed { fn drop(&mut self) { tell(&self.socket, &self.names, 0); } }

#[cfg(test)]
mod tests {
    use super::*;
    fn names() -> Names { Names { instance:"Sonix R1".into(), host:"sonix-00112233".into(), port:4070 } }
    fn question(items: &[(&str, u16, u16)]) -> Vec<u8> {
        let mut packet = Vec::new(); for field in [7u16, 0, items.len() as u16, 0, 0, 0] { packet.extend(field.to_be_bytes()); }
        for (name, kind, class) in items { for label in name.split('.') { packet.push(label.len() as u8); packet.extend(label.as_bytes()); } packet.push(0); packet.extend(kind.to_be_bytes()); packet.extend(class.to_be_bytes()); }
        packet
    }

    #[test] fn only_its_own_names_are_answered_for() {
        let names = names();
        assert_eq!(names.asked(&question(&[(SERVICE, PTR, 1)])), Wanted { service:true, ..Default::default() });
        assert_eq!(names.asked(&question(&[("_Spotify-Connect._TCP.local", ANY, 0x8001)])), Wanted { service:true, directly:true, ..Default::default() });
        assert_eq!(names.asked(&question(&[("sonix r1._spotify-connect._tcp.local", SRV, 1), ("SONIX-00112233.local", A, 1)])), Wanted { instance:true, host:true, ..Default::default() });
        assert_eq!(names.asked(&question(&[(EVERYTHING, PTR, 1)])), Wanted { everything:true, ..Default::default() });
        for (name, kind) in [("_raop._tcp.local", PTR), (SERVICE, SRV), ("sonix-00112233.local", 28), ("other.local", A), ("local", ANY)] { assert!(!names.asked(&question(&[(name, kind, 1)])).anything(), "{name}"); }
        // A name that points back into the first question.
        let mut packed = question(&[("_raop._tcp.local", PTR, 1)]); packed[5] = 2;
        packed.extend(b"\x10_spotify-connect\xc0\x12\x00\x0c\x00\x01");
        assert_eq!(names.asked(&packed), Wanted { service:true, ..Default::default() });
    }

    #[test] fn broken_packets_are_nothing() {
        let names = names(); let good = question(&[(SERVICE, PTR, 1)]);
        for cut in 0..good.len() { assert!(!names.asked(&good[..cut]).anything()); }
        let mut answer = good.clone(); answer[2] = 0x84; assert!(!names.asked(&answer).anything());
        let mut circle = question(&[]); circle[5] = 1; circle.extend([0xc0, 12, 0, 12, 0, 1]); assert!(!names.asked(&circle).anything());
        let mut wild = question(&[]); wild[5] = 1; wild.extend([0xff, 0xff, 0, 12, 0, 1]); assert!(!names.asked(&wild).anything());
        let mut long = question(&[]); long[5] = 1; for _ in 0..6 { long.push(63); long.extend([b'a'; 63]); } long.push(0); assert!(!names.asked(&long).anything());
    }

    #[test] fn the_answer_leads_from_the_service_to_the_address() {
        let packet = names().answer(0, &ALL, Ipv4Addr::new(192, 168, 1, 7), TTL);
        assert_eq!((number(&packet, 2), number(&packet, 6)), (Some(0x8400), Some(4)));
        let mut at = 12; let mut found = Vec::new();
        while at < packet.len() {
            let (name, next) = read_name(&packet, at).unwrap();
            let length = number(&packet, next + 8).unwrap() as usize;
            found.push((name, number(&packet, next).unwrap(), number(&packet, next + 2).unwrap(), next + 10)); at = next + 10 + length;
        }
        assert_eq!(at, packet.len());
        let instance = "sonix r1._spotify-connect._tcp.local";
        assert_eq!(found.iter().map(|(name, kind, class, _)| (name.as_str(), *kind, *class)).collect::<Vec<_>>(),
            [(SERVICE, PTR, 1), (instance, SRV, 0x8001), (instance, TXT, 0x8001), ("sonix-00112233.local", A, 0x8001)]);
        assert_eq!(read_name(&packet, found[0].3).unwrap().0, instance);
        assert_eq!((number(&packet, found[1].3 + 4), read_name(&packet, found[1].3 + 6).unwrap().0.as_str()), (Some(4070), "sonix-00112233.local"));
        assert_eq!(&packet[found[2].3..found[3].3 - 10 - 22], b"\x0bVERSION=1.0\x07CPath=/");
        assert_eq!(packet[found[3].3..], [192, 168, 1, 7]);
    }
}
