//! Import of an account from Bungie.net's Destiny 1 API (`d1-backend import-bungie <dir>`).
//!
//! `<dir>` is one membership's folder of responses as tools/archive saves them (the layout of
//! analysis/research/bungie-accounts): `summary.json` (Account/Summary) and, per character,
//! `character-<id>/inventory.json` (Inventory) and `progression.json` (Progression). What is
//! taken, and where it goes (account.rs):
//!
//! | Bungie.net | stored as |
//! |---|---|
//! | characterBase race, gender, class hash and customization | the character's creation request (appearance.rs) |
//! | characterId, itemInstanceId | the character's and the items' ids, unchanged |
//! | progressions (hash, currentProgress, dailyProgress, weeklyProgress) | records, by the hash's row in the client's progression table: scope 1 on the character, scope 0 on the account |
//! | inventory items (itemHash, stackSize, isEquipped, primaryStat, progression) | the character's item instances; the rest of the instance data as `reported` |
//! | characterBase.stats | the character's stats (Light, ...) as Bungie.net computed them |
//! | grimoireScore | the account's grimoire score |
//!
//! Derived, since Bungie.net does not give unlock flags: a character above level 1 has finished
//! the prologue (flag 2838 false; the account's 836 true and the flags of a character past the
//! opening story, invest::VETERAN_FLAGS). The account's client state starts with every one-time
//! screen seen (invest::seen_everything_state).
//!
//! Not in the public responses, so not imported: the backpack and the vault (signed-in calls
//! only), currencies (reported as 0 without sign-in). Not carried by the families yet: grimoire
//! cards, activity completions and the items' talent grids (docs/backend-accounts.md).

use crate::account::{Account, Character, Item, Reported};
use crate::appearance::{creation_request, Look};
use crate::progression::Record;
use serde_json::Value as Json;
use std::path::Path;

