//! A wipe: everybody is dead in a darkness zone, and the running phase begins again.
//!
//! The clients and the host go through it together. The host's side is in the membership (`0x80800C93` in the region
//! table block: `{u8 number, i3 state, i32}`), each client's in its authoritative data (`0x80800C21`: `{i3 state, u8
//! number, i32 since}`). As this build's client does it (`003d5b10`, each frame):
//!
//! - its state leaves 0 when the host's is neither 0 nor 4: it takes the number and fades the screen out;
//! - 1 to 2 at once, 2 to 3 when the screen is black, 3 to 4 after some seconds;
//! - at 4 it waits for the host's 4 and for a lifetime players can spawn in (3 or 4). Then the player is made anew, the
//!   screen comes back and it is at 0;
//! - while its state is not 0, or the host's is not 0, nobody spawns (`003d5f30`); after 120 s it gives up and goes to
//!   orbit (`002a2990`).
//!
//! So the host asks (1), waits until every screen is black, puts the world back behind them, says that it has (4), and
//! goes back to 0 when every client is. The countdown before it, and the lifetime's 0 while the world is put back, are
//! the live host's (D1 Reimagined's capture of two wipes: 7.0 s from the row's countdown to the fade).

use std::collections::{HashMap, HashSet};
use std::time::{Duration, Instant};

/// From the last death to the countdown on the screens, and its length.
pub const NOTICE: Duration = Duration::from_millis(600);
pub const COUNTDOWN: Duration = Duration::from_secs(7);
/// How long the host waits for clients that say nothing (ours).
const PATIENCE: Duration = Duration::from_secs(40);
/// The client's state with its screen black, waiting for the host.
const BLACK: i64 = 4;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub enum Step {
    #[default]
    None,
    /// all are dead
    Noticed,
    /// the countdown is on the screens
    Countdown,
    /// the screens go black
    Fading,
    /// they are black: the world is put back
    PuttingBack,
    /// it is done: the players come back
    Returning,
}

#[derive(Default)]
pub struct Wipe {
    step: Step,
    since: Option<Instant>,
    /// counts the wipes, for the clients
    number: u8,
    /// the bubble that is a darkness zone now
    pub dark: Option<i32>,
    /// by connection: who is dead, how far each client is, and whose scripts have begun the phase again
    dead: HashSet<u64>,
    clients: HashMap<u64, i64>,
    begun: HashSet<u64>,
}

impl Wipe {
    pub fn step(&self) -> Step {
        self.step
    }

    /// The membership's `(number, state)`.
    pub fn host_state(&self) -> (u8, i64) {
        let state = match self.step {
            Step::None | Step::Noticed | Step::Countdown => 0,
            Step::Fading | Step::PuttingBack => 1,
            Step::Returning => 4,
        };
        (self.number, state)
    }

    /// A player died. (During the wipe itself the client may take away who still lies there.)
    pub fn died(&mut self, who: u64) {
        if matches!(self.step, Step::None | Step::Noticed) {
            self.dead.insert(who);
        }
    }

    /// Somebody is dead and not back yet.
    pub fn somebody_down(&self) -> bool {
        !self.dead.is_empty()
    }

    pub fn came_back(&mut self, who: u64) {
        self.dead.remove(&who);
    }

    /// A client says how far it is.
    pub fn client(&mut self, who: u64, state: i64) {
        self.clients.insert(who, state);
    }

    /// A client's scripts have begun the phase again, and the rows are put back.
    pub fn begun(&mut self, who: u64) {
        self.begun.insert(who);
    }

    fn go(&mut self, step: Step, now: Instant) {
        (self.step, self.since) = (step, Some(now));
    }

