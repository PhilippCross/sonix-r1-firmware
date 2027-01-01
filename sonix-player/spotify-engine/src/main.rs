// Protocol transport only: Sonix owns decoding, the queue, DSP and the DAC.
mod catalog;
mod transfer;
mod lifecycle;
mod mdns;
mod signin;

use std::{fs, os::unix::fs::{FileTypeExt, OpenOptionsExt, PermissionsExt}, path::{Path, PathBuf}, sync::{Arc, atomic::{AtomicBool, Ordering}}, time::Duration};
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use tokio::io::unix::AsyncFd;
use librespot_core::{cache::Cache, config::SessionConfig, Session};
use serde::Deserialize;
use serde_json::{Value, json};
use tokio::{io::{AsyncReadExt, AsyncWriteExt}, net::{UnixListener, UnixStream}, sync::{Mutex, Semaphore}};

const PROTOCOL: u32 = 1;
const REQUEST_MAX: usize = 8192;
const RESPONSE_MAX: usize = 128 * 1024;
const REQUEST_TIMEOUT: Duration = Duration::from_secs(20);
const SIGNIN_TIMEOUT: Duration = Duration::from_secs(5 * 60);
const SIGNIN_FOLDER: &str = "signin";

#[derive(Default, Deserialize)]
#[serde(deny_unknown_fields)]
struct Request {
    op: String,
    #[serde(default)] id: String,
    #[serde(default)] query: String,
    #[serde(default)] offset: usize,
    #[serde(default = "default_bitrate")] bitrate: u16,
    #[serde(default)] cursor: Option<catalog::Cursor>,
}
fn default_bitrate() -> u16 { 160 }
struct Args { socket: PathBuf, credentials: PathBuf, parent: Option<OwnedFd> }
struct App {
    args: Args,
    session: Mutex<Option<Session>>,
    catalog: Mutex<catalog::Cursor>,
    browsing: Mutex<()>,
    signing: Mutex<()>,
    streams: Arc<Semaphore>,
    activity: Arc<lifecycle::Activity>,
    exiting: tokio::sync::Notify,
}
fn failure(reason: &'static str) -> Value { json!({"ok":false,"protocol":PROTOCOL,"error":reason}) }

// librespot ends the whole process when it learns that the account is not Premium. Whoever
// is waiting for an answer at that moment still gets one: the reason.
static LEAVING: AtomicBool = AtomicBool::new(false);
static WAITING: std::sync::Mutex<Vec<RawFd>> = std::sync::Mutex::new(Vec::new());
struct Waiting(RawFd);
impl Waiting {
    fn new(stream: &UnixStream) -> Self { let fd = stream.as_raw_fd(); WAITING.lock().unwrap().push(fd); Self(fd) }
}
impl Drop for Waiting {
    fn drop(&mut self) { WAITING.lock().unwrap().retain(|fd| *fd != self.0); }
}
extern "C" fn ended_by_library() {
    if LEAVING.load(Ordering::Relaxed) { return; }
    let Ok(waiting) = WAITING.try_lock() else { return; };
    let line = format!("{}\n", failure("premium_required"));
    for fd in waiting.iter() { unsafe { libc::send(*fd, line.as_ptr().cast(), line.len(), libc::MSG_NOSIGNAL | libc::MSG_DONTWAIT); } }
}

// The account's kind comes a moment after the connection.
async fn account_known(session: &Session, patience: Duration) {
    let _ = tokio::time::timeout(patience, async { while session.get_user_attribute("type").is_none() { tokio::time::sleep(Duration::from_millis(50)).await; } }).await;
}

// The same device every time, instead of a new one in the account at every start.
fn device_id(folder: &Path) -> String {
    let path = folder.join("device");
    if let Ok(id) = fs::read_to_string(&path) { if id.len() == 40 && id.bytes().all(|b| b.is_ascii_hexdigit()) { return id; } }
    let id: String = rand::random::<[u8; 20]>().iter().map(|b| format!("{b:02x}")).collect();
    if let Ok(mut file) = fs::OpenOptions::new().write(true).create(true).truncate(true).mode(0o600).open(&path) { let _ = std::io::Write::write_all(&mut file, id.as_bytes()); }
    id
}

impl App {
    async fn session(&self) -> Result<Session, &'static str> {
        let mut current = self.session.lock().await;
        if let Some(session) = current.as_ref() { if !session.is_invalid() { return Ok(session.clone()); } }
        if let Some(old) = current.take() { old.shutdown(); }
        let directory = fs::symlink_metadata(&self.args.credentials).map_err(|_| "auth_required")?;
        let metadata = fs::symlink_metadata(self.args.credentials.join("credentials.json")).map_err(|_| "auth_required")?;
        if !directory.is_dir() || directory.permissions().mode() & 0o077 != 0 || !metadata.is_file() || metadata.permissions().mode() & 0o077 != 0 { return Err("private_credentials_required"); }
        let cache = Cache::new(Some(&self.args.credentials),None::<&PathBuf>,None::<&PathBuf>,None).map_err(|_| "auth_required")?;
        let credentials = cache.credentials().ok_or("auth_required")?;
        let session = Session::new(SessionConfig { autoplay:Some(false), device_id:device_id(&self.args.credentials), ..Default::default() },Some(cache));
        if !matches!(tokio::time::timeout(Duration::from_secs(15),session.connect(credentials,false)).await,Ok(Ok(()))) {
            session.shutdown(); return Err("connection_failed");
        }
        account_known(&session,Duration::from_secs(3)).await;
        if matches!(session.get_user_attribute("type").as_deref(),Some("free"|"open")) { session.shutdown(); return Err("premium_required"); }
        *current = Some(session.clone()); Ok(session)
    }

    // One request from the offer to the saved account. The steps go out as lines of their
    // own; whoever asked hangs up to stop it.
    async fn sign_in(&self, name: &str, stream: &mut UnixStream) -> Result<(), &'static str> {
        let _alone = self.signing.try_lock().map_err(|_| "busy")?;
        let folder = fs::symlink_metadata(&self.args.credentials).map_err(|_| "private_credentials_required")?;
        if !folder.is_dir() || folder.permissions().mode() & 0o077 != 0 { return Err("private_credentials_required"); }
        let id = device_id(&self.args.credentials);
        let config = SessionConfig { autoplay:Some(false), device_id:id.clone(), ..Default::default() };
        let mut offer = signin::Offer::new(name,&id,&config.client_id,!cfg!(test)).await?;
        reply(stream,&json!({"ok":true,"protocol":PROTOCOL,"step":"waiting","port":offer.port()})).await;
        let credentials = tokio::time::timeout(SIGNIN_TIMEOUT,offer.chosen()).await.map_err(|_| "signin_timeout")??;
        reply(stream,&json!({"ok":true,"protocol":PROTOCOL,"step":"checking"})).await;
        // The library writes what it was given for good; it goes live once it is known to work.
        let staging = self.args.credentials.join(SIGNIN_FOLDER);
        let _ = fs::remove_dir_all(&staging);
        let cache = Cache::new(Some(&staging),None::<&PathBuf>,None::<&PathBuf>,None).map_err(|_| "signin_failed")?;
        let session = Session::new(config,Some(cache));
        let connected = matches!(tokio::time::timeout(Duration::from_secs(30),session.connect(credentials,true)).await,Ok(Ok(())));
        if connected { account_known(&session,Duration::from_secs(8)).await; }
        let result = if !connected { Err("signin_failed") }
            else if session.get_user_attribute("type").is_some_and(|kind| kind != "premium") { Err("premium_required") }
            else { publish(&staging,&self.args.credentials) };
        let _ = fs::remove_dir_all(&staging);
        if result.is_err() { session.shutdown(); return result; }
        if let Some(old) = self.session.lock().await.replace(session) { old.shutdown(); }
        Ok(())
    }

    async fn request(&self, request: Request) -> Value {
        if request.op == "probe" { return json!({"ok":true,"protocol":PROTOCOL,"version":env!("CARGO_PKG_VERSION")}); }
        if request.op == "status" {
            let connected = self.session.try_lock().ok().and_then(|s| s.clone()).is_some_and(|s| !s.is_invalid());
            return json!({"ok":true,"protocol":PROTOCOL,"connected":connected});
        }
        if request.op == "keepalive" { let _busy = self.activity.begin(); return json!({"ok":true,"protocol":PROTOCOL}); }
        if !matches!(request.op.as_str(),"authenticate"|"track"|"playlists"|"liked"|"playlist"|"album"|"search") { return failure("invalid_request"); }
        let _busy = self.activity.begin();
        let _browse = match self.browsing.try_lock() { Ok(b) => b, Err(_) => return failure("busy") };
        let session = match self.session().await { Ok(s) => s, Err(e) => return failure(e) };
        if request.op == "authenticate" { return json!({"ok":true,"protocol":PROTOCOL}); }
        if request.op == "track" {
            return match catalog::track(&session,&request.id).await { Ok(item) => json!({"ok":true,"protocol":PROTOCOL,"item":item}), Err(e) => failure(e) };
        }
        if request.op == "playlists" {
            return match catalog::playlists(&session,request.offset).await {
                Ok((items,next,more)) => json!({"ok":true,"protocol":PROTOCOL,"items":items,"next_offset":next,"more":more}), Err(e) => failure(e)
            };
        }
        let uri = match request.op.as_str() {
            "liked" => format!("spotify:user:{}:collection",session.username()),
            "playlist"|"album" if catalog::valid_id(&request.id) => format!("spotify:{}:{}",request.op,request.id),
            "search" if !request.query.trim().is_empty() && request.query.len() <= 512 => {
                let query: String = request.query.bytes().map(|b| if b.is_ascii_alphanumeric() { (b as char).to_string() } else { format!("%{b:02X}") }).collect();
                format!("spotify:search:{query}")
            },
            _ => return failure("invalid_request"),
        };
        let mut cursor = self.catalog.lock().await;
        if let Some(checkpoint) = request.cursor {
            if !checkpoint.valid_for(&uri,request.offset) { return failure("invalid_cursor"); }
            *cursor = checkpoint;
        }
        match cursor.page(&session,&uri,request.offset).await {
            Ok((items,next,more)) => json!({"ok":true,"protocol":PROTOCOL,"items":items,"next_offset":next,"more":more,"cursor":cursor.checkpoint()}), Err(e) => failure(e)
        }
    }
}