fn read(path: &Path) -> Result<Json, String> {
    let bytes = std::fs::read(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let v: Json = serde_json::from_slice(&bytes).map_err(|e| format!("{}: {e}", path.display()))?;
    match v.pointer("/Response/data") {
        Some(d) => Ok(d.clone()),
        None => Err(format!("{}: no Response.data ({})", path.display(), v["ErrorStatus"].as_str().unwrap_or("?"))),
    }
}

fn u32_of(v: &Json) -> u32 {
    v.as_u64().unwrap_or(0) as u32
}
fn i32_of(v: &Json) -> i32 {
    v.as_i64().unwrap_or(0) as i32
}
/// Ids come as decimal strings.
fn id_of(v: &Json, what: &str) -> Result<i64, String> {
    v.as_str().and_then(|s| s.parse().ok()).ok_or(format!("{what}: not an id: {v}"))
}

fn look(c: &Json) -> Look {
    Look {
        personality: u32_of(&c["personality"]),
        face: u32_of(&c["face"]),
        skin_colour: u32_of(&c["skinColor"]),
        lip_colour: u32_of(&c["lipColor"]),
        eye_colour: u32_of(&c["eyeColor"]),
        hair_colour: u32_of(&c["hairColor"]),
        feature_colour: u32_of(&c["featureColor"]),
        decal_colour: u32_of(&c["decalColor"]),
        hair_index: c["hairIndex"].as_i64().unwrap_or(0),
        feature_index: c["featureIndex"].as_i64().unwrap_or(0),
        decal_index: c["decalIndex"].as_i64().unwrap_or(0),
    }
}

/// A progression as a record of the client's table; None when the client has no such progression.
fn record(p: &Json, index: &std::collections::HashMap<u32, usize>) -> Option<Record> {
    let i = *index.get(&u32_of(&p["progressionHash"]))?;
    Some(Record {
        total: i32_of(&p["currentProgress"]),
        // the two capped accumulators (progression policies' cap_a / cap_b). Inferred from the
        // API's names and its definitions' daily and weekly limits; the order is not traced.
        accumulator_a: i32_of(&p["dailyProgress"]),
        accumulator_b: i32_of(&p["weeklyProgress"]),
        progression: i as i16,
    })
}

fn item(it: &Json, index: &std::collections::HashMap<u32, usize>) -> Result<Item, String> {
    Ok(Item {
        id: id_of(&it["itemInstanceId"], "itemInstanceId")?,
        hash: u32_of(&it["itemHash"]),
        quantity: i32_of(&it["stackSize"]).max(1),
        equipped: it["isEquipped"].as_bool().unwrap_or(false),
        primary: it.get("primaryStat").map(|s| i32_of(&s["value"])),
        record: it.get("progression").and_then(|p| record(p, index)),
        reported: Some(Reported {
            item_level: i32_of(&it["itemLevel"]),
            quality_level: i32_of(&it["qualityLevel"]),
            damage_type: i32_of(&it["damageType"]),
            talent_grid: u32_of(&it["talentGridHash"]),
            nodes: it["nodes"].as_array().map_or(vec![], |n| {
                n.iter().map(|n| (n["isActivated"].as_bool().unwrap_or(false), i32_of(&n["stepIndex"]), i32_of(&n["state"]))).collect()
            }),
            stats: it["stats"].as_array().map_or(vec![], |s| s.iter().map(|s| (u32_of(&s["statHash"]), i32_of(&s["value"]))).collect()),
            perks: it["perks"].as_array().map_or(vec![], |p| {
                p.iter().map(|p| (u32_of(&p["perkHash"]), p["isActive"].as_bool().unwrap_or(false))).collect()
            }),
        }),
    })
}

/// The account in `dir` and notes on what was left out.
pub fn import(dir: &Path) -> Result<(Account, Vec<String>), String> {
    let defs = crate::progression::definitions();
    let index = crate::progression::index_by_hash(defs);
    let summary = read(&dir.join("summary.json"))?;
    let mut notes = Vec::new();
    let mut account = Account { grimoire: i32_of(&summary["grimoireScore"]), client_state: Some(crate::invest::seen_everything_state()), ..Default::default() };
    for c in summary["characters"].as_array().ok_or("summary.json: no characters")? {
        let base = &c["characterBase"];
        let id = id_of(&base["characterId"], "characterId")?;
        let request = creation_request(u32_of(&base["raceHash"]), u32_of(&base["genderHash"]), u32_of(&base["classHash"]), &look(&base["customization"]))
            .map_err(|e| format!("character {id}: {e}"))?;
        let mut w = crate::invest::BitWriter::default();
        crate::invest::encode(&mut w, crate::invest::TYPE_CREATE_REQUEST, &request);
        let mut ch = Character {
            id,
            creation: w.finish().iter().map(|x| format!("{x:02x}")).collect(),
            client_state: None,
            items: vec![],
            records: vec![],
            flags: Default::default(),
            stats: base["stats"].as_object().map_or(vec![], |m| m.values().map(|s| (u32_of(&s["statHash"]), i32_of(&s["value"]))).collect()),
        };
        let folder = dir.join(format!("character-{id}"));
        for p in read(&folder.join("progression.json"))?["progressions"].as_array().ok_or("progression.json: no progressions")? {
            let Some(r) = record(p, &index) else {
                notes.push(format!("character {id}: progression {} is not in the client's table", p["progressionHash"]));
                continue;
            };
            match defs.progressions[r.progression as usize].scope {
                1 => ch.records.push(r),
                // account records come with every character; they are the same in each
                0 => {
                    if !account.records.iter().any(|a| a.progression == r.progression) {
                        account.records.push(r);
                    }
                }
                s => notes.push(format!("character {id}: progression {} has scope {s}, which is neither the account's nor a character's", p["progressionHash"])),
            }
        }
        let inventory = read(&folder.join("inventory.json"))?;
        for group in inventory["buckets"].as_object().ok_or("inventory.json: no buckets")?.values() {
            for it in group.as_array().into_iter().flatten().flat_map(|b| b["items"].as_array().into_iter().flatten()) {
                let it = item(it, &index).map_err(|e| format!("character {id}: {e}"))?;
                if crate::gear::by_hash(it.hash).is_none() {
                    notes.push(format!("character {id}: item {} is not in the client's item table (kept, not served)", it.hash));
                }
                ch.items.push(it);
            }
        }
        let level = crate::progression::character_level(defs, &ch.records);
        if level != i32_of(&c["characterLevel"]) {
            notes.push(format!("character {id}: level {level} from its record, Bungie.net says {}", c["characterLevel"]));
        }
        if level > 1 {
            ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 1);
            account.flags.insert(crate::invest::PROLOGUE_DONE_FLAG, 2);
            for &f in crate::invest::VETERAN_FLAGS {
                account.flags.insert(f as i32, 2);
            }
        } else {
            ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 2);
        }
        account.characters.push(ch);
    }
    notes.push("not imported: backpack, vault and currencies (signed-in API calls only); grimoire cards and activity completions (no known place in the families)".into());
    Ok((account, notes))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// analysis/research/bungie-accounts/d1-Dattowatto.tar.xz, unpacked with the system's tar.
    fn dattowatto(test: &str) -> std::path::PathBuf {
        let out = std::env::temp_dir().join(format!("d1-backend-dattowatto-{}-{test}", std::process::id()));
        let _ = std::fs::remove_dir_all(&out);
        std::fs::create_dir_all(&out).unwrap();
        let archive = concat!(env!("CARGO_MANIFEST_DIR"), "/../analysis/research/bungie-accounts/d1-Dattowatto.tar.xz");
        let ok = std::process::Command::new("tar").arg("-xJf").arg(archive).arg("-C").arg(&out).status().expect("tar").success();
        assert!(ok, "tar could not unpack {archive}");
        out.join("Dattowatto/2-4611686018428389623")
    }

    #[test]
    fn dattowatto_account() {
        let dir = dattowatto("account");
        let (a, notes) = import(&dir).expect("import");
        std::fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
        assert_eq!((a.characters.len(), a.grimoire), (3, 5450));
        // an Exo male Titan, an Awoken female Warlock and a Human female Hunter (as the character screen
        // names them; Bungie.net classType 0, 2, 1)
        let heads: Vec<(i64, String)> = a.characters.iter().map(|c| (c.id, c.creation[..8].to_string())).collect();
        let rgc = |c: &Character| {
            let b: Vec<u8> = (0..4).map(|i| u8::from_str_radix(&c.creation[2 * i..2 * i + 2], 16).unwrap()).collect();
            let bits = u32::from_be_bytes([b[0], b[1], b[2], b[3]]);
            // three members of {present bit, 8 bits biased by 128}
            [(bits >> 23 & 0xFF) as i32 - 128, (bits >> 14 & 0xFF) as i32 - 128, (bits >> 5 & 0xFF) as i32 - 128]
        };
        assert_eq!(a.characters.iter().map(rgc).collect::<Vec<_>>(), vec![[2, 0, 0], [1, 1, 2], [0, 1, 1]], "{heads:?}");
        assert_eq!(a.characters[0].id, 2305843009215854418);
        let defs = crate::progression::definitions();
        for c in &a.characters {
            // level 40 from the level record walked through the client's steps
            assert_eq!(crate::progression::character_level(defs, &c.records), 40);
            // the 17 equipped items, all known to the client's item table, one per equipment slot
            assert_eq!(c.items.len(), 17);
            assert!(c.items.iter().all(|i| i.equipped && crate::gear::by_hash(i.hash).is_some()));
            assert_eq!(c.flags.get(&2838), Some(&1));
            assert_eq!(c.records.len(), 34);
        }
        // the account's four record books, once
        assert_eq!(a.records.len(), 4);
        assert!(a.records.iter().all(|r| (0..127).contains(&defs.progressions[r.progression as usize].account_slot)));
        assert_eq!(a.flags.get(&836), Some(&2));
        // the Titan's primary: Light 400, with its own progression and its grid as reported
        let primary = a.characters[0].items.iter().find(|i| i.hash == 3490124916).expect("primary");
        assert_eq!((primary.id, primary.primary), (6917529109527221583, Some(400)));
        assert_eq!(primary.record.map(|r| r.total), Some(55403));
        let rep = primary.reported.as_ref().unwrap();
        assert_eq!((rep.item_level, rep.talent_grid, rep.nodes.len(), rep.nodes[2]), (60, 3526033362, 13, (true, 0, 10)));
        // the loadout's perk lists: the active perks the game simulates, by perk table row
        use crate::invest::Value;
        let Value::Struct(m) = crate::gear::loadout_value(&a.characters[0].items, 40, &[]) else { panic!() };
        let rows = |i: usize| match &m[i] {
            Some(Value::Array(l)) => l.iter().map(|v| if let Some(Value::Int(i)) = v { *i } else { panic!() }).collect::<Vec<_>>(),
            _ => panic!(),
        };
        let used = |i: usize| rows(i).into_iter().filter(|&r| r != -1).collect::<Vec<_>>();
        assert_eq!((rows(8).len(), rows(9).len(), rows(10).len(), rows(11).len()), (32, 16, 16, 16));
        assert_eq!((used(9), used(10)), (vec![397], vec![615, 1029]));
        assert_eq!(used(11), vec![929, 930, 935]);
        assert_eq!(used(8), vec![722, 1005, 687, 460, 66, 795, 1003, 717, 796, 1004, 719, 810]);
        // nothing but the standing note: every progression and item is one the client has
        assert_eq!(notes.len(), 1, "{notes:?}");
        // Light 400 among the 13 stats Bungie.net computed
        assert_eq!(a.characters[0].stats.len(), 13);
        assert!(a.characters.iter().all(|c| c.stats.contains(&(crate::gear::LIGHT_STAT, 400))));
    }

    /// Every rank Bungie.net reports is the rank the client's own step walk gives the same total.
    #[test]
    fn dattowatto_ranks_match_the_step_walk() {
        let dir = dattowatto("ranks");
        let defs = crate::progression::definitions();
        let index = crate::progression::index_by_hash(defs);
        let mut checked = 0;
        for entry in std::fs::read_dir(&dir).unwrap().flatten().filter(|e| e.file_name().to_string_lossy().starts_with("character-")) {
            let data = read(&entry.path().join("progression.json")).unwrap();
            for p in data["progressions"].as_array().unwrap() {
                let r = record(p, &index).expect("known progression");
                let rank = crate::progression::walk_steps(defs.progression(r.progression), r.total).0;
                // Bungie.net reports -1 for a progression that has no steps
                if defs.progressions[r.progression as usize].steps.is_empty() {
                    continue;
                }
                assert_eq!(rank, i32_of(&p["level"]), "progression {} total {}", p["progressionHash"], r.total);
                checked += 1;
            }
        }
        std::fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
        assert!(checked > 100, "{checked}");
    }
}