    /// The next step, if it is time. `players`: the connections of who is there; `there`: they are all in the bubble
    /// where the phase begins. True when the membership has something new to say.
    pub fn advance(&mut self, players: &[u64], there: bool, now: Instant) -> bool {
        let before = self.host_state();
        self.dead.retain(|p| players.contains(p));
        let waited = self.since.map_or(Duration::ZERO, |t| now.saturating_duration_since(t));
        let late = waited >= PATIENCE;
        let all = |f: &dyn Fn(&u64) -> bool| !players.is_empty() && players.iter().all(f);
        match self.step {
            Step::None if self.dark.is_some() && all(&|p| self.dead.contains(p)) => self.go(Step::Noticed, now),
            Step::None => {}
            // (somebody was brought back, or the phase is over)
            Step::Noticed if self.dark.is_none() || !all(&|p| self.dead.contains(p)) => self.go(Step::None, now),
            Step::Noticed if waited >= NOTICE => self.go(Step::Countdown, now),
            Step::Countdown if waited >= COUNTDOWN => {
                self.number = self.number.wrapping_add(1);
                self.clients.clear();
                self.begun.clear();
                self.go(Step::Fading, now);
            }
            Step::Fading if late || all(&|p| self.clients.get(p) == Some(&BLACK)) => self.go(Step::PuttingBack, now),
            Step::PuttingBack if late || there && all(&|p| self.begun.contains(p)) => {
                self.dead.clear();
                self.go(Step::Returning, now);
            }
            Step::Returning if late || all(&|p| self.clients.get(p) == Some(&0)) => self.go(Step::None, now),
            _ => {}
        }
        self.host_state() != before
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_wipe_waits_for_every_client() {
        let (mut w, t) = (Wipe::default(), Instant::now());
        let s = |n: f64| t + Duration::from_secs_f64(n);
        let both = [1, 2];
        // nothing happens outside a darkness zone, nor while one stands
        w.died(1);
        w.died(2);
        assert!(!w.advance(&both, true, s(0.0)) && w.step() == Step::None);
        w.dark = Some(4);
        w.came_back(2);
        w.advance(&both, true, s(1.0));
        assert_eq!(w.step(), Step::None);
        w.died(2);
        w.advance(&both, true, s(2.0));
        assert_eq!(w.step(), Step::Noticed);
        w.advance(&both, true, s(2.7));
        assert_eq!((w.step(), w.host_state()), (Step::Countdown, (0, 0)));
        assert!(!w.advance(&both, true, s(9.0)));
        assert!(w.advance(&both, true, s(9.8)));
        assert_eq!((w.step(), w.host_state()), (Step::Fading, (1, 1)));
        // one screen is not enough, nor are the scripts of one, nor a player still on the way
        w.client(1, 4);
        w.client(2, 3);
        assert!(!w.advance(&both, true, s(12.0)) && w.step() == Step::Fading);
        w.client(2, 4);
        w.advance(&both, true, s(13.0));
        assert_eq!((w.step(), w.host_state()), (Step::PuttingBack, (1, 1)));
        w.begun(1);
        w.advance(&both, true, s(14.0));
        w.begun(2);
        w.advance(&both, false, s(14.0));
        assert_eq!(w.step(), Step::PuttingBack);
        assert!(w.advance(&both, true, s(14.1)));
        assert_eq!(w.host_state(), (1, 4));
        w.client(1, 0);
        w.advance(&both, true, s(15.0));
        assert_eq!(w.step(), Step::Returning);
        // the other left
        assert!(w.advance(&[1], true, s(15.1)));
        assert_eq!((w.step(), w.host_state()), (Step::None, (1, 0)));
        // nobody is dead any more
        assert!(!w.advance(&[1], true, s(16.0)) && w.step() == Step::None);
    }

    #[test]
    fn a_silent_client_does_not_hold_it_up_for_good() {
        let (mut w, t) = (Wipe { dark: Some(4), ..Default::default() }, Instant::now());
        w.died(1);
        for n in 0..200 {
            w.advance(&[1], true, t + Duration::from_secs(n));
        }
        assert_eq!((w.step(), w.host_state().0), (Step::None, 1));
    }
}
