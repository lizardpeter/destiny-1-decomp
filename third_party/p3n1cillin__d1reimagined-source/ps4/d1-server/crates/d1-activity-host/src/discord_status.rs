// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

//! What each connection's player is doing, for Discord (wording and file writer: `d1_status`).
//!
//! * `D1_DISCORD_STATUS_FILE=<path>` (servers on the player's PC): the latest activity joined is
//!   written there, and orbit once no connection is in one.
//! * `D1_DISCORD_STATUS_QUERY=1` (hosted servers, loopback bind only): a UDP socket on the listener's
//!   own address answers the relay server. It names the addresses its connections to us come from and
//!   gets the status of the latest activity joined on those, so a player only ever gets their own.
//!   Request: a JSON array of `ip:port`. Reply: `{"status": <status or null>}`.
//!
//! Neither set: nothing is kept. Names, kinds and places are the game's own tables, built in
//! (`d1_status::tables`), whatever `D1_AH_WORLDS` says about the worlds served.

use std::collections::{BTreeMap, HashMap};
use std::net::SocketAddr;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, OnceLock};

use d1_status::{Activity, Badge, Status, Writer};

struct Live {
    index: u16,
    fireteam: usize,
    /// The connection's far end, known from the first `seen`.
    peer: String,
}

struct Board {
    names: HashMap<u16, Activity>,
    writer: Option<Arc<Mutex<Writer>>>,
    /// By join number: the last is the latest.
    live: Mutex<BTreeMap<u64, Live>>,
}

impl Board {
    fn status(&self, live: &BTreeMap<u64, Live>, mine: impl Fn(&Live) -> bool) -> Option<Status> {
        let l = live.values().rev().find(|l| mine(l))?;
        Some(d1_status::activity(self.names.get(&l.index), l.fireteam))
    }

    /// The servers are the player's own: write what is latest, or orbit.
    fn write(&self, live: &BTreeMap<u64, Live>) {
        if let Some(w) = &self.writer {
            let s = self.status(live, |_| true).unwrap_or_else(d1_status::orbit);
            d1_status::set_shared(w, s.badged(Badge::Host));
        }
    }

    fn new(writer: Option<Arc<Mutex<Writer>>>) -> Arc<Board> {
        Arc::new(Board { names: d1_status::tables(), writer, live: Mutex::default() })
    }

    /// `peer` and `fireteam` are what the connection already is, so that joining again is never, even
    /// for a moment, a player who is nowhere.
    fn join(self: &Arc<Self>, index: u16, peer: &str, fireteam: usize) -> Announced {
        static NEXT: AtomicU64 = AtomicU64::new(1);
        let id = NEXT.fetch_add(1, Ordering::Relaxed);
        let mut live = self.live.lock().unwrap_or_else(|e| e.into_inner());
        live.insert(id, Live { index, fireteam, peer: peer.to_string() });
        self.write(&live);
        Announced { board: self.clone(), id }
    }

    fn answer(&self, request: &[u8]) -> Option<Vec<u8>> {
        let peers: Vec<String> = serde_json::from_slice(request).ok()?;
        let live = self.live.lock().unwrap_or_else(|e| e.into_inner());
        let status = self.status(&live, |l| peers.contains(&l.peer));
        serde_json::to_vec(&serde_json::json!({ "status": status })).ok()
    }
}

/// One connection's activity; dropping it (leave, a new join, a closed connection) takes it away.
pub struct Announced {
    board: Arc<Board>,
    id: u64,
}

impl std::fmt::Debug for Announced {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "Announced({})", self.id)
    }
}

impl Announced {
    /// The connection is from `peer` and its fireteam has `fireteam` players now.
    pub fn seen(&self, peer: &str, fireteam: usize) {
        let mut live = self.board.live.lock().unwrap_or_else(|e| e.into_inner());
        let Some(l) = live.get_mut(&self.id) else { return };
        if l.peer == peer && l.fireteam == fireteam {
            return;
        }
        l.peer = peer.to_string();
        l.fireteam = fireteam;
        self.board.write(&live);
    }
}

impl Drop for Announced {
    fn drop(&mut self) {
        let mut live = self.board.live.lock().unwrap_or_else(|e| e.into_inner());
        live.remove(&self.id);
        self.board.write(&live);
    }
}

fn query_on() -> bool {
    std::env::var("D1_DISCORD_STATUS_QUERY").is_ok_and(|v| v.trim() == "1")
}

fn board() -> Option<&'static Arc<Board>> {
    static B: OnceLock<Option<Arc<Board>>> = OnceLock::new();
    B.get_or_init(|| {
        let writer = Writer::from_env();
        if writer.is_none() && !query_on() {
            return None;
        }
        Some(Board::new(writer))
    })
    .as_ref()
}

/// The host serves activity `index` to a connection. Keep the result while it is in it.
pub fn announce(index: u16, peer: &str, fireteam: usize) -> Option<Announced> {
    Some(board()?.join(index, peer, fireteam))
}

