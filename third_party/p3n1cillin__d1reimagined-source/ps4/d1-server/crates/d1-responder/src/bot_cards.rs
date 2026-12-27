// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//! What the games are told of a bot in the fireteam (`fireteam-bots` in the activity host's control file): its Guardian's
//! look and gear, and its name.
//!
//! A game asks for the cards of every fireteam member by account: contact and peer view (family 0), contact and roster card
//! (family 2). A bot has no account in the player store. It gets the cards of the server's own player with its own keys in
//! them: the contacts (`0x808018B7`) hold the account at `+0x00`, the link key at `+0x08` and the name at `+0x10`; the peer
//! view (`0x808017FD`) and the card (`0x80801810`) hold the link key at `+0x00`.

use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use d1_mp::identity::bot_ids;

type Cards = Vec<(String, Vec<u8>)>;

/// How many bots can be asked for (the member seats of an activity).
const MOST: usize = 20;
/// The link key's distance from the character's id, as in the stock cards.
const LINK: u64 = 0x400;
const NAME: std::ops::Range<usize> = 0x10..0x44;

/// Which bot has this account, if one does.
pub fn bot_of(account: u64) -> Option<usize> {
    (0..MOST).find(|n| bot_ids(*n)[1] == account)
}

/// `(tag, is it a contact)` of a card by its file name's family and type.
fn kind(name: &str) -> Option<(&'static str, bool)> {
    Some(match name.get(..4)? {
        "f0t0" | "f2t0" => ("0x808018B7", true),
        "f0t1" => ("0x808017FD", false),
        "f2t1" => ("0x80801810", false),
        _ => return None,
    })
}

/// Write bot `n`'s keys (and name) into a decoded card. Returns the key it is served under.
fn rekey(card: &mut [u8], contact: bool, n: usize) -> Option<u64> {
    let [_, account, character] = bot_ids(n);
    let link = character + LINK;
    if card.len() < if contact { NAME.end } else { 8 } {
        return None;
    }
    if !contact {
        card[..8].copy_from_slice(&link.to_le_bytes());
        return Some(link);
    }
    card[..8].copy_from_slice(&account.to_le_bytes());
    card[8..16].copy_from_slice(&link.to_le_bytes());
    card[NAME].fill(0);
    let name: Vec<u8> = format!("Bot {}", n + 1).encode_utf16().flat_map(u16::to_le_bytes).collect();
    card[NAME.start..NAME.start + name.len()].copy_from_slice(&name);
    Some(account)
}

/// Bot `n`'s cards, made from `own`. None (said once in the log) when one of them can not be read or written.
pub fn cards(n: usize, own: &Cards) -> Option<Cards> {
    static MADE: OnceLock<Mutex<HashMap<(usize, String), (Vec<u8>, (String, Vec<u8>))>>> = OnceLock::new();
    let oracle = crate::vendor::oracle_path();
    let mut out = Cards::new();
    for (name, payload) in own {
        let Some((tag, contact)) = kind(name) else { continue };
        let mut made = MADE.get_or_init(Default::default).lock().unwrap_or_else(|e| e.into_inner());
        if let Some((from, card)) = made.get(&(n, name.clone())) {
            if from == payload {
                out.push(card.clone());
                continue;
            }
        }
        let new = crate::vendor::decode_object(&oracle, tag, payload, "bot-card").and_then(|mut o| {
            let key = rekey(&mut o, contact, n).ok_or_else(|| anyhow::anyhow!("{} bytes", o.len()))?;
            let payload = crate::vendor::encode(&oracle, tag, &o, &crate::vendor::unique_name("bot-card"))?.0;
            Ok((format!("{}-{key:016x}.bin", &name[..4]), payload))
        });
        match new {
            Ok(card) => {
                made.insert((n, name.clone()), (payload.clone(), card.clone()));
                out.push(card);
            }
            Err(e) => {
                tracing::warn!("      ⛔ bot {n}: its card was not made from {name} ({e:#}); the other games won't see its gear");
                return None;
            }
        }
    }
    out.sort();
    Some(out).filter(|o| !o.is_empty())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_bots_account_is_told_from_a_players() {
        assert_eq!(bot_of(bot_ids(0)[1]), Some(0));
        assert_eq!(bot_of(bot_ids(5)[1]), Some(5));
        for other in [0, 0xD100_0000_0000_0001, bot_ids(0)[1] + 1, bot_ids(0)[2]] {
            assert_eq!(bot_of(other), None);
        }
    }

    #[test]
    fn a_card_gets_the_bots_keys_and_nothing_else_changes() {
        let mut view = vec![7u8; 2632];
        let link = rekey(&mut view, false, 1).unwrap();
        assert_eq!(link, bot_ids(1)[2] + LINK);
        assert_eq!(view[..8], link.to_le_bytes());
        assert!(view[8..].iter().all(|b| *b == 7), "it wears what the player wears");
        let mut contact = vec![7u8; 80];
        assert_eq!(rekey(&mut contact, true, 1), Some(bot_ids(1)[1]));
        assert_eq!(contact[8..16], link.to_le_bytes(), "the contact names the view's key");
        assert_eq!(contact[0x10..0x1C], *b"B\0o\0t\0 \0\x32\0\0\0");
        assert!(contact[0x44..].iter().all(|b| *b == 7));
        assert_eq!(rekey(&mut [0; 20], true, 0), None);
    }

    /// With the game's codec (D1_ORACLE, D1_EBOOT): the stock cards become a bot's and read back.
    #[test]
    fn the_stock_cards_become_a_bots() {
        if ["D1_ORACLE", "D1_EBOOT"].iter().any(|v| std::env::var_os(v).is_none()) {
            eprintln!("SKIP: needs the game's codec (D1_ORACLE, D1_EBOOT)");
            return;
        }
        let mut contact = vec![0u8; 80];
        contact[..8].copy_from_slice(&1u64.to_le_bytes());
        let oracle = crate::vendor::oracle_path();
        let payload = crate::vendor::encode(&oracle, "0x808018B7", &contact, "bot-card-test").unwrap().0;
        let made = cards(2, &vec![("f0t0-0000000000000001.bin".into(), payload)]).unwrap();
        assert_eq!(made[0].0, format!("f0t0-{:016x}.bin", bot_ids(2)[1]));
        let back = crate::vendor::decode_object(&oracle, "0x808018B7", &made[0].1, "bot-card-back").unwrap();
        assert_eq!(back[..8], bot_ids(2)[1].to_le_bytes());
    }
}
