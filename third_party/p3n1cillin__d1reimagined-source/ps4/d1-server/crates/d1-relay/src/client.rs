// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//! Client mode: bind the game's local ports, then carry everything over one WebSocket.

use crate::mux::{out_queue, End, Limits, Mux, Side};
use crate::peer::{PeerLink, PeerSockets, MAX_PEERS, PEER_PORTS};
use crate::ports::Allowlist;
use crate::ws::{pump, Ack, BoxSink, BoxStream, Hello, WsIn, WsOut, MAX_MESSAGE, SUBPROTOCOL};
use futures_util::{SinkExt, StreamExt};
use std::fmt;
use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::sync::Arc;
use std::time::Duration;
use tokio::net::{TcpListener, UdpSocket};
use tokio::sync::{mpsc, watch};
use tokio::task::AbortHandle;
use tokio_tungstenite::tungstenite::client::IntoClientRequest;
use tokio_tungstenite::tungstenite::protocol::frame::coding::CloseCode;
use tokio_tungstenite::tungstenite::protocol::{CloseFrame, WebSocketConfig};
use tokio_tungstenite::tungstenite::Message;
use tokio_tungstenite::Connector;

const CONNECT_TIMEOUT: Duration = Duration::from_secs(15);
/// The server may start a whole server set before answering the handshake.
const HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(200);

#[derive(Clone)]
pub struct ClientConfig {
    pub url: String,
    pub key: String,
    pub install_id: String,
    pub release: String,
    pub launcher_version: String,
    /// One of `ws::SESSIONS`.
    pub session_name: String,
    /// How long "session busy" is retried (as a transient condition) before the client gives up.
    pub busy_retry: Duration,
    pub lab_addr: IpAddr,
    pub loop_addr: IpAddr,
    pub ports: Arc<Allowlist>,
    /// Added to every local listen port (tests only; the wire carries the canonical port).
    pub port_offset: u16,
    /// Added to every role 0 port below 1024 (TCP and UDP) the client binds, so a program that may not use
    /// low ports (Linux under Wine/Proton) can run it. The stream is still tagged with the original port.
    pub low_port_offset: u16,
    /// None: every role 1 port is bound on `loop_addr` (TCP and UDP). Some: only these TCP ports, no UDP.
    pub loop_ports: Option<Vec<u16>>,
    /// An activity index to ask the server for (only with the `mission1` session).
    pub activity: Option<u16>,
    /// Listen on 127.0.0.1:<port> for the item manager and carry each connection as an OPEN_ITEMS
    /// stream, but only once the server's Ack advertises items. None: off.
    pub items_port: Option<u16>,
    /// First two octets of the addresses the game uses between players (`<net>.0.N`); only with the
    /// `together` session. Another value lets two games share one PC (lab).
    pub peer_net: [u8; 2],
}

/// The address block the fork emulator's games talk to each other on.
pub const DEFAULT_PEER_NET: [u8; 2] = [127, 78];

/// `--peer-net` is `127.<n>`: loopback only.
pub fn parse_peer_net(s: &str) -> Result<[u8; 2], String> {
    let bad = || format!("--peer-net: {s:?} is not 127.<0-255>");
    let (a, b) = s.split_once('.').ok_or_else(bad)?;
    match (a.parse::<u8>(), b.parse::<u8>()) {
        (Ok(127), Ok(b)) => Ok([127, b]),
        _ => Err(bad()),
    }
}

/// First port the system may reserve for privileged programs.
const LOW_PORT_LIMIT: u16 = 1024;

/// The local port the client binds for the allowlisted `port`: low role 0 ports move by `low_port_offset`.
fn listen_port(cfg: &ClientConfig, role: u8, port: u16) -> u16 {
    let low = if role == 0 && port < LOW_PORT_LIMIT {
        cfg.low_port_offset
    } else {
        0
    };
    port.saturating_add(low).saturating_add(cfg.port_offset)
}

/// The offset must keep the highest low port (1023) a valid port.
fn check_low_port_offset(n: u16) -> Result<(), String> {
    if u32::from(LOW_PORT_LIMIT - 1) + u32::from(n) > u32::from(u16::MAX) {
        return Err(format!(
            "--low-port-offset: {n} is too large (1023 + {n} must be at most 65535)"
        ));
    }
    Ok(())
}