/// Answer the relay server's questions on `listener`'s address (the same port, UDP). A failure to
/// bind costs the Discord status only.
pub async fn serve_queries(listener: SocketAddr) {
    if !query_on() || !listener.ip().is_loopback() {
        return;
    }
    let Some(board) = board() else { return };
    let sock = match tokio::net::UdpSocket::bind(listener).await {
        Ok(s) => s,
        Err(e) => return tracing::warn!("D1_DISCORD_STATUS_QUERY: cannot bind {listener}/udp: {}", e.kind()),
    };
    let board = board.clone();
    tokio::spawn(async move {
        let mut buf = vec![0u8; 4096];
        loop {
            match sock.recv_from(&mut buf).await {
                Ok((n, from)) if from.ip().is_loopback() => {
                    if let Some(reply) = board.answer(&buf[..n]) {
                        let _ = sock.send_to(&reply, from).await;
                    }
                }
                Ok(_) => {}
                Err(_) => tokio::time::sleep(std::time::Duration::from_millis(50)).await,
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    fn board(writer: Option<Arc<Mutex<Writer>>>) -> Arc<Board> {
        let names = d1_status::parse_tables("0\tx\tTower\tACTIVITY_TYPE_SOCIAL\tcity_tower_default1\n5\tx\tDust Palace\tStrike\tm\n", "");
        Arc::new(Board { names, writer, live: Mutex::default() })
    }

    fn ask(b: &Board, peers: &[&str]) -> serde_json::Value {
        let reply = b.answer(&serde_json::to_vec(peers).unwrap()).unwrap();
        serde_json::from_slice::<serde_json::Value>(&reply).unwrap()["status"].clone()
    }

    #[test]
    fn each_player_is_told_only_their_own_latest_activity() {
        let b = board(None);
        let tower = b.join(0, "", 1);
        tower.seen("127.0.0.1:1000", 1);
        let strike = b.join(5, "", 1);
        strike.seen("127.0.0.1:2000", 3);
        assert_eq!(ask(&b, &["127.0.0.1:1000"])["details"], "The Tower");
        assert_eq!(ask(&b, &["127.0.0.1:2000"])["state"], "Strike \u{b7} Fireteam of 3");
        assert_eq!(ask(&b, &["127.0.0.1:1000", "127.0.0.1:2000"])["details"], "Dust Palace", "the latest joined");
        assert!(ask(&b, &["127.0.0.1:3000"]).is_null() && ask(&b, &[]).is_null());
        drop(strike);
        assert!(ask(&b, &["127.0.0.1:2000"]).is_null());
        assert!(b.answer(b"not json").is_none());
        drop(tower);
    }

    #[test]
    fn joining_again_is_never_nowhere() {
        let b = board(None);
        let first = b.join(5, "127.0.0.1:1000", 3);
        let again = b.join(5, "127.0.0.1:1000", 3); // before the first is dropped, as the instance does
        assert_eq!(ask(&b, &["127.0.0.1:1000"])["state"], "Strike \u{b7} Fireteam of 3");
        drop(first);
        assert_eq!(ask(&b, &["127.0.0.1:1000"])["details"], "Dust Palace");
        drop(again);
    }

    #[test]
    fn the_names_need_no_worlds_folder() {
        // Mission 1 and the Tower reached through it start without D1_AH_WORLDS
        let b = Board::new(None);
        let tower = b.join(0, "127.0.0.1:1", 1);
        assert_eq!(ask(&b, &["127.0.0.1:1"])["details"], "The Tower");
        let mission = b.join(crate::state::ActivityInstance::DEFAULT_ACTIVITY_INDEX, "127.0.0.1:1", 1);
        assert_ne!(ask(&b, &["127.0.0.1:1"])["details"], "In an activity");
        drop((tower, mission));
    }

    #[test]
    fn the_file_follows_the_latest_activity_and_returns_to_orbit() {
        let dir = std::env::temp_dir().join(format!("d1-discord-host-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let path = dir.join("s.json");
        let b = board(Some(Arc::new(Mutex::new(Writer::new(path.clone())))));
        let shows = |want: &str| {
            let t = std::time::Instant::now();
            loop {
                let v: serde_json::Value = serde_json::from_str(&std::fs::read_to_string(&path).unwrap()).unwrap();
                if v["details"] == want {
                    break v;
                }
                assert!(t.elapsed().as_secs() < 4, "{want} never arrived: {v}");
                std::thread::sleep(std::time::Duration::from_millis(20));
            }
        };
        let mission = b.join(5, "", 1);
        let public = b.join(5, "", 1);
        assert!(shows("Dust Palace")["small_image"].as_str().unwrap().ends_with("badge_host.png"));
        drop(public); // leaving the public area: the mission's connection is still there
        assert_eq!(ask(&b, &[""])["details"], "Dust Palace");
        drop(mission);
        shows("Orbit");
        std::fs::remove_dir_all(&dir).ok();
    }
}
