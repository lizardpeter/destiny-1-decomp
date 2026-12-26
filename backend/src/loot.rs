//! World loot: an item the character is owed, lying in the world until the player walks onto it
//! (docs/mission-scripts.md, "The starter rifle").
//!
//! 1. The profile holds a pending record (`0x80801829`, 64 of them at the character's `+0x3E98`): the item's row, a source
//!    kind (3 and 5 are world drops, `00588e20`) and a nonce {i32, i64}.
//! 2. The host sends the incident 1851 with the same nonce, a position and a bubble (`0x80800CB6`). The client queues it
//!    (`00532e00`, `00589f70`, `00589e80`) and makes the item there once it has both halves, while the player is in that
//!    bubble (`005896a0`; `0012d700` for the bubble).
//! 3. Walking onto it sends the world server request 0x259 {source kind, nonce}. The answer is a status and the nonce;
//!    the item comes with the next profile, from which the record is gone.

use crate::invest::{self, Value};
use crate::sensor::RowKey;
use serde::{Deserialize, Serialize};

/// The incident that announces a world drop.
pub const INCIDENT_WORLD_LOOT: u32 = 1851;
const INCIDENT_BODY: &str = "0x80800cb6";
/// The request that claims one, and its answer.
pub const CLAIM: u16 = 0x259;
/// A world drop, among the source kinds.
const WORLD_DROP: i64 = 3;
/// How many records a character has room for.
const RECORDS: usize = 64;

/// The Khvostov 7G-02: what the capture of A Guardian Rises has in the Breach (D1 Reimagined's notes: content row 3598).
pub const KHVOSTOV: u32 = 481987224;

/// An item a character is owed.
#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
pub struct Pending {
    pub item: u32,
    /// the nonce, with 1 in front of it as in the capture
    pub id: i64,
    /// what owes it (`Offer::source`): it is owed, and paid, once
    pub source: String,
}

/// An item that lies in the world where a mission's script makes an object.
#[derive(Clone, Copy, Debug)]
pub struct Offer {
    pub source: &'static str,
    pub item: u32,
    pub position: [f32; 3],
}

/// The Breach's `o_weapon`, the marker of "get a weapon". The live host sent the drop when the mission came to it, at
/// this position, which is the object's own (D1 Reimagined's notes and recorded steps).
const STARTER_RIFLE: (RowKey, Offer) = (
    RowKey { group: 0x992B_B471, kind: crate::sensor::kind::OBJECT, index: 6 },
    Offer { source: "starter rifle", item: KHVOSTOV, position: [410.644, -794.385, 17.723] },
);

/// What lies where a script makes `object`.
pub fn at_object(object: RowKey) -> Option<&'static Offer> {
    static O: (RowKey, Offer) = STARTER_RIFLE;
    (O.0 == object).then_some(&O.1)
}

/// Owe the active character an offer's item: the nonce of its record, or None when it has had it already. One not
/// picked up in an earlier run is the same one again.
pub fn owe(offer: &Offer) -> Option<i64> {
    let id = crate::account::with(|a| {
        let active = a.active?;
        let created = a.items_created;
        let ch = a.characters.iter_mut().find(|c| c.id == active)?;
        if ch.loot_received.iter().any(|s| s == offer.source) {
            return None;
        }
        if let Some(p) = ch.loot.iter().find(|p| p.source == offer.source) {
            return Some(p.id);
        }
        if ch.loot.len() >= RECORDS {
            return None;
        }
        // unique in the account; the high half says whose it is in a log
        let id = 0x1007_0000_0000 + created * RECORDS as i64 + ch.loot.len() as i64 + 1;
        ch.loot.push(Pending { item: offer.item, id, source: offer.source.to_string() });
        Some(id)
    })?;
    invest::mark_profile_dirty();
    Some(id)
}

/// {{key, id}, word}: `0x808018FF`.
fn nonce(id: i64) -> Value {
    let pair = Value::Struct(vec![Some(Value::Int(1)), Some(Value::Int(id))]);
    Value::Struct(vec![Some(pair), Some(Value::Int(1))])
}

/// The character's pending records (`0x80801701` `+8`), an unused one with row -1.
pub fn records_value(pending: &[Pending]) -> Value {
    let row = |item: u32| crate::gear::by_hash(item).map(|r| r.index as i64);
    let mut rows: Vec<Option<Value>> = pending
        .iter()
        .take(RECORDS)
        .filter_map(|p| Some((p, row(p.item)?)))
        .map(|(p, row)| Some(Value::Struct(vec![Some(Value::Int(row)), Some(Value::Int(1)), Some(Value::Int(WORLD_DROP)), Some(nonce(p.id)), None])))
        .collect();
    rows.resize(RECORDS, Some(Value::Struct(vec![Some(Value::Int(-1)), None, None, None, None])));
    Value::Struct(vec![None, Some(Value::Array(rows))])
}