/// Every port of `--loop-ports` must be a role 1 TCP port of the allowlist.
fn check_loop_ports(ports: &[u16], allow: &Allowlist) -> Result<(), String> {
    for &p in ports {
        if !allow.tcp_allowed(1, p) {
            return Err(format!("--loop-ports: {p} is not a loopback TCP port the relay carries"));
        }
    }
    Ok(())
}

#[derive(Debug)]
pub enum ClientEvent {
    Ready { session: String, slot: u32 },
    Reconnecting,
    /// The items listener is up on 127.0.0.1 at this port (the real one, also when `--items-port 0` asked for any).
    Items { port: u16 },
    /// This PC's game is player `n` of the shared set; the launcher starts it with D1_NET_SELF=10.78.0.<n>.
    PeerAddress { n: u8, player: String },
    /// The server does not offer the items stream (said once, and again when it stops offering it after a reconnect).
    ItemsNotOffered,
    /// The server offers items but the local port could not be bound; the session goes on without them.
    ItemsCannotBind,
}

impl ClientEvent {
    /// The stdout line for this event (the launcher's scripts match these exactly).
    pub fn line(&self) -> String {
        match self {
            ClientEvent::Ready { session, slot } => format!("d1-relay: ready session={session} slot={slot}"),
            ClientEvent::Reconnecting => "d1-relay: reconnecting".to_string(),
            ClientEvent::PeerAddress { n, player } => format!("d1-relay: peer address=10.78.0.{n} player={player}"),
            ClientEvent::Items { port } => format!("d1-relay: items port={port}"),
            ClientEvent::ItemsNotOffered => "d1-relay: items not offered".to_string(),
            ClientEvent::ItemsCannotBind => "d1-relay: items cannot bind".to_string(),
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum ItemsState {
    Listening(u16),
    NotOffered,
    CannotBind,
}

#[derive(Debug)]
pub enum ClientError {
    Bind { addr: IpAddr, port: u16, err: std::io::Error },
    Refused(String),
    /// A bad option, found before anything was bound.
    Config(String),
    /// The server ended this session on purpose; the client does not reconnect.
    Ended(String),
}

impl fmt::Display for ClientError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            ClientError::Bind { addr, port, err } => {
                write!(f, "d1-relay: cannot bind {addr}:{port}: {err}")
            }
            ClientError::Refused(e) => write!(f, "d1-relay: refused: {e}"),
            ClientError::Ended(e) => write!(f, "d1-relay: ended: {e}"),
            ClientError::Config(e) => write!(f, "d1-relay: {e}"),
        }
    }
}

impl std::error::Error for ClientError {}

impl ClientError {
    pub fn exit_code(&self) -> i32 {
        match self {
            ClientError::Bind { .. } | ClientError::Config(_) => 2,
            ClientError::Refused(_) => 3,
            ClientError::Ended(_) => 4,
        }
    }
}

struct Guard(Vec<AbortHandle>);

impl Drop for Guard {
    fn drop(&mut self) {
        for h in &self.0 {
            h.abort();
        }
    }
}

type Current = watch::Receiver<Option<Arc<Mux>>>;

