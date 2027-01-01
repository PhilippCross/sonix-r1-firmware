// Signing in from the phone. For as long as one request waits, the player is in the list
// of devices of the Spotify app ("Spotify Connect"); choosing it there hands over the
// account, sealed for this device. No password is typed or seen here.
//
// librespot-discovery does the same but listens on IPv6 only, and the player's kernel has
// none. The exchange below is its, over IPv4, and everything about it ends with the request.
use std::{collections::HashMap, convert::Infallible, net::Ipv4Addr, sync::Arc, time::Duration};
use aes::cipher::{KeyIvInit, StreamCipher};
use base64::{Engine as _, engine::general_purpose::STANDARD as BASE64};
use bytes::Bytes;
use hmac::{Hmac, Mac};
use http_body_util::{BodyExt, Full, Limited};
use hyper::{Method, Request, Response, StatusCode, body::Body};
use hyper_util::rt::TokioIo;
use librespot_core::{authentication::Credentials, diffie_hellman::DhLocalKeys};
use serde_json::json;
use sha1::{Digest, Sha1};
use crate::mdns::Listed;
use tokio::{net::TcpListener, sync::{Semaphore, mpsc}, task::JoinSet};

const BODY_MAX: usize = 16 * 1024;
const CLIENTS_MAX: usize = 8;

type Params = HashMap<String, String>;

struct Device { name: String, id: String, client: String, keys: DhLocalKeys, found: mpsc::Sender<Credentials> }

fn part(key: &[u8], label: &[u8]) -> Option<Vec<u8>> {
    let mut mac = Hmac::<Sha1>::new_from_slice(key).ok()?; mac.update(label);
    Some(mac.finalize().into_bytes().to_vec())
}

impl Device {
    fn info(&self) -> String {
        json!({"status":101,"statusString":"OK","spotifyError":0,"version":"2.9.0","deviceID":self.id,"deviceType":"Speaker",
            "remoteName":self.name,"publicKey":BASE64.encode(self.keys.public_key()),"brandDisplayName":"librespot","modelDisplayName":"librespot",
            "libraryVersion":librespot_core::version::SEMVER,"resolverVersion":"1","groupStatus":"NONE","tokenType":"default","clientID":self.client,
            "productID":0,"scope":"streaming","availability":"","supported_drm_media_formats":[],"supported_capabilities":1,
            "accountReq":"PREMIUM","activeUser":"","aliases":[]}).to_string()
    }

    // The account as the app sent it, or nothing for anything that does not fit together.
    fn open(&self, params: &Params) -> Option<Credentials> {
        let username = params.get("userName").filter(|name| !name.is_empty() && name.len() <= 256)?;
        let sealed = BASE64.decode(params.get("blob")?).ok()?;
        let theirs = BASE64.decode(params.get("clientKey")?).ok()?;
        if sealed.len() <= 16 + 20 || theirs.is_empty() || theirs.len() > 128 { return None; }
        let (iv, rest) = sealed.split_at(16);
        let (body, sum) = rest.split_at(rest.len() - 20);
        let base = Sha1::digest(self.keys.shared_secret(&theirs));
        let mut mac = Hmac::<Sha1>::new_from_slice(&part(&base[..16], b"checksum")?).ok()?; mac.update(body);
        mac.verify_slice(sum).ok()?;
        let mut blob = body.to_vec();
        ctr::Ctr128BE::<aes::Aes128>::new_from_slices(&part(&base[..16], b"encryption")?[..16], iv).ok()?.apply_keystream(&mut blob);
        // with_blob() counts on whole blocks and at least two of them.
        let inner = BASE64.decode(&blob).ok()?;
        if inner.len() < 32 || inner.len() % 16 != 0 { return None; }
        Credentials::with_blob(username, blob, &self.id).ok()
    }

    async fn answer<B>(&self, request: Request<B>) -> Response<Full<Bytes>> where B: Body + Unpin, B::Data: Send, B::Error: Into<Box<dyn std::error::Error + Send + Sync>> {
        let (head, body) = request.into_parts();
        let mut params: Params = form_urlencoded::parse(head.uri.query().unwrap_or_default().as_bytes()).into_owned().collect();
        let Ok(Ok(body)) = tokio::time::timeout(Duration::from_secs(5), Limited::new(body, BODY_MAX).collect()).await else { return status(StatusCode::BAD_REQUEST); };
        params.extend(form_urlencoded::parse(&body.to_bytes()).into_owned());
        match (&head.method, params.get("action").map(String::as_str)) {
            (&Method::GET, Some("getInfo")) => Response::new(Full::new(self.info().into())),
            (&Method::POST, Some("addUser")) => {
                let text = match self.open(&params) {
                    Some(credentials) => { let _ = self.found.try_send(credentials); json!({"status":101,"spotifyError":0,"statusString":"OK"}) },
                    None => json!({"status":102,"spotifyError":1,"statusString":"ERROR-MAC"}),
                };
                Response::new(Full::new(text.to_string().into()))
            },
            _ => status(StatusCode::NOT_FOUND),
        }
    }
}