/// The host's announcement of a drop: the envelope of message 18. `host` is the activity host's own id: the client
/// passes by an incident addressed (`+0x40`) to anyone else (`00534280`, and D1 Reimagined found so).
pub fn announcement(id: i64, offer: &Offer, host: u64, bubble: i32) -> Vec<u8> {
    let (int, flag) = (|v: i64| Some(Value::Int(v)), Some(Value::Bool(false)));
    let nonce = Value::Struct(vec![int(1), Some(Value::Struct(vec![int(1), int(id)]))]);
    let mut to = vec![int(-1), flag.clone(), flag.clone(), flag];
    to.extend((0..10).map(|i| int(if i == 6 { host as i64 } else { 0 })));
    let place = offer.position.iter().map(|v| Some(Value::Float(*v))).collect();
    let body = Value::Struct(vec![Some(nonce), Some(Value::Struct(to)), int(0), Some(Value::Struct(place)), int(bubble as i64)]);
    let mut w = invest::BitWriter::default();
    invest::encode(&mut w, INCIDENT_BODY, &body);
    crate::ah::encode_envelope(&crate::ah::Incidents { incidents: vec![INCIDENT_WORLD_LOOT], body: w.finish() })
}

/// A claim's body {source kind, {{key, id}, word}}: its id.
fn claimed(body: &Value) -> Option<i64> {
    let part = |v: &Value, i: usize| if let Value::Struct(f) = v { f.get(i).cloned().flatten() } else { None };
    Some(part(&part(&part(body, 1)?, 0)?, 1)?.int())
}

/// Give character `k` an item: into the equipment slot when that is empty, and the slot opens.
fn give(a: &mut crate::account::Account, k: usize, hash: u32, state: &crate::progression::Unlocks, offset: i64) -> Result<(), String> {
    let row = crate::gear::by_hash(hash).ok_or("no such item")?;
    let carried = crate::inventory::room(&a.characters[k].items, hash) >= 1;
    if !carried && !crate::inventory::lost_items_room(&a.characters[k].lost_items) {
        return Err("its bucket and Lost Items are full".to_string());
    }
    let mut item = crate::account::new_item(a, offset, hash);
    crate::gear::make_instance(&mut item, state)?;
    // the slot's own expression and the item's: what is true wherever this item can be used
    let (flags, _) = crate::gear::equip_flags(row);
    let ch = &mut a.characters[k];
    for f in flags {
        ch.flags.insert(f, 2);
    }
    let worn = ch.items.iter().any(|i| i.equipped && crate::gear::by_hash(i.hash).is_some_and(|r| r.equipment_row == row.equipment_row));
    item.equipped = carried && !worn && row.equipment_row.is_some();
    if carried { &mut ch.items } else { &mut ch.lost_items }.push(item);
    Ok(())
}

/// Do `f` with the account and the active character's place in it, and what an item is made with.
pub(crate) fn with_active<R>(f: impl FnOnce(&mut crate::account::Account, usize, &crate::progression::Unlocks, i64) -> Result<R, String>) -> Result<R, String> {
    let active = crate::account::read(|a| a.active.and_then(|id| a.characters.iter().find(|c| c.id == id).cloned())).ok_or("no active character")?;
    let state = crate::rewards::unlock_state(&invest::flag_settings(Some(&active)), invest::server_time());
    let offset = crate::account::id_offset();
    crate::account::with(|a| {
        let k = a.characters.iter().position(|c| c.id == active.id).ok_or("the character is gone")?;
        f(a, k, &state, offset)
    })
}

/// Pay a claim to the active character: the record goes, the item comes. A claim of a record there is none of (the same
/// one again) pays nothing.
fn pay(id: i64) -> Result<Pending, String> {
    with_active(|a, k, state, offset| {
        let n = a.characters[k].loot.iter().position(|p| p.id == id).ok_or("no such record")?;
        let p = a.characters[k].loot[n].clone();
        give(a, k, p.item, state, offset)?;
        a.characters[k].loot.remove(n);
        a.characters[k].loot_received.push(p.source.clone());
        Ok(p)
    })
}

/// The incident the chest in A Guardian Rises' Breach sends when it is opened, with 1851. The server answers with the
/// class's special weapon (D1 Reimagined's F49, from a capture of the live game).
pub const INCIDENT_TUTORIAL_CHEST: u32 = 1131;

/// The special weapon of each class (Titan, Hunter, Warlock) among the tutorial's items: the Preacher Mk. 20, the
/// Calcutta-LR2 and the Tengoku FR2. The first two are seen in recordings of the mission (D1 Reimagined's notes); the
/// third is the one left of the set.
const TUTORIAL_SPECIALS: [u32; 3] = [3376481440, 1037965300, 1285470659];

/// Give the active character its class's weapon from that chest.
pub fn open_tutorial_chest() -> Result<u32, String> {
    let hash = with_active(|a, k, state, offset| {
        let hash = *TUTORIAL_SPECIALS.get(invest::creation_class(&a.characters[k].creation) as usize).ok_or("no such class")?;
        give(a, k, hash, state, offset).map(|()| hash)
    })?;
    invest::mark_profile_dirty();
    Ok(hash)
}