fn bind_all(cfg: &ClientConfig, cur: &Current) -> Result<Guard, ClientError> {
    let mut guard = Guard(Vec::new());
    check_low_port_offset(cfg.low_port_offset).map_err(ClientError::Config)?;
    if let Some(lp) = &cfg.loop_ports {
        check_loop_ports(lp, &cfg.ports).map_err(ClientError::Config)?;
    }
    for (role, addr, rp) in [
        (0u8, cfg.lab_addr, &cfg.ports.role0),
        (1u8, cfg.loop_addr, &cfg.ports.role1),
    ] {
        let only = if role == 1 { cfg.loop_ports.as_ref() } else { None };
        for &port in rp.tcp.iter().filter(|p| only.is_none_or(|o| o.contains(p))) {
            let lport = listen_port(cfg, role, port);
            let std_l = std::net::TcpListener::bind(SocketAddr::new(addr, lport))
                .and_then(|l| l.set_nonblocking(true).map(|_| l))
                .map_err(|err| ClientError::Bind { addr, port: lport, err })?;
            let l = TcpListener::from_std(std_l)
                .map_err(|err| ClientError::Bind { addr, port: lport, err })?;
            let cur = cur.clone();
            guard.0.push(
                tokio::spawn(async move {
                    loop {
                        match l.accept().await {
                            Ok((sock, _)) => {
                                let m = cur.borrow().clone();
                                if let Some(m) = m {
                                    m.client_open_tcp(role, port, sock);
                                } // not connected: drop the connection
                            }
                            Err(_) => tokio::time::sleep(Duration::from_millis(50)).await,
                        }
                    }
                })
                .abort_handle(),
            );
        }
        for &port in rp.udp.iter().filter(|_| only.is_none()) {
            let lport = listen_port(cfg, role, port);
            let std_s = std::net::UdpSocket::bind(SocketAddr::new(addr, lport))
                .and_then(|s| s.set_nonblocking(true).map(|_| s))
                .map_err(|err| ClientError::Bind { addr, port: lport, err })?;
            let sock = Arc::new(
                UdpSocket::from_std(std_s).map_err(|err| ClientError::Bind { addr, port: lport, err })?,
            );
            let cur = cur.clone();
            guard.0.push(
                tokio::spawn(async move {
                    let mut buf = vec![0u8; 65536];
                    loop {
                        match sock.recv_from(&mut buf).await {
                            Ok((n, src)) => {
                                let m = cur.borrow().clone();
                                if let Some(m) = m {
                                    m.client_udp(&sock, role, port, src, &buf[..n]);
                                }
                            }
                            // Windows reports ICMP port-unreachable as a recv error.
                            Err(_) => tokio::time::sleep(Duration::from_millis(20)).await,
                        }
                    }
                })
                .abort_handle(),
            );
        }
    }
    Ok(guard)
}

/// Stand in for every other player: bind `<net>.0.M:p` for each M but `me` and each peer port. A
/// datagram from the game's own address becomes a PEER frame for player M. A bind that fails is a
/// warning, not an end of the client.
fn bind_peers(cfg: &ClientConfig, me: u8, cur: &Current) -> Arc<PeerSockets> {
    let mut ps = PeerSockets { me, net: cfg.peer_net, socks: Default::default(), tasks: Vec::new() };
    let game = ps.game_addr();
    for m in (1..=MAX_PEERS).filter(|m| *m != me) {
        for port in PEER_PORTS {
            let addr = SocketAddr::new(Ipv4Addr::new(cfg.peer_net[0], cfg.peer_net[1], 0, m).into(), port);
            let sock = std::net::UdpSocket::bind(addr)
                .and_then(|s| s.set_nonblocking(true).map(|_| s))
                .and_then(UdpSocket::from_std);
            let sock = match sock {
                Ok(s) => Arc::new(s),
                Err(e) => {
                    tracing::warn!(peer = m, port, "cannot bind a peer address: {}", e.kind());
                    continue;
                }
            };
            ps.socks.insert((m, port), sock.clone());
            let cur = cur.clone();
            ps.tasks.push(
                tokio::spawn(async move {
                    let mut buf = vec![0u8; 4096];
                    loop {
                        match sock.recv_from(&mut buf).await {
                            Ok((n, SocketAddr::V4(src))) if *src.ip() == game && PEER_PORTS.contains(&src.port()) => {
                                let mux = cur.borrow().clone();
                                if let Some(mux) = mux {
                                    mux.client_peer(m, src.port(), port, &buf[..n]);
                                }
                            }
                            Ok(_) => {} // not from the game: dropped
                            // Windows reports ICMP port-unreachable as a recv error.
                            Err(_) => tokio::time::sleep(Duration::from_millis(20)).await,
                        }
                    }
                })
                .abort_handle(),
            );
        }
    }
    Arc::new(ps)
}

/// The items listener: loopback only, whatever else the client binds.
pub(crate) fn bind_items(port: u16) -> std::io::Result<TcpListener> {
    let std_l = std::net::TcpListener::bind(SocketAddr::new(IpAddr::V4(std::net::Ipv4Addr::LOCALHOST), port))?;
    std_l.set_nonblocking(true)?;
    TcpListener::from_std(std_l)
}