fn status(code: StatusCode) -> Response<Full<Bytes>> { let mut response = Response::default(); *response.status_mut() = code; response }

// In the list of devices for as long as this lives.
pub struct Offer { found: mpsc::Receiver<Credentials>, port: u16, _tasks: JoinSet<()>, _listed: Option<Listed> }

impl Offer {
    pub async fn new(name: &str, id: &str, client: &str, announce: bool) -> Result<Self, &'static str> {
        let listener = TcpListener::bind((Ipv4Addr::UNSPECIFIED, 0)).await.map_err(|_| "signin_network")?;
        let port = listener.local_addr().map_err(|_| "signin_network")?.port();
        let (sender, found) = mpsc::channel(1);
        let device = Arc::new(Device { name:name.into(), id:id.into(), client:client.into(), keys:DhLocalKeys::random(&mut rand::rng()), found:sender });
        let mut tasks = JoinSet::new();
        tasks.spawn(async move {
            let room = Arc::new(Semaphore::new(CLIENTS_MAX));
            let mut clients = JoinSet::new();
            loop {
                tokio::select! {
                    accepted = listener.accept() => {
                        let Ok((stream, _)) = accepted else { tokio::time::sleep(Duration::from_millis(100)).await; continue; };
                        let Ok(permit) = room.clone().try_acquire_owned() else { continue; };
                        let device = device.clone();
                        clients.spawn(async move {
                            let _permit = permit;
                            let service = hyper::service::service_fn(move |request| { let device = device.clone(); async move { Ok::<_, Infallible>(device.answer(request).await) } });
                            let _ = tokio::time::timeout(Duration::from_secs(60), hyper::server::conn::http1::Builder::new().serve_connection(TokioIo::new(stream), service)).await;
                        });
                    },
                    _ = clients.join_next(), if !clients.is_empty() => {},
                }
            }
        });
        // The kernel's own host name is the same on every player.
        let listed = if announce { Some(Listed::new(name, &format!("sonix-{}", &id[..id.len().min(8)]), port).map_err(|_| "signin_network")?) } else { None };
        Ok(Self { found, port, _tasks:tasks, _listed:listed })
    }

    pub fn port(&self) -> u16 { self.port }
    pub async fn chosen(&mut self) -> Result<Credentials, &'static str> { self.found.recv().await.ok_or("signin_failed") }
}

// What the Spotify app does on its side, for the checks.
#[cfg(test)]
pub mod phone {
    use super::*;
    use aes::{Aes192, cipher::{BlockEncrypt, KeyInit, generic_array::GenericArray}};
    use tokio::{io::{AsyncReadExt, AsyncWriteExt}, net::TcpStream};

    // PBKDF2 with one block, spelled out so that the check brings no library of its own.
    fn blob_key(user: &str, device: &str) -> [u8; 24] {
        let secret = Sha1::digest(device.as_bytes());
        let round = |data: &[u8]| part(&secret, data).unwrap();
        let mut u = round(&[user.as_bytes(), &1u32.to_be_bytes()].concat());
        let mut sum = u.clone();
        for _ in 1..0x100 { u = round(&u); for (a, b) in sum.iter_mut().zip(&u) { *a ^= b; } }
        let mut key = [0u8; 24]; key[..20].copy_from_slice(&Sha1::digest(&sum)); key[20..].copy_from_slice(&20u32.to_be_bytes()); key
    }

    pub fn seal(user: &str, secret: &[u8], device: &str, public_key: &[u8]) -> (String, String) {
        let mut inner = vec![0x49, 1, b'x', 0x50, 1, 0x51, secret.len() as u8]; inner.extend(secret); inner.resize(inner.len().next_multiple_of(16).max(32), 0);
        for i in 16..inner.len() { inner[i] ^= inner[i - 16]; }
        let cipher = Aes192::new(GenericArray::from_slice(&blob_key(user, device)));
        for block in inner.chunks_exact_mut(16) { cipher.encrypt_block(GenericArray::from_mut_slice(block)); }
        let mut body = BASE64.encode(inner).into_bytes();
        let keys = DhLocalKeys::random(&mut rand::rng());
        let base = Sha1::digest(keys.shared_secret(public_key));
        let iv = [7u8; 16];
        ctr::Ctr128BE::<aes::Aes128>::new_from_slices(&part(&base[..16], b"encryption").unwrap()[..16], &iv).unwrap().apply_keystream(&mut body);
        let mut mac = <Hmac<Sha1> as Mac>::new_from_slice(&part(&base[..16], b"checksum").unwrap()).unwrap(); mac.update(&body);
        (BASE64.encode([&iv[..], &body, &mac.finalize().into_bytes()].concat()), BASE64.encode(keys.public_key()))
    }

