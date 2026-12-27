// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//! `shadnet-server` - serve the local ShadNet surface, or run its controls.
//!
//! ## Safety
//!
//! Binds **loopback by default** and never makes an outbound connection. It speaks only shadPS4's
//! own protocol to a local client. It mints nothing derived from Sony or Bungie material: the
//! identity is a local fixture, deliberately fixed so runs are comparable.
//!
//! ## ⚠ The CLI stayed backwards-compatible on purpose
//!
//! `capture-rig/run-signon-experiment.sh` and `run-contained-emulator.sh` invoke this binary with
//! bare flags and no subcommand, and the operator is driving live runs against it. So `serve` is
//! the **default** subcommand: `shadnet-server --bind 127.0.0.1:31313` still works unchanged, and
//! `shadnet-server controls` is new. Nothing in `capture-rig/` had to be edited, which is the point
//! - changing a launcher mid-run is how a run gets attributed to the wrong variable.

use std::net::SocketAddr;
use std::sync::Arc;

use anyhow::Context;
use clap::{Parser, Subcommand, ValueEnum};
use shadnet_server::identity::{Identity, IdentityMode, ServerConfig};
use shadnet_server::registry::ServerState;
use shadnet_server::session::Session;
use tokio::net::TcpListener;
use tracing::{info, warn};
use tracing_subscriber::EnvFilter;

#[derive(Parser, Debug)]
#[command(
    name = "shadnet-server",
    version = concat!(env!("CARGO_PKG_VERSION"), " ", env!("BUILD_GIT_COMMIT")),
    about = "Local ShadNet server (Layer A) for Destiny 1 preservation",
    long_about = None
)]
struct Cli {
    #[command(subcommand)]
    command: Option<Cmd>,

    #[command(flatten)]
    serve: ServeArgs,
}

#[derive(Subcommand, Debug)]
enum Cmd {
    /// Listen for the client. This is the default when no subcommand is given.
    Serve(ServeArgs),
    /// Run every control. **Exit 2 means a control failed and the output may not be cited.**
    Controls,
}

#[derive(clap::Args, Debug, Clone)]
struct ServeArgs {
    /// Address to listen on. Keep this on loopback unless you have a reason not to.
    ///
    /// ⚠ For a two-instance run this **must** be `10.77.0.1` or similar: loopback is
    /// per-namespace, so a loopback-bound server is invisible to both guests.
    #[arg(long, default_value_t = default_bind())]
    bind: SocketAddr,

    /// NP online ID handed to the client (real hardware caps this at 16 characters).
    #[arg(long, default_value = "D1Guardian")]
    npid: String,

    /// ShadNet user id returned by Login. The first participant gets exactly this; later distinct
    /// npids get successive values, so two participants are never handed one identity.
    #[arg(long, default_value_t = 1)]
    user_id: u64,

    /// Opaque session token returned by GetToken.
    #[arg(long, default_value = "d1-local-token")]
    token: String,

    /// Avatar URL. Must be non-empty - an empty LoginReply proto is rejected as malformed.
    #[arg(long, default_value = "http://127.0.0.1/avatar.png")]
    avatar_url: String,

    /// Advertise NP Matching2 support in `ServerFeaturesReply`, and serve commands 100-115.
    ///
    /// ⭐ **Off by default and it should stay off.** Nothing in Destiny has asked: no game-side
    /// code reaches the `sceNpMatching2` import library. Turning it on also arms shadPS4's
    /// 31314/UDP expectation and its UPnP path. See `historicaldocs/design/PLAN-B-SHADNET-MATCHING2.md` §7.
    #[arg(long)]
    matching2: bool,

    /// Serve the room commands independently of what `ServerFeaturesReply` advertises.
    ///
    /// `auto` (default) follows `--matching2`. Use `on` to serve rooms while still advertising
    /// `matching2_enabled=false` - which is the only configuration in which a room command reaching
    /// us is *evidence*, because the emulator short-circuits every one of them except
    /// `ContextStart`/`ContextStop` while the flag is false.
    #[arg(long, value_enum, default_value_t = RoomsFlag::Auto)]
    rooms: RoomsFlag,

    /// How to answer Login/GetToken when more than one participant connects.
    #[arg(long, value_enum, default_value_t = IdentityModeArg::Fixed)]
    identity_mode: IdentityModeArg,
    /// UDP address the session WebAPI (d1-responder, `D1_SHADNET_PUSH`) sends push events to, as
    /// `[u32 LE length][npid][frame]`; the frame goes to that player. Not a player-facing port: keep it on
    /// loopback.
    #[arg(long)]
    push_bind: Option<SocketAddr>,

    /// UDP address mod messages (chat) are passed to, for d1-responder (`D1_CHAT_BIND`). Loopback only. Unset: a
    /// mod message is answered `Unsupported`.
    #[arg(long)]
    mod_forward: Option<SocketAddr>,

    /// A second listener for connections d1-relay vouches for: each opens with a line naming the player, and may only
    /// log in under that name. Loopback only.
    #[arg(long)]
    seat_bind: Option<SocketAddr>,