/// Accept items connections for as long as the client runs; each goes to the current session, which
/// drops it unless that session's server advertised items.
fn spawn_items_listener(l: TcpListener, cur: Current) -> AbortHandle {
    tokio::spawn(async move {
        loop {
            match l.accept().await {
                Ok((sock, _)) => {
                    let m = cur.borrow().clone();
                    if let Some(m) = m {
                        m.client_open_items(sock);
                    }
                }
                Err(_) => tokio::time::sleep(Duration::from_millis(50)).await,
            }
        }
    })
    .abort_handle()
}

fn tls_config() -> Arc<rustls::ClientConfig> {
    let roots = rustls::RootCertStore { roots: webpki_roots::TLS_SERVER_ROOTS.to_vec() };
    // rustls 0.23.48 deprecated the ring provider ("no support for post-quantum algorithms"). We keep it
    // on purpose: the workspace pins one provider (ring), and aws-lc-rs would add the X25519MLKEM768 key
    // share to every handshake, a TLS behaviour change. Move when we choose to take that.
    #[allow(deprecated)]
    let provider = rustls::crypto::ring::default_provider();
    let cfg = rustls::ClientConfig::builder_with_provider(Arc::new(provider))
        .with_safe_default_protocol_versions()
        .expect("rustls protocol versions")
        .with_root_certificates(roots)
        .with_no_client_auth();
    Arc::new(cfg)
}

/// Whether the relay address may be used: `wss://` (any letter case) as before, or plain `ws://` only to this PC's own loopback
/// address, so the tester key never crosses a network in clear. The `ws://` grammar (the launcher and the session scripts hold the same):
/// host exactly `127.0.0.1`, `localhost` (any case) or `[::1]`; an optional `:port` of 1 to 5 digits with a value of 1 to 65535; then
/// nothing or a path starting with `/` (no user info, `?` or `#` before it); printable ASCII, no blanks, quotes or backslash; at most 512
/// bytes. Anything that is not `wss://` or `ws://` is refused.
pub fn url_allowed(url: &str) -> bool {
    let b = url.as_bytes();
    if b.len() >= 6 && b[..6].eq_ignore_ascii_case(b"wss://") {
        return true;
    }
    if b.len() < 5 || !b[..5].eq_ignore_ascii_case(b"ws://") {
        return false;
    }
    if b.len() > 512 || b.iter().any(|&c| c <= 0x20 || c >= 0x7F || matches!(c, b'"' | b'\'' | b'`' | b'\\')) {
        return false;
    }
    let rest = &url[5..];
    let authority = rest.split('/').next().unwrap_or("");
    let (host, tail) = if authority.len() >= 5 && authority[..5].eq_ignore_ascii_case("[::1]") {
        ("[::1]", &authority[5..])
    } else {
        match authority.find(':') {
            Some(i) => (&authority[..i], &authority[i..]),
            None => (authority, ""),
        }
    };
    if !(host == "127.0.0.1" || host.eq_ignore_ascii_case("localhost") || host == "[::1]") {
        return false;
    }
    match tail.strip_prefix(':') {
        None => tail.is_empty(),
        Some(p) => p.len() <= 5 && !p.is_empty() && p.bytes().all(|c| c.is_ascii_digit()) && matches!(p.parse::<u32>(), Ok(1..=65535)),
    }
}