fn publish(staging: &Path, folder: &Path) -> Result<(), &'static str> {
    let ready = staging.join("credentials.json");
    let work = || -> std::io::Result<()> {
        fs::set_permissions(&ready,fs::Permissions::from_mode(0o600))?;
        fs::File::open(&ready)?.sync_all()?;
        fs::rename(&ready,folder.join("credentials.json"))
    };
    work().map_err(|_| "signin_failed")
}

async fn hung_up(stream: &UnixStream) {
    let mut byte = [0u8;1];
    loop {
        if stream.readable().await.is_err() { return; }
        match stream.try_read(&mut byte) { Ok(0) => return, Ok(_) => {}, Err(error) if error.kind() == std::io::ErrorKind::WouldBlock => {}, Err(_) => return }
    }
}

async fn reply(stream: &mut UnixStream, response: &Value) {
    let mut bytes = serde_json::to_vec(response).unwrap_or_default();
    if bytes.len() > RESPONSE_MAX { bytes = serde_json::to_vec(&failure("response_limit")).unwrap(); }
    bytes.push(b'\n'); let _ = tokio::time::timeout(Duration::from_secs(2),stream.write_all(&bytes)).await;
}

async fn serve(mut stream: UnixStream, app: Arc<App>) {
    let mut bytes = Vec::with_capacity(1024);
    let read = async {
        let mut chunk = [0u8;1024];
        loop {
            let count = stream.read(&mut chunk).await?;
            if count == 0 { return Err(std::io::ErrorKind::UnexpectedEof.into()); }
            let end = chunk[..count].iter().position(|b| *b == b'\n').map(|i| i+1);
            bytes.extend_from_slice(&chunk[..end.unwrap_or(count)]);
            if bytes.len() > REQUEST_MAX { return Err(std::io::ErrorKind::InvalidData.into()); }
            if end.is_some() { return Ok::<_,std::io::Error>(()); }
        }
    };
    if !matches!(tokio::time::timeout(Duration::from_secs(2),read).await,Ok(Ok(()))) { return; }
    let request = match serde_json::from_slice::<Request>(&bytes) {
        Ok(request) => request, Err(_) => { reply(&mut stream,&failure("invalid_request")).await; return; }
    };
    if request.op == "quit" {
        reply(&mut stream,&json!({"ok":true,"protocol":PROTOCOL})).await;
        app.exiting.notify_one();
        return;
    }
    let waiting = Waiting::new(&stream);
    if request.op == "signin" {
        let name = request.query.trim();
        if name.is_empty() || name.len() > 60 || name.chars().any(|c| c.is_control() || c == '.') { reply(&mut stream,&failure("invalid_request")).await; return; }
        let _busy = app.activity.begin();
        // A second handle of the same connection: one side writes the steps, the other notices its end.
        let Ok(watched) = stream.into_std() else { return; };
        let Ok(copy) = watched.try_clone() else { return; };
        let (Ok(watched),Ok(mut stream)) = (UnixStream::from_std(watched),UnixStream::from_std(copy)) else { return; };
        let result = tokio::select! { result = app.sign_in(name,&mut stream) => result, _ = hung_up(&watched) => return };
        reply(&mut stream,&match result { Ok(()) => json!({"ok":true,"protocol":PROTOCOL,"step":"done"}), Err(error) => failure(error) }).await;
        return;
    }
    if request.op == "stream" {
        if !catalog::valid_id(&request.id) || !matches!(request.bitrate,96|160|320) || request.offset > i32::MAX as usize { reply(&mut stream,&failure("invalid_request")).await; return; }
        let _permit = match app.streams.clone().try_acquire_owned() { Ok(p) => p, Err(_) => { reply(&mut stream,&failure("busy")).await; return; } };
        let _busy = app.activity.begin();
        let session = match tokio::time::timeout(REQUEST_TIMEOUT,app.session()).await {
            Ok(Ok(session)) => session, Ok(Err(error)) => { reply(&mut stream,&failure(error)).await; return; },
            Err(_) => { reply(&mut stream,&failure("timeout")).await; return; }
        };
        drop(waiting);
        transfer::serve(session,request.id,request.bitrate,request.offset,stream).await;
        return;
    }
    let response = match tokio::time::timeout(REQUEST_TIMEOUT,app.request(request)).await { Ok(r) => r, Err(_) => failure("timeout") };
    reply(&mut stream,&response).await;
}