/// The world server's answer to a claim (`0x808017AB`): a status and the nonce. No failure status is known, so a claim
/// that pays nothing is answered all the same, as the other requests are.
pub fn answer(body: Option<&Value>) -> Value {
    let id = body.and_then(claimed).unwrap_or(0);
    match pay(id) {
        Ok(p) => {
            tracing::info!("loot: {} picked up ({}, record {id:#x})", crate::gear::by_hash(p.item).and_then(|r| r.name.as_deref()).unwrap_or("an item"), p.source);
            invest::mark_profile_dirty();
        }
        Err(e) => tracing::warn!("loot: claim of record {id:#x} pays nothing: {e}"),
    }
    Value::Struct(vec![Some(Value::Struct(vec![Some(Value::Int(0)), Some(Value::Int(0))])), Some(nonce(id))])
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The drop a capture of A Guardian Rises has, as D1 Reimagined recorded it: our bytes for the same nonce, addressee,
    /// place and bubble are the same.
    #[test]
    fn the_announcement_is_the_captured_one() {
        let hex = "0000000140000000104fb75e0b0200000000000000000000000000000000000000001e8d0000000000000940000000000000000000000010f3549bf111a6291063722d20000000c0";
        let captured: Vec<u8> = (0..hex.len() / 2).map(|i| u8::from_str_radix(&hex[2 * i..2 * i + 2], 16).unwrap()).collect();
        let sent = announcement(0x827D_BAF0, &STARTER_RIFLE.1, 0xD1A0_0000_0000_0001, 3);
        let e = crate::ah::parse_envelope(&sent).unwrap();
        assert_eq!((e.incidents, e.body), (vec![1851], captured));
    }

    #[test]
    fn the_chest_gives_the_classs_special_weapon() {
        let _store = crate::account::test_store();
        invest::new_character(String::new());
        let id = crate::account::characters()[0].id;
        assert!(invest::select_character(id));
        let hash = open_tutorial_chest().unwrap();
        let ch = crate::account::characters()[0].clone();
        assert_eq!(hash, TUTORIAL_SPECIALS[invest::creation_class(&ch.creation) as usize]);
        assert!(invest::take_profile_dirty());
        assert!(ch.items.iter().any(|i| i.hash == hash && i.equipped), "a new character has nothing in that slot");
        assert_eq!(crate::gear::by_hash(hash).unwrap().equipment_row, crate::gear::by_hash(TUTORIAL_SPECIALS[0]).unwrap().equipment_row);
    }

    #[test]
    fn a_drop_is_owed_and_paid_once() {
        let _store = crate::account::test_store();
        invest::new_character(String::new());
        let id = crate::account::characters()[0].id;
        assert!(invest::select_character(id));
        let me = || crate::account::characters()[0].clone();
        let carried = || me().items.iter().filter(|i| i.hash == KHVOSTOV).cloned().collect::<Vec<_>>();
        assert!(carried().is_empty());
        let offer = at_object(STARTER_RIFLE.0).unwrap();
        assert!(at_object(RowKey { index: 7, ..STARTER_RIFLE.0 }).is_none());

        let record = owe(offer).unwrap();
        assert!(invest::take_profile_dirty(), "the record must reach the client");
        assert_eq!(owe(offer), Some(record), "not picked up: the same record");
        // as the client reads it: row 3598 (the Khvostov's in the capture), a world drop, the nonce {1, id}, 1
        let mut w = invest::BitWriter::default();
        invest::encode(&mut w, "0x80801701", &records_value(&me().loot));
        let bytes = w.finish();
        let Value::Struct(f) = invest::decode(&mut invest::BitReader::new(&bytes), "0x80801701") else { panic!() };
        let Some(Value::Array(rows)) = &f[1] else { panic!("{:?}", f[1]) };
        assert_eq!(rows.len(), 64);
        let row = |i: usize| if let Some(Value::Struct(r)) = &rows[i] { r.clone() } else { panic!("{:?}", rows[i]) };
        assert_eq!(row(0)[..3], [Some(Value::Int(3598)), Some(Value::Int(1)), Some(Value::Int(3))]);
        assert_eq!(row(0)[3], Some(nonce(record)));
        assert_eq!(row(1)[0], Some(Value::Int(-1)));

        let claim = |id| answer(Some(&Value::Struct(vec![Some(Value::Int(3)), Some(nonce(id))])));
        let ok = Value::Struct(vec![Some(Value::Struct(vec![Some(Value::Int(0)), Some(Value::Int(0))])), Some(nonce(record))]);
        claim(record + 1);
        assert!(carried().is_empty() && me().loot.len() == 1, "someone else's nonce");
        invest::take_profile_dirty();
        assert_eq!(claim(record), ok);
        assert!(invest::take_profile_dirty());
        assert_eq!(carried().len(), 1);
        assert!(carried()[0].equipped, "a new character has nothing in that slot");
        assert_eq!(me().flags.get(&2503), Some(&2), "the primary slot is open");
        assert!(me().loot.is_empty());
        assert_eq!(claim(record), ok);
        assert_eq!((carried().len(), owe(offer)), (1, None), "once");
    }
}