async fn connect(url: &str) -> Result<(BoxSink, BoxStream), String> {
    if !url_allowed(url) {
        return Err("plain ws:// is only for this PC's own address".to_string());
    }
    let mut req = url.into_client_request().map_err(|_| "bad url".to_string())?;
    req.headers_mut().insert(
        "Sec-WebSocket-Protocol",
        SUBPROTOCOL.parse().map_err(|_| "bad subprotocol".to_string())?,
    );
    let connector = url.starts_with("wss://").then(|| Connector::Rustls(tls_config()));
    let wsc = WebSocketConfig::default().max_message_size(Some(MAX_MESSAGE)).max_frame_size(Some(MAX_MESSAGE));
    let (ws, resp) = tokio::time::timeout(
        CONNECT_TIMEOUT,
        tokio_tungstenite::connect_async_tls_with_config(req, Some(wsc), true, connector),
    )
    .await
    .map_err(|_| "connect timeout".to_string())?
    .map_err(|e| match e {
        tokio_tungstenite::tungstenite::Error::Http(r) => format!("http status {}", r.status()),
        tokio_tungstenite::tungstenite::Error::Tls(_) => "tls error".to_string(),
        _ => "connection failed".to_string(), // never echo addresses
    })?;
    let proto = resp.headers().get("Sec-WebSocket-Protocol").and_then(|v| v.to_str().ok());
    if proto != Some(SUBPROTOCOL) {
        return Err("server did not select subprotocol d1-relay.v1".into());
    }
    let (sink, stream) = ws.split();
    let stream: BoxStream = Box::pin(stream.map(|r| {
        r.map_err(|e| e.to_string()).map(|m| match m {
            Message::Text(t) => WsIn::Text(t.to_string()),
            Message::Binary(b) => WsIn::Binary(b.to_vec()),
            Message::Close(cf) => WsIn::Close(cf.map(|c| u16::from(c.code))),
            _ => WsIn::Other,
        })
    }));
    let sink: BoxSink = Box::pin(sink.sink_map_err(|e| e.to_string()).with(|o: WsOut| async move {
        Ok::<Message, String>(match o {
            WsOut::Text(t) => Message::Text(t.into()),
            WsOut::Binary(b) => Message::Binary(b.into()),
            WsOut::Close(code) => Message::Close(Some(CloseFrame {
                code: CloseCode::from(code),
                reason: "".into(),
            })),
        })
    }));
    Ok((sink, stream))
}

enum Attempt {
    Up(BoxSink, BoxStream, String, u32, bool, Option<u8>, String),
    Refused(String),
    Failed(String),
}

enum Handshake {
    Ok { session: String, slot: u32, items: bool, peer: Option<u8>, player: String },
    Refused(String),
    Failed(String),
}

async fn handshake(cfg: &ClientConfig, sink: &mut BoxSink, stream: &mut BoxStream) -> Handshake {
    let hello = Hello {
        v: 1,
        session: cfg.session_name.clone(),
        tester_key: cfg.key.clone(),
        install_id: cfg.install_id.clone(),
        launcher_version: cfg.launcher_version.clone(),
        release: cfg.release.clone(),
        activity: cfg.activity,
    };
    if sink.send(WsOut::Text(serde_json::to_string(&hello).unwrap())).await.is_err() {
        return Handshake::Failed("send failed".into());
    }
    match tokio::time::timeout(HANDSHAKE_TIMEOUT, stream.next()).await {
        Ok(Some(Ok(WsIn::Text(t)))) => match serde_json::from_str::<Ack>(&t) {
            // An older server ignores the activity and serves its default: refuse rather than
            // play something the tester did not pick.
            Ok(Ack { ok: true, activity, .. }) if activity != cfg.activity => {
                Handshake::Refused("the server did not take the chosen activity (it may be older)".into())
            }
            Ok(Ack { ok: true, session: Some(session), slot: Some(slot), items, peer, player, .. }) => {
                Handshake::Ok { session, slot, items, peer, player: player.unwrap_or_default() }
            }
            Ok(Ack { ok: false, error, .. }) => Handshake::Refused(error.unwrap_or_else(|| "refused".into())),
            _ => Handshake::Failed("malformed handshake reply".into()),
        },
        Ok(_) => Handshake::Failed("connection closed during handshake".into()),
        Err(_) => Handshake::Failed("handshake timeout".into()),
    }
}

/// Close codes after which reconnecting would be wrong: 4001 (a newer session from this PC took
/// over, so reconnecting would fight it) and 4003 (staff ended it). Everything else reconnects: 4002
/// (the set stopped), 4004 (overload), any other code and a dropped connection. A revoked key (1008)
/// reconnects too and is then refused in the handshake, which ends the client with exit 3.
fn terminal(end: &End) -> Option<&'static str> {
    match end {
        End::PeerClose(4001) => Some("a newer session from this PC replaced this one"),
        End::PeerClose(4003) => Some("staff ended this session"),
        _ => None,
    }
}

