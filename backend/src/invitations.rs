//! Invitations into a fireteam's session: who asked whom into which one. The console's network kept them and its system
//! software showed them; here they wait in memory until the invited player's game asks (npwebapi.rs), for a short time.
//!
//! What a player's game sends is not trusted: names and ids are checked, one sender has one invitation waiting for a
//! player (a newer one takes its place), and neither a player's list nor a sender's can grow without end.

use std::time::{Duration, Instant};

/// How long an invitation waits for its answer.
pub const LIFETIME: Duration = Duration::from_secs(120);
/// A sender can invite the same player again after this.
pub const AGAIN: Duration = Duration::from_secs(10);
/// Waiting for one player, and from one sender.
pub const MOST: usize = 16;

#[derive(Clone, Debug, PartialEq)]
pub struct Invitation {
    pub number: u64,
    pub from: String,
    pub to: String,
    pub session: String,
    sent: Instant,
    /// Taken or refused: kept until AGAIN has passed, so an answer doesn't let the sender ask again at once.
    answered: bool,
}

#[derive(Default)]
pub struct Invitations {
    last: u64,
    all: Vec<Invitation>,
}

/// A player's name as the port's `name` setting allows it: 1 to 16 letters, digits, - or _.
pub fn is_player_name(name: &str) -> bool {
    (1..=16).contains(&name.len()) && name.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'-' || c == b'_')
}

impl Invitations {
    fn forget_old(&mut self, now: Instant) {
        self.all.retain(|i| now.duration_since(i.sent) < if i.answered { AGAIN } else { LIFETIME });
    }

    /// Keeps an invitation, in place of the sender's last to this player. None: too soon after that one, or too many wait.
    pub fn send(&mut self, from: &str, to: &str, session: &str, now: Instant) -> Option<u64> {
        self.forget_old(now);
        if self.all.iter().any(|i| i.from == from && i.to == to && now.duration_since(i.sent) < AGAIN) {
            return None;
        }
        let others = |of: &dyn Fn(&Invitation) -> bool| self.all.iter().filter(|i| of(i) && !(i.from == from && i.to == to)).count();
        if others(&|i| i.to == to) >= MOST || others(&|i| i.from == from) >= MOST {
            return None;
        }
        self.all.retain(|i| !(i.from == from && i.to == to));
        self.last += 1;
        self.all.push(Invitation {
            number: self.last,
            from: from.into(),
            to: to.into(),
            session: session.into(),
            sent: now,
            answered: false,
        });
        Some(self.last)
    }

    /// Those waiting for a player, the oldest first. `open`: the sender is still in the session, and the player isn't.
    pub fn waiting(&mut self, to: &str, now: Instant, open: impl Fn(&Invitation) -> bool) -> Vec<Invitation> {
        self.forget_old(now);
        self.all.iter().filter(|i| i.to == to && !i.answered && open(i)).cloned().collect()
    }

    /// The player's answer, yes or no: the invitation is used up. None: it isn't there (any more), or is another player's.
    pub fn answer(&mut self, to: &str, number: u64, now: Instant) -> Option<Invitation> {
        self.forget_old(now);
        let i = self.all.iter_mut().find(|i| i.number == number && i.to == to && !i.answered)?;
        i.answered = true;
        Some(i.clone())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const S: &str = "D1B-00000001-0000-0000-0000-000000000001";
    fn after(t: Instant, seconds: u64) -> Instant {
        t + Duration::from_secs(seconds)
    }

    #[test]
    fn names() {
        for good in ["a", "Guardian", "a-B_9", "0123456789abcdef"] {
            assert!(is_player_name(good), "{good}");
        }
        for bad in ["", "0123456789abcdefg", "a b", "a/b", "é", "a\"", "a\n"] {
            assert!(!is_player_name(bad), "{bad}");
        }
    }

    #[test]
    fn waits_for_its_player_only_and_ends() {
        let (mut all, t) = (Invitations::default(), Instant::now());
        let n = all.send("lizard", "guardian2", S, t).unwrap();
        let list = all.waiting("guardian2", t, |_| true);
        assert_eq!((list.len(), list[0].number, list[0].from.as_str(), list[0].session.as_str()), (1, n, "lizard", S));
        assert!(all.waiting("lizard", t, |_| true).is_empty() && all.waiting("other", t, |_| true).is_empty());
        assert!(all.waiting("guardian2", t, |_| false).is_empty(), "a session that has ended");
        assert_eq!(all.waiting("guardian2", after(t, 119), |_| true).len(), 1);
        assert!(all.waiting("guardian2", after(t, 120), |_| true).is_empty());
        assert!(all.answer("guardian2", n, after(t, 120)).is_none());
        assert!(all.all.is_empty());
    }

    #[test]
    fn answered_once_by_its_player() {
        let (mut all, t) = (Invitations::default(), Instant::now());
        let n = all.send("lizard", "guardian2", S, t).unwrap();
        assert!(all.answer("lizard", n, t).is_none() && all.answer("other", n, t).is_none() && all.answer("guardian2", n + 1, t).is_none());
        assert_eq!(all.answer("guardian2", n, t).unwrap().from, "lizard");
        assert!(all.answer("guardian2", n, t).is_none() && all.waiting("guardian2", t, |_| true).is_empty());
        assert!(all.send("lizard", "guardian2", S, after(t, 9)).is_none(), "refused: not again at once");
        assert!(all.send("lizard", "guardian2", S, after(t, 10)).is_some());
    }

    #[test]
    fn one_from_each_sender() {
        let (mut all, t) = (Invitations::default(), Instant::now());
        let first = all.send("lizard", "guardian2", S, t).unwrap();
        assert!(all.send("lizard", "guardian2", S, after(t, 9)).is_none());
        let second = all.send("lizard", "guardian2", "another", after(t, 10)).unwrap();
        all.send("third", "guardian2", S, after(t, 10)).unwrap();
        let list = all.waiting("guardian2", after(t, 10), |_| true);
        assert_eq!(list.iter().map(|i| (i.number, i.session.as_str())).collect::<Vec<_>>(), [(second, "another"), (second + 1, S)]);
        assert!(all.answer("guardian2", first, after(t, 10)).is_none(), "the one it replaced");
    }

    #[test]
    fn bounded() {
        let (mut all, t) = (Invitations::default(), Instant::now());
        for i in 0..MOST {
            assert!(all.send(&format!("from{i}"), "one", S, t).is_some() && all.send("many", &format!("to{i}"), S, t).is_some());
        }
        assert!(all.send("late", "one", S, t).is_none() && all.send("many", "late", S, t).is_none());
        assert_eq!(all.all.len(), 2 * MOST);
        // a full list still takes a newer one in an old one's place, and is empty again in time
        assert!(all.send("from0", "one", S, after(t, 10)).is_some());
        assert!(all.send("late", "one", S, after(t, 120)).is_some());
    }
}