    pub async fn http(port: u16, head: &str, body: &str) -> (u16, String) {
        let mut stream = TcpStream::connect((Ipv4Addr::LOCALHOST, port)).await.unwrap();
        stream.write_all(format!("{head} HTTP/1.1\r\nHost: player\r\nConnection: close\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: {}\r\n\r\n{body}", body.len()).as_bytes()).await.unwrap();
        let mut text = String::new(); let _ = stream.read_to_string(&mut text).await;
        (text.split(' ').nth(1).and_then(|code| code.parse().ok()).unwrap_or(0), text.split("\r\n\r\n").nth(1).unwrap_or_default().into())
    }

    pub async fn choose(port: u16, user: &str, secret: &[u8]) -> (u16, String) {
        let (_, info) = http(port, "GET /?action=getInfo", "").await;
        let info: serde_json::Value = serde_json::from_str(&info).unwrap();
        let (blob, key) = seal(user, secret, info["deviceID"].as_str().unwrap(), &BASE64.decode(info["publicKey"].as_str().unwrap()).unwrap());
        let form = form_urlencoded::Serializer::new(String::new()).append_pair("action", "addUser").append_pair("userName", user).append_pair("blob", &blob).append_pair("clientKey", &key).append_pair("tokenType", "default").finish();
        http(port, "POST /", &form).await
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const ID: &str = "00112233445566778899aabbccddeeff00112233";

    #[tokio::test]
    async fn the_app_finds_the_player_and_hands_over_the_account() {
        let mut offer = Offer::new("Sonix R1", ID, "client", false).await.unwrap();
        let (code, info) = phone::http(offer.port(), "GET /?action=getInfo", "").await;
        let info: serde_json::Value = serde_json::from_str(&info).unwrap();
        assert_eq!((code, info["remoteName"].as_str(), info["deviceID"].as_str(), info["status"].as_i64()), (200, Some("Sonix R1"), Some(ID), Some(101)));
        let (code, answer) = phone::choose(offer.port(), "слушатель", b"a stored secret").await;
        assert_eq!(code, 200); assert!(answer.contains("101"), "{answer}");
        let credentials = tokio::time::timeout(Duration::from_secs(1), offer.chosen()).await.unwrap().unwrap();
        assert_eq!(credentials.username.as_deref(), Some("слушатель"));
        assert_eq!(credentials.auth_data, b"a stored secret");
        assert_eq!(serde_json::to_value(&credentials).unwrap()["auth_type"], 1);
    }

    #[tokio::test]
    async fn nothing_malformed_gets_through_or_ends_the_offer() {
        let mut offer = Offer::new("Sonix R1", ID, "client", false).await.unwrap();
        let port = offer.port();
        assert_eq!(phone::http(port, "GET /", "").await.0, 404);
        assert_eq!(phone::http(port, "GET /?action=addUser", "").await.0, 404);
        assert_eq!(phone::http(port, "POST /", &"x".repeat(BODY_MAX + 1)).await.0, 400);
        let short = BASE64.encode([0u8; 36]); let long = BASE64.encode([1u8; 200]); let key = BASE64.encode([9u8; 96]);
        for (user, blob, key) in [("", &long, &key), ("u", &short, &key), ("u", &long, &key), ("u", &long, &BASE64.encode([1u8; 200])), ("u", &"%%%".into(), &key), ("u", &long, &String::new())] {
            let form = form_urlencoded::Serializer::new(String::new()).append_pair("action", "addUser").append_pair("userName", user).append_pair("blob", blob).append_pair("clientKey", key).finish();
            let (code, answer) = phone::http(port, "POST /", &form).await;
            assert_eq!(code, 200); assert!(answer.contains("ERROR-MAC"), "{answer}");
        }
        // Sealed properly, for some other device.
        let info: serde_json::Value = serde_json::from_str(&phone::http(port, "GET /?action=getInfo", "").await.1).unwrap();
        let (blob, key) = phone::seal("u", b"secret", "another device", &BASE64.decode(info["publicKey"].as_str().unwrap()).unwrap());
        let form = form_urlencoded::Serializer::new(String::new()).append_pair("action", "addUser").append_pair("userName", "u").append_pair("blob", &blob).append_pair("clientKey", &key).finish();
        let _ = phone::http(port, "POST /", &form).await;
        if let Ok(Ok(credentials)) = tokio::time::timeout(Duration::from_millis(100), offer.chosen()).await { assert_ne!(credentials.auth_data, b"secret"); }
        assert!(phone::choose(port, "u", b"secret").await.1.contains("101"));
        assert_eq!(offer.chosen().await.unwrap().auth_data, b"secret");
    }

    #[tokio::test]
    async fn the_player_is_gone_from_the_network_when_the_offer_ends() {
        let offer = Offer::new("Sonix R1", ID, "client", false).await.unwrap();
        let port = offer.port(); drop(offer);
        tokio::time::sleep(Duration::from_millis(50)).await;
        assert!(tokio::net::TcpStream::connect((Ipv4Addr::LOCALHOST, port)).await.is_err());
    }
}
