// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//! The player's Discord status on hosted servers. The relay server asks the set's activity host what
//! the player of this session is doing, naming the addresses its own connections for this session
//! come from (never anything the client says), and sends the answer down the session as a STATUS
//! frame; the client writes it to `D1_DISCORD_STATUS_FILE`. Only a client that asked for it in its
//! Hello is sent the frame: an older one would end the session on a type it does not know.
//!
//! The file never keeps an activity nobody vouches for: a set that stops answering is shown as orbit
//! after [`STALE`], and so is a dropped session, until the next real answer.

use crate::mux::OutQueue;
use crate::frame::{Frame, MAX_STATUS};
use d1_status::{Badge, Status, Writer, IMAGES};
use std::collections::HashMap;
use std::net::SocketAddr;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tokio::net::UdpSocket;

/// The set's activity host: its TCP port, and its status question on the same UDP port.
pub const AH_PORT: u16 = 4110;
/// The game's BAP connection: once one is open the player has signed on.
const BAP_PORT: u16 = 3075;

const EVERY: Duration = Duration::from_secs(2);
const ANSWER_WITHIN: Duration = Duration::from_millis(500);
/// Unanswered this long, what was sent last is no longer shown.
pub const STALE: Duration = Duration::from_secs(30);

/// What a server session has connected to on its player's behalf.
#[derive(Default)]
pub struct Dialed {
    /// Stream id to our own address of the connection to the activity host.
    ah: Mutex<HashMap<u32, SocketAddr>>,
    signed_on: AtomicBool,
}

/// Held while the stream runs.
pub struct DialedStream(Arc<Dialed>, u32);

impl Drop for DialedStream {
    fn drop(&mut self) {
        self.0.ah.lock().unwrap().remove(&self.1);
    }
}

impl Dialed {
    /// Stream `id` to the allowlisted `port` is connected from `local`.
    pub fn connected(self: &Arc<Self>, id: u32, port: u16, local: Option<SocketAddr>) -> DialedStream {
        if port == BAP_PORT {
            self.signed_on.store(true, Ordering::Relaxed);
        }
        if let (AH_PORT, Some(a)) = (port, local) {
            self.ah.lock().unwrap().insert(id, a);
        }
        DialedStream(self.clone(), id)
    }

    fn peers(&self) -> Vec<String> {
        self.ah.lock().unwrap().values().map(|a| a.to_string()).collect()
    }
}

#[derive(serde::Deserialize)]
struct Answer {
    status: Option<Status>,
}

/// One question to the activity host at `ah`. None: no answer (an older set, or not up).
async fn ask(sock: &UdpSocket, peers: &[String]) -> Option<Answer> {
    let mut buf = vec![0u8; 4096];
    while sock.try_recv(&mut buf).is_ok() {} // a late answer to an earlier question
    sock.send(&serde_json::to_vec(peers).ok()?).await.ok()?;
    let n = tokio::time::timeout(ANSWER_WITHIN, sock.recv(&mut buf)).await.ok()?.ok()?;
    serde_json::from_slice(&buf[..n]).ok()
}

fn send(out: &OutQueue, s: &Status) -> bool {
    match serde_json::to_vec(s) {
        Ok(json) if json.len() <= MAX_STATUS => out.send(&Frame::Status(json)),
        _ => return false,
    }
    true
}

/// Keep the client told until its session is gone. A set that never answers is told nothing.
pub async fn push(dialed: Arc<Dialed>, out: OutQueue, ah: SocketAddr, badge: Badge, stale: Duration) {
    let sock = match UdpSocket::bind("0.0.0.0:0").await {
        Ok(s) if s.connect(ah).await.is_ok() => s,
        _ => return tracing::warn!("Discord status: no socket to ask the set with"),
    };
    let mut sent: Option<Status> = None;
    let mut answered = Instant::now();
    let mut tick = tokio::time::interval(EVERY);
    while !out.gone() {
        tick.tick().await;
        let Some(answer) = ask(&sock, &dialed.peers()).await else {
            if sent.is_some() && answered.elapsed() >= stale && send(&out, &d1_status::orbit().badged(badge)) {
                sent = None; // the next real answer is sent, whatever it says
            }
            continue;
        };
        answered = Instant::now();
        let orbit = || dialed.signed_on.load(Ordering::Relaxed).then(d1_status::orbit);
        let Some(now) = answer.status.or_else(orbit).map(|s| s.badged(badge)) else { continue };
        if sent.as_ref() != Some(&now) && send(&out, &now) {
            sent = Some(now);
        }
    }
}