/// Bind every listener, then keep a session up. Returns only on a bind failure (exit 2) or a
/// refused handshake (exit 3), or a close that must not be retried (exit 4); a dropped connection is retried with backoff 1, 2, 4 ... 30 s.
/// Dropping the future releases the listeners.
pub async fn run(cfg: ClientConfig, events: mpsc::UnboundedSender<ClientEvent>) -> ClientError {
    let (cur_tx, cur_rx) = watch::channel::<Option<Arc<Mux>>>(None);
    let mut _guard = match bind_all(&cfg, &cur_rx) {
        Ok(g) => g,
        Err(e) => return e,
    };
    let mut items_bound: Option<u16> = None;
    let mut items_bind_failed = false;
    let mut items_state: Option<ItemsState> = None;
    // the stand-in sockets live across reconnects; rebound only when the number changes
    let mut peers: Option<Arc<PeerSockets>> = None;
    let mut peer_told: Option<u8> = None;
    let mut backoff = 1u64;
    let mut announced = false;
    let mut busy_since: Option<tokio::time::Instant> = None;
    loop {
        let attempt = async {
            let (mut sink, mut stream) = match connect(&cfg.url).await {
                Ok(x) => x,
                Err(e) => return Attempt::Failed(e),
            };
            match handshake(&cfg, &mut sink, &mut stream).await {
                Handshake::Ok { session, slot, items, peer, player } => Attempt::Up(sink, stream, session, slot, items, peer, player),
                Handshake::Refused(e) => Attempt::Refused(e),
                Handshake::Failed(e) => Attempt::Failed(e),
            }
        }
        .await;
        match attempt {
            Attempt::Up(sink, stream, session, slot, items, peer, player) => {
                backoff = 1;
                busy_since = None;
                tracing::info!(%session, slot, "relay session up");
                let (out, out_rx) = out_queue();
                // The listener opens only once the server has said it carries items, and stays up across
                // reconnects; a session whose server no longer offers items drops its connections.
                let advertised = cfg.items_port.is_some() && items;
                // What the launcher is told about items, sent after Ready and only when it changed.
                let mut item_event: Option<ClientEvent> = None;
                if let Some(port) = cfg.items_port {
                    if !items {
                        if items_state != Some(ItemsState::NotOffered) {
                            items_state = Some(ItemsState::NotOffered);
                            item_event = Some(ClientEvent::ItemsNotOffered);
                            tracing::info!("the server does not offer the items stream; not listening for it");
                        }
                    } else {
                        if items_bound.is_none() && !items_bind_failed {
                            match bind_items(port) {
                                Ok(l) => {
                                    let real = l.local_addr().map(|a| a.port()).unwrap_or(port);
                                    items_bound = Some(real);
                                    _guard.0.push(spawn_items_listener(l, cur_rx.clone()));
                                    tracing::info!(port = real, "items stream listening on 127.0.0.1");
                                }
                                Err(e) => {
                                    items_bind_failed = true;
                                    tracing::warn!(port, "cannot listen for the items stream: {}", e.kind());
                                }
                            }
                        }
                        let now = match items_bound {
                            Some(p) => ItemsState::Listening(p),
                            None => ItemsState::CannotBind,
                        };
                        if items_state != Some(now) {
                            items_state = Some(now);
                            item_event = Some(match now {
                                ItemsState::Listening(p) => ClientEvent::Items { port: p },
                                _ => ClientEvent::ItemsCannotBind,
                            });
                        }
                    }
                }
                if peers.as_ref().map(|p| p.me) != peer {
                    peers = peer.map(|n| bind_peers(&cfg, n, &cur_rx));
                }
                let mux = Mux::with_peer(
                    Side::Client,
                    out,
                    cfg.ports.clone(),
                    session.clone(),
                    Limits::default(),
                    advertised.then_some(0),
                    peers.clone().map(PeerLink::Client),
                );
                // install the session before announcing it: a connection accepted after Ready must find it
                let _ = cur_tx.send(Some(mux.clone()));
                if peer.is_some() && peer != peer_told {
                    peer_told = peer;
                    let _ = events.send(ClientEvent::PeerAddress { n: peer.unwrap_or_default(), player: player.clone() });
                }
                if !announced {
                    announced = true;
                    let _ = events.send(ClientEvent::Ready { session: session.clone(), slot });
                }
                if let Some(ev) = item_event {
                    let _ = events.send(ev);
                }
                let end = pump(mux, stream, sink, out_rx, None).await;
                let _ = cur_tx.send(None);
                tracing::warn!(%session, ?end, "relay session ended");
                if let Some(why) = terminal(&end) {
                    return ClientError::Ended(why.into());
                }
            }
            Attempt::Refused(r) if r == "session busy" => {
                // the server is still tearing down this tester's previous session: wait it out
                let since = *busy_since.get_or_insert_with(tokio::time::Instant::now);
                if since.elapsed() >= cfg.busy_retry {
                    return ClientError::Refused(r);
                }
            }
            Attempt::Refused(r) => return ClientError::Refused(r),
            Attempt::Failed(e) => tracing::warn!("relay connect failed: {e}"),
        }
        let _ = events.send(ClientEvent::Reconnecting);
        tokio::time::sleep(Duration::from_secs(backoff)).await;
        backoff = (backoff * 2).min(30);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn plain_ws_is_loopback_only() {
        // The same vectors, with the same results, are in the launcher's hosted_tests.cpp and tests/test_hosted_contained.py.
        let long = format!("ws://127.0.0.1/{}", "a".repeat(498));
        assert_eq!(long.len(), 513);
        let ok = [
            "ws://127.0.0.1:8475/relay/v1",
            "ws://127.0.0.1:8475",
            "ws://localhost/relay/v1",
            "ws://[::1]:8475/relay/v1",
            "WS://LOCALHOST/x",
            "ws://[::1]:80/x",
            "ws://127.0.0.1:00080/x",
            "ws://127.0.0.1:65535/x",
            "wss://relay.example/relay/v1",
        ];
        for u in ok {
            assert!(url_allowed(u), "{u}");
        }
        let bad = [
            "ws://localhost?x@evil",
            "ws://127.0.0.1:0/x",
            "ws://127.0.0.1:65536/x",
            "ws://127.0.0.1:99999/x",
            "ws://127.0.0.1:+80/x",
            "ws://127.0.0.1:/x",
            "ws://127.0.0.1/a b",
            " ws://127.0.0.1/x",
            "ws://127.0.0.1@evil.example/",
            "ws://127.0.0.1.evil.example/x",
            "ws://[::ffff:127.0.0.1]/x",
            "ws://2130706433/x",
            "ws://127.0.0.2/x",
            "ws://10.11.12.5:8475/relay/v1",
            "ws://relay.example/relay/v1",
            "ws://0.0.0.0:8475/relay/v1",
            "ws://127.0.0.1/a\\b",
            "ws://[::1/x",
            "http://127.0.0.1/x",
            "",
        ];
        for u in bad {
            assert!(!url_allowed(u), "{u}");
        }
        assert!(!url_allowed(&long));
        assert!(url_allowed(&long[..512]));
    }

    #[tokio::test]
    async fn items_listener_binds_127_0_0_1_only() {
        let l = bind_items(0).unwrap();
        let a = l.local_addr().unwrap();
        assert_eq!(a.ip(), IpAddr::V4(std::net::Ipv4Addr::LOCALHOST));
        assert!(!a.ip().is_unspecified());
    }

    #[tokio::test]
    async fn port_zero_reports_the_real_port() {
        let l = bind_items(0).unwrap();
        let real = l.local_addr().unwrap().port();
        assert_ne!(real, 0);
        assert_eq!(ClientEvent::Items { port: real }.line(), format!("d1-relay: items port={real}"));
    }

    #[test]
    fn event_lines_are_exact() {
        assert_eq!(ClientEvent::PeerAddress { n: 3, player: "Ada".into() }.line(), "d1-relay: peer address=10.78.0.3 player=Ada");
        assert_eq!(parse_peer_net("127.79"), Ok([127, 79]));
        for bad in ["10.78", "127", "127.256", "127.x", ""] {
            assert!(parse_peer_net(bad).is_err(), "{bad}");
        }
        assert_eq!(ClientEvent::ItemsNotOffered.line(), "d1-relay: items not offered");
        assert_eq!(ClientEvent::ItemsCannotBind.line(), "d1-relay: items cannot bind");
        assert_eq!(ClientEvent::Reconnecting.line(), "d1-relay: reconnecting");
        assert_eq!(ClientEvent::Ready { session: "s-1".into(), slot: 2 }.line(), "d1-relay: ready session=s-1 slot=2");
    }
}