    /// The file with the set's secret. Without it (or with it unreadable) nobody on --seat-bind is vouched for.
    #[arg(long)]
    seat_secret_file: Option<std::path::PathBuf>,

    /// Host-order UDP port published for every room member.
    ///
    /// ⚠ The one number here that is neither observed on the wire nor derivable: no request field
    /// carries it and shadPS4's `GetP2PConfiguredPort()` returns 0 at HEAD. 3074 is the port D1's
    /// guest is **observed** to bind. Set it to 0 only if you want members refused rather than
    /// published (which is what a `MemberEndpointUnset` refusal in the log means).
    #[arg(long, default_value_t = 3074)]
    peer_port: u16,

    /// Listen on `<bind port> + 1`/UDP for the client's 21-byte Matching2 registration ping.
    ///
    /// ⚠ Expect **zero** packets: `SendMatching2StunPing` bails at `EnsureP2PTransport()`, which
    /// returns false at HEAD. Enabled with `--matching2` unless `--no-signaling-udp`.
    #[arg(long)]
    signaling_udp: bool,

    /// Never bind the signaling UDP port, even with `--matching2`.
    #[arg(long)]
    no_signaling_udp: bool,

    /// Most connections served at once; extra ones are closed at accept.
    #[arg(long, default_value_t = 64)]
    max_conns: usize,

    /// Seconds a connection may stay silent before Login completes.
    #[arg(long, default_value_t = 120)]
    preauth_timeout_secs: u64,

    /// Seconds of silence allowed between packets after login; 0 = unlimited.
    #[arg(long, default_value_t = 0)]
    idle_timeout_secs: u64,

    /// Seconds a packet body may take to arrive after its header, and a write may take to be
    /// accepted by the peer.
    #[arg(long, default_value_t = 30)]
    io_timeout_secs: u64,

    /// Frames that may queue for one peer before it is disconnected.
    #[arg(long, default_value_t = 4096)]
    outbox_frames: usize,
}

#[derive(ValueEnum, Clone, Copy, Debug, PartialEq, Eq)]
enum RoomsFlag {
    Auto,
    On,
    Off,
}

#[derive(ValueEnum, Clone, Copy, Debug, PartialEq, Eq)]
enum IdentityModeArg {
    /// Everyone gets the configured npid/token; only `user_id` differs. Byte-identical to the
    /// pre-rooms server for a single participant.
    Fixed,
    /// Each participant is handed its own npid and a derived token.
    PerClient,
}

fn default_bind() -> SocketAddr {
    SocketAddr::from(([127, 0, 0, 1], shadnet_wire::DEFAULT_PORT))
}

#[tokio::main]
async fn main() -> anyhow::Result<()> {
    let cli = Cli::parse();
    match cli.command {
        Some(Cmd::Controls) => std::process::exit(shadnet_server::controls::main()),
        Some(Cmd::Serve(args)) => serve(args).await,
        None => serve(cli.serve).await,
    }
}