/// What a server may put on a player's profile: the project's own pictures, and lines of at most
/// Discord's length without control characters.
fn cleaned(mut s: Status) -> Status {
    for t in [&mut s.details, &mut s.state, &mut s.large_text, &mut s.small_text] {
        t.retain(|c| !c.is_control());
        let mut n = t.len().min(127);
        while !t.is_char_boundary(n) {
            n -= 1;
        }
        t.truncate(n);
    }
    for url in [&mut s.large_image, &mut s.small_image] {
        let ours = url.strip_prefix(IMAGES).is_some_and(|f| {
            f.len() <= 32 && !f.contains("..") && f.bytes().all(|b| b.is_ascii_lowercase() || b == b'_' || b == b'.')
        });
        if !ours {
            url.clear();
        }
    }
    s
}

/// The client's side: what to do with a STATUS frame's payload. Empty: the session is lost, so what
/// was shown gives way to orbit (nothing is written where nothing was shown).
pub fn file_writer(path: PathBuf) -> Arc<dyn Fn(&[u8]) + Send + Sync> {
    let w = Arc::new(Mutex::new(Writer::new(path)));
    let shown = AtomicBool::new(false);
    Arc::new(move |json| {
        if json.is_empty() {
            if shown.load(Ordering::Relaxed) {
                d1_status::set_shared(&w, d1_status::orbit());
            }
        } else if let Ok(s) = serde_json::from_slice::<Status>(json) {
            shown.store(true, Ordering::Relaxed);
            d1_status::set_shared(&w, cleaned(s));
        }
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_activity_host_connections_are_named_and_only_while_they_run() {
        let d = Arc::new(Dialed::default());
        let a = d.connected(1, AH_PORT, Some("127.0.0.1:5000".parse().unwrap()));
        let _b = d.connected(2, 443, Some("127.0.0.1:5001".parse().unwrap()));
        assert_eq!(d.peers(), ["127.0.0.1:5000"]);
        assert!(!d.signed_on.load(Ordering::Relaxed));
        let _c = d.connected(3, BAP_PORT, None);
        assert!(d.signed_on.load(Ordering::Relaxed));
        drop(a);
        assert!(d.peers().is_empty());
    }

    #[test]
    fn a_foreign_server_puts_no_picture_and_no_flood_on_a_profile() {
        let good = format!("{IMAGES}strike.jpg");
        let s = cleaned(Status {
            details: "a\nb".into(),
            state: "\u{e9}".repeat(100),
            large_image: "https://elsewhere.invalid/x.png".into(),
            small_image: format!("{IMAGES}../../x.png"),
            ..Status::default()
        });
        assert_eq!(s.details, "ab");
        assert_eq!(s.state.len(), 126);
        assert!(s.large_image.is_empty() && s.small_image.is_empty());
        assert_eq!(cleaned(Status { large_image: good.clone(), ..Status::default() }).large_image, good);
    }

    #[tokio::test]
    async fn a_set_that_stops_answering_is_shown_as_orbit_until_it_answers_again() {
        let set = UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let (out, mut rx) = crate::mux::out_queue();
        let task = tokio::spawn(push(Arc::default(), out, set.local_addr().unwrap(), Badge::Solo, Duration::from_secs(3)));
        let mut buf = [0u8; 512];
        let answer = br#"{"status":{"details":"Dust Palace"}}"#;
        let mut seen = Vec::new();
        // answer once, stay silent until orbit was sent, then answer again
        let mut quiet = false;
        while seen.len() < 3 {
            tokio::select! {
                got = set.recv_from(&mut buf) => {
                    let (_, from) = got.unwrap();
                    if !quiet {
                        set.send_to(answer, from).await.unwrap();
                    }
                }
                frame = rx.recv() => {
                    let Frame::Status(json) = Frame::decode(&frame.unwrap()).unwrap() else { panic!("not STATUS") };
                    seen.push(serde_json::from_slice::<Status>(&json).unwrap().details);
                    quiet = seen.len() == 1;
                }
            }
        }
        assert_eq!(seen, ["Dust Palace", "Orbit", "Dust Palace"]);
        task.abort();
    }
}