async fn parent_closed(parent: &Option<AsyncFd<OwnedFd>>) {
    match parent {
        Some(parent) => { let _ = parent.readable().await; },
        None => std::future::pending::<()>().await,
    }
}

async fn run(mut args: Args) -> Result<(), &'static str> {
    // EOF belongs to the whole Sonix process, not the short-lived RPC thread
    // which created us. No periodic parent-liveness polling is needed.
    // The descriptor is owned by what is registered and is closed with it.
    let parent = args.parent.take().map(|fd| unsafe { AsyncFd::register(fd) }).transpose().map_err(|_| "invalid_parent_fd")?;
    let metadata = fs::symlink_metadata(args.socket.parent().ok_or("invalid_socket")?).map_err(|_| "invalid_socket")?;
    if !metadata.is_dir() || metadata.permissions().mode() & 0o077 != 0 { return Err("private_socket_required"); }
    if let Ok(metadata) = fs::symlink_metadata(&args.socket) {
        if !metadata.file_type().is_socket() { return Err("socket_in_use"); }
        match tokio::time::timeout(Duration::from_millis(500),UnixStream::connect(&args.socket)).await {
            Ok(Err(error)) if error.kind() == std::io::ErrorKind::ConnectionRefused => {}, _ => return Err("socket_in_use")
        }
        fs::remove_file(&args.socket).map_err(|_| "socket_in_use")?;
    }
    let _ = fs::remove_dir_all(args.credentials.join(SIGNIN_FOLDER));
    let listener = UnixListener::bind(&args.socket).map_err(|_| "socket_failed")?;
    fs::set_permissions(&args.socket,fs::Permissions::from_mode(0o600)).map_err(|_| "socket_failed")?;
    let app = Arc::new(App { args, session:Mutex::new(None), catalog:Mutex::new(catalog::Cursor::default()), browsing:Mutex::new(()), signing:Mutex::new(()),
        streams:Arc::new(Semaphore::new(2)), activity:lifecycle::Activity::new(), exiting:tokio::sync::Notify::new() });
    let clients = Arc::new(Semaphore::new(4));
    let mut tasks = tokio::task::JoinSet::new();
    let mut terminate = tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate()).map_err(|_| "signal_failed")?;
    loop {
        tokio::select! {
            accepted = listener.accept() => {
                let (stream,_) = accepted.map_err(|_| "socket_failed")?;
                if let Ok(permit) = clients.clone().try_acquire_owned() { let app = app.clone(); tasks.spawn(async move { let _permit = permit; serve(stream,app).await; }); }
            },
            _ = tasks.join_next(), if !tasks.is_empty() => {},
            _ = terminate.recv() => break,
            _ = parent_closed(&parent) => break,
            _ = app.exiting.notified() => break,
            _ = app.activity.expired(Duration::from_secs(30)) => break,
        }
    }
    // Cancel network requests before waiting for their session lock. Sleep or
    // source changes must not wait out a pending authentication timeout.
    tasks.abort_all();
    while tasks.join_next().await.is_some() {}
    if let Some(session) = app.session.lock().await.take() { session.shutdown(); }
    let _ = fs::remove_file(&app.args.socket); Ok(())
}