async fn serve(args: ServeArgs) -> anyhow::Result<()> {
    tracing_subscriber::fmt()
        .with_env_filter(EnvFilter::try_from_default_env().unwrap_or_else(|_| EnvFilter::new("info")))
        .with_target(false)
        .init();

    if args.npid.chars().count() > 16 {
        warn!(
            npid = %args.npid,
            "npid is longer than the 16-character NP online-ID limit on real hardware"
        );
    }
    if !args.bind.ip().is_loopback() {
        warn!(
            bind = %args.bind,
            "binding a non-loopback address - make sure this is deliberate and the segment is contained"
        );
    }

    let rooms_enabled = match args.rooms {
        RoomsFlag::Auto => args.matching2,
        RoomsFlag::On => true,
        RoomsFlag::Off => false,
    };
    let signaling_udp = !args.no_signaling_udp && (args.signaling_udp || args.matching2);

    let config = ServerConfig {
        identity: Identity {
            npid: args.npid,
            user_id: args.user_id,
            token: args.token,
            avatar_url: args.avatar_url,
        },
        matching2_enabled: args.matching2,
        rooms_enabled,
        identity_mode: match args.identity_mode {
            IdentityModeArg::Fixed => IdentityMode::Fixed,
            IdentityModeArg::PerClient => IdentityMode::PerClient,
        },
        peer_port: args.peer_port,
        signaling_udp,
    };

    let mut state = ServerState::new(config);
    state.limits = shadnet_server::registry::Limits {
        max_conns: args.max_conns.max(1),
        preauth_timeout: std::time::Duration::from_secs(args.preauth_timeout_secs.max(1)),
        idle_timeout: (args.idle_timeout_secs > 0).then(|| std::time::Duration::from_secs(args.idle_timeout_secs)),
        io_timeout: std::time::Duration::from_secs(args.io_timeout_secs.max(1)),
        outbox_frames: args.outbox_frames.max(1),
    };
    if let Some(addr) = args.mod_forward {
        anyhow::ensure!(addr.ip().is_loopback(), "--mod-forward must be a loopback address");
        let socket = std::net::UdpSocket::bind((addr.ip(), 0)).context("failed to bind the mod socket")?;
        socket.connect(addr).with_context(|| format!("failed to connect the mod socket to {addr}"))?;
        socket.set_nonblocking(true)?;
        state.mods = Some(socket);
    }
    if let Some(path) = &args.seat_secret_file {
        // Unreadable costs the chat, not the server: everybody still signs on.
        match std::fs::read_to_string(path) {
            Ok(s) => state.seat_secret = Some(s.trim().to_owned()).filter(|s| !s.is_empty()),
            Err(e) => warn!("{}: {e}: nobody is vouched for", path.display()),
        }
    }
    let state = Arc::new(state);
    let conn_slots = Arc::new(tokio::sync::Semaphore::new(state.limits.max_conns));

    let listener = TcpListener::bind(args.bind)
        .await
        .with_context(|| format!("failed to bind {}", args.bind))?;

    info!(
        bind = %args.bind,
        npid = %state.config.identity.npid,
        user_id = state.config.identity.user_id,
        matching2 = state.config.matching2_enabled,
        rooms = state.config.rooms_enabled,
        identity_mode = ?state.config.identity_mode,
        peer_port = state.config.peer_port,
        protocol_version = shadnet_wire::PROTOCOL_VERSION,
        "ShadNet server listening"
    );
    if state.config.rooms_enabled {
        warn!(
            "⚠ ROOM COMMANDS (100-115) ARE BEING SERVED. On current evidence D1 never sends one - \
             historicaldocs/design/PLAN-B-SHADNET-MATCHING2.md §0/§3 marks this contingent. If a CreateRoom or \
             JoinRoom appears in the ledger below, that is a finding: record it and run §9.1."
        );
    }
    if state.config.matching2_enabled {
        warn!(
            "⚠ matching2_enabled=true is advertised. Note §3.5: with it FALSE the emulator answers \
             GetWorldInfoList itself, so the two configurations are not comparable."
        );
    }

    if state.config.signaling_udp {
        let udp_bind = SocketAddr::new(args.bind.ip(), args.bind.port().wrapping_add(1));
        let st = state.clone();
        tokio::spawn(async move { shadnet_server::signaling::serve(udp_bind, st).await });
    }

    if let Some(addr) = args.push_bind {
        anyhow::ensure!(addr.ip().is_loopback(), "--push-bind must be a loopback address");
        let socket = tokio::net::UdpSocket::bind(addr).await.with_context(|| format!("failed to bind push {addr}"))?;
        let st = state.clone();
        tokio::spawn(async move {
            let mut buf = vec![0u8; 65536];
            loop {
                let Ok((n, _)) = socket.recv_from(&mut buf).await else { continue };
                let Some(npid) = shadnet_wire::extract_blob(&buf[..n], 0).and_then(|b| std::str::from_utf8(b).ok()) else {
                    warn!(bytes = n, "push event without a recipient - dropped");
                    continue;
                };
                let sent = st.push_to(npid, buf[4 + npid.len()..n].to_vec());
                if buf[4 + npid.len()..n].get(1..3) == Some(&shadnet_wire::MOD_MESSAGE_NOTIFICATION.to_le_bytes()) {
                    tracing::debug!(to = npid, sent, "mod message");
                } else {
                    info!(to = npid, sent, "web api push event");
                }
            }
        });
    }

    if let Some(addr) = args.seat_bind {
        anyhow::ensure!(addr.ip().is_loopback(), "--seat-bind must be a loopback address");
        let seats = TcpListener::bind(addr).await.with_context(|| format!("failed to bind seats {addr}"))?;
        let (st, slots) = (state.clone(), conn_slots.clone());
        tokio::spawn(async move {
            loop {
                let Ok((stream, peer)) = seats.accept().await else {
                    tokio::time::sleep(std::time::Duration::from_millis(100)).await;
                    continue;
                };
                let Ok(permit) = slots.clone().try_acquire_owned() else { continue };
                let st = st.clone();
                tokio::spawn(async move {
                    Session::run_vouched(stream, peer, st).await;
                    drop(permit);
                });
            }
        });
    }

    loop {
        tokio::select! {
            accepted = listener.accept() => match accepted {
                Ok((stream, peer)) => {
                    let Ok(permit) = conn_slots.clone().try_acquire_owned() else {
                        warn!(peer = %peer, max = state.limits.max_conns, "connection limit reached - closing");
                        continue; // dropping the stream closes it
                    };
                    let st = state.clone();
                    tokio::spawn(async move {
                        Session::run(stream, peer, st).await;
                        drop(permit);
                    });
                }
                Err(e) => {
                    warn!("accept failed: {e}");
                    // e.g. out of file descriptors: do not spin.
                    tokio::time::sleep(std::time::Duration::from_millis(100)).await;
                }
            },
            _ = tokio::signal::ctrl_c() => {
                info!(
                    rooms = state.rooms.lock().unwrap().len(),
                    sessions = state.session_count(),
                    signaling_observations = state.signaling_count(),
                    "shutting down"
                );
                return Ok(());
            }
        }
    }
}