fn arguments() -> Result<Option<Args>, &'static str> {
    let mut socket = None; let mut credentials = None; let mut parent = None; let mut args = std::env::args().skip(1);
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--self-test" => {
                let a = SessionConfig::default().device_id;
                let b = SessionConfig::default().device_id;
                let mut map = std::collections::HashMap::new(); map.insert("probe",true);
                let ready = !a.is_empty() && a!=b && map.get("probe")==Some(&true);
                println!("{}",json!({"protocol":PROTOCOL,"os_random_ready":ready}));
                if !ready { std::process::exit(2); } return Ok(None);
            },
            "--version"|"--probe" => { println!("{}",json!({"protocol":PROTOCOL,"version":env!("CARGO_PKG_VERSION")})); return Ok(None); },
            "--socket" => socket = args.next().map(PathBuf::from),
            "--credentials-dir" => credentials = args.next().map(PathBuf::from),
            "--parent-fd" if parent.is_none() => {
                let fd = args.next().and_then(|value| value.parse::<i32>().ok()).filter(|fd| *fd > 2).ok_or("invalid_parent_fd")?;
                // The launcher transfers this descriptor; this process owns it.
                parent = Some(unsafe { OwnedFd::from_raw_fd(fd) });
            },
            _ => return Err("invalid_arguments"),
        }
    }
    Ok(Some(Args { socket:socket.ok_or("invalid_arguments")?, credentials:credentials.ok_or("invalid_arguments")?, parent }))
}
fn main() {
    let result = match arguments() {
        Ok(None) => return,
        Ok(Some(args)) => { unsafe { libc::atexit(ended_by_library); } let runtime = tokio::runtime::Builder::new_current_thread().enable_all().max_blocking_threads(2).build().unwrap();
            let result = runtime.block_on(run(args)); runtime.shutdown_timeout(Duration::from_secs(2)); result },
        Err(error) => Err(error)
    };
    LEAVING.store(true,Ordering::Relaxed);
    if let Err(error) = result { eprintln!("sonix-spotify: {error}"); std::process::exit(1); }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[tokio::test]
    async fn parent_channel_eof_exits_before_idle_deadline() {
        let directory = std::env::temp_dir().join(format!("sonix-spotify-owner-test-{}",std::process::id()));
        fs::create_dir(&directory).unwrap(); fs::set_permissions(&directory,fs::Permissions::from_mode(0o700)).unwrap();
        let socket = directory.join("control.sock");
        let (owner, child) = std::os::unix::net::UnixStream::pair().unwrap();
        child.set_nonblocking(true).unwrap();
        let server = tokio::spawn(run(Args { socket:socket.clone(),credentials:directory.join("credentials"),parent:Some(child.into()) }));
        for _ in 0..50 { if socket.exists() { break; } tokio::time::sleep(Duration::from_millis(10)).await; }
        assert!(socket.exists());
        drop(owner);
        tokio::time::timeout(Duration::from_secs(1),server).await.unwrap().unwrap().unwrap();
        assert!(!socket.exists()); fs::remove_dir(directory).unwrap();
    }
    #[tokio::test]
    async fn private_ipc_rejects_missing_auth_and_invalid_streams_without_network() {
        let directory = std::env::temp_dir().join(format!("sonix-spotify-ipc-test-{}",std::process::id()));
        fs::create_dir(&directory).unwrap(); fs::set_permissions(&directory,fs::Permissions::from_mode(0o700)).unwrap();
        let socket = directory.join("control.sock");
        let server = tokio::spawn(run(Args { socket:socket.clone(), credentials:directory.join("credentials"), parent:None }));
        for _ in 0..50 { if socket.exists() { break; } tokio::time::sleep(Duration::from_millis(10)).await; }
        async fn rpc(path: &PathBuf, body: &[u8]) -> Value {
            let mut stream = UnixStream::connect(path).await.unwrap(); stream.write_all(body).await.unwrap();
            let mut reply = Vec::new(); stream.read_to_end(&mut reply).await.unwrap(); serde_json::from_slice(&reply).unwrap()
        }
        assert_eq!(rpc(&socket,b"{\"op\":\"probe\"}\n").await["protocol"],PROTOCOL);
        assert_eq!(rpc(&socket,b"{\"op\":\"liked\"}\n").await["error"],"auth_required");
        assert_eq!(rpc(&socket,b"{\"op\":\"unknown\"}\n").await["error"],"invalid_request");
        assert_eq!(rpc(&socket,b"{\"op\":\"stream\",\"id\":\"../credentials\"}\n").await["error"],"invalid_request");
        assert_eq!(rpc(&socket,b"{\"op\":\"signin\"}\n").await["error"],"invalid_request");
        assert_eq!(rpc(&socket,b"{\"op\":\"signin\",\"query\":\"Sonix\"}\n").await["error"],"private_credentials_required");
        let mut partial = UnixStream::connect(&socket).await.unwrap();
        partial.write_all(b"{\"op\":").await.unwrap();
        let mut quit = UnixStream::connect(&socket).await.unwrap(); quit.write_all(b"{\"op\":\"quit\"}\n").await.unwrap();
        tokio::time::timeout(Duration::from_secs(1),server).await.unwrap().unwrap().unwrap();
        let mut tail = Vec::new();
        assert_eq!(partial.read_to_end(&mut tail).await.unwrap(),0);
        assert!(!socket.exists()); fs::remove_dir(directory).unwrap();
    }
    #[tokio::test]
    async fn hanging_up_ends_the_offer_and_the_device_stays_the_same() {
        let directory = std::env::temp_dir().join(format!("sonix-spotify-signin-test-{}",std::process::id()));
        let private = |path: &Path| { fs::create_dir(path).unwrap(); fs::set_permissions(path,fs::Permissions::from_mode(0o700)).unwrap(); };
        let credentials = directory.join("credentials");
        private(&directory); private(&credentials); private(&credentials.join(SIGNIN_FOLDER));
        let id = device_id(&credentials);
        assert_eq!((id.len(),&device_id(&credentials)),(40,&id));
        assert_eq!(fs::metadata(credentials.join("device")).unwrap().permissions().mode() & 0o777,0o600);
        let socket = directory.join("control.sock");
        let server = tokio::spawn(run(Args { socket:socket.clone(), credentials:credentials.clone(), parent:None }));
        for _ in 0..50 { if socket.exists() { break; } tokio::time::sleep(Duration::from_millis(10)).await; }
        assert!(!credentials.join(SIGNIN_FOLDER).exists()); // what an interrupted one left
        async fn ask(socket: &Path) -> (UnixStream, Value) {
            let mut stream = UnixStream::connect(socket).await.unwrap(); stream.write_all(b"{\"op\":\"signin\",\"query\":\"Sonix R1\"}\n").await.unwrap();
            let mut line = Vec::new(); while !line.ends_with(b"\n") { line.push(stream.read_u8().await.unwrap()); }
            (stream,serde_json::from_slice(&line).unwrap())
        }
        for _ in 0..2 { // the second finds the place free again
            let (stream,step) = ask(&socket).await;
            assert_eq!(step["step"],"waiting");
            let port = step["port"].as_u64().unwrap() as u16;
            let info: Value = serde_json::from_str(&signin::phone::http(port,"GET /?action=getInfo","").await.1).unwrap();
            assert_eq!((info["remoteName"].as_str(),info["deviceID"].as_str()),(Some("Sonix R1"),Some(id.as_str())));
            assert_eq!(ask(&socket).await.1["error"],"busy");
            drop(stream);
            for _ in 0..50 { if tokio::net::TcpStream::connect(("127.0.0.1",port)).await.is_err() { break; } tokio::time::sleep(Duration::from_millis(10)).await; }
            assert!(tokio::net::TcpStream::connect(("127.0.0.1",port)).await.is_err());
        }
        let mut quit = UnixStream::connect(&socket).await.unwrap(); quit.write_all(b"{\"op\":\"quit\"}\n").await.unwrap();
        tokio::time::timeout(Duration::from_secs(1),server).await.unwrap().unwrap().unwrap();
        fs::remove_dir_all(directory).unwrap();
    }
    #[tokio::test]
    async fn an_exit_inside_the_library_still_answers_whoever_waits() {
        let (engine,mut player) = UnixStream::pair().unwrap();
        let (other,_kept) = UnixStream::pair().unwrap();
        let waiting = Waiting::new(&engine); drop(Waiting::new(&other));
        ended_by_library();
        let mut text = vec![0u8;256]; let count = player.read(&mut text).await.unwrap();
        assert_eq!(serde_json::from_slice::<Value>(&text[..count]).unwrap()["error"],"premium_required");
        drop(waiting); ended_by_library();
        assert!(tokio::time::timeout(Duration::from_millis(50),player.read(&mut text)).await.is_err());
    }
}
