//! Import of an account from Bungie.net's Destiny 1 API (`d1-backend import-bungie <dir>`).
//!
//! `<dir>` is one membership's folder of responses as tools/archive saves them (the layout of
//! analysis/research/bungie-accounts): `summary.json` (Account/Summary) and, per character,
//! `character-<id>/inventory.json` (Inventory), `progression.json` (Progression) and
//! `activities.json` (Activities). What is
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
//! | activities marked isCompleted | the activity's completion flag (Bungie's manifest, by hash in the client's flag storage), true on the character |
//! | equipped items | the unlock flags their equipment slot's and their own requirements name (gear::equip_flags) |
//!
//! Derived, since Bungie.net does not give unlock flags: a character above level 1 has finished
//! the prologue (flag 2838 false; the account's 836 true and the flags of a character past the
//! opening story, invest::VETERAN_FLAGS). The account's client state starts with every one-time
//! screen seen (invest::seen_everything_state).
//!
//! Not in the public responses, so not imported: the backpack and the vault (signed-in calls
//! only), currencies (reported as 0 without sign-in). Not carried by the families yet: grimoire
//! cards (docs/backend-accounts.md).

use crate::account::{Account, Character, Item, Reported};
use crate::appearance::{creation_request, Look};
use crate::progression::Record;
use serde_json::Value as Json;
use std::path::Path;

/// The client's flag index of an activity's completion flag (Bungie's manifest,
/// analysis/bungie-manifest/activities.tsv `completion_flag`).
pub(crate) fn completion_flag(activity: u32) -> Option<i64> {
    static M: std::sync::OnceLock<std::collections::HashMap<u32, u32>> = std::sync::OnceLock::new();
    let m = M.get_or_init(|| {
        let text = include_str!("../../analysis/bungie-manifest/activities.tsv");
        let mut lines = text.lines().filter(|l| !l.starts_with('#'));
        let head: Vec<&str> = lines.next().unwrap_or_default().split('\t').collect();
        let (h, c) = (head.iter().position(|&x| x == "hash").unwrap(), head.iter().position(|&x| x == "completion_flag").unwrap());
        lines
            .filter_map(|l| {
                let f: Vec<&str> = l.split('\t').collect();
                Some((f.get(h)?.parse().ok()?, f.get(c)?.parse().ok().filter(|&x: &u32| x != 0)?))
            })
            .collect()
    });
    crate::invest::flag_by_hash(*m.get(&activity)?)
}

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
            equip_level: i32_of(&it["equipRequiredLevel"]),
            damage_type: i32_of(&it["damageType"]),
            talent_grid: u32_of(&it["talentGridHash"]),
            nodes: it["nodes"].as_array().map_or(vec![], |n| {
                n.iter().map(|n| (n["isActivated"].as_bool().unwrap_or(false), i32_of(&n["stepIndex"]), i32_of(&n["state"]))).collect()
            }),
            stats: it["stats"].as_array().map_or(vec![], |s| s.iter().map(|s| (u32_of(&s["statHash"]), i32_of(&s["value"]))).collect()),
            perks: it["perks"].as_array().map_or(vec![], |p| {
                p.iter().map(|p| (u32_of(&p["perkHash"]), p["isActive"].as_bool().unwrap_or(false))).collect()
            }),
            materials: vec![],
            rolls: None,
            slots: None,
            choice: None,
        }),
    })
}

/// (node index, [(material item hash, count)]) of the nodes an item page says still cost anything.
fn materials(nodes: &Json) -> Vec<(usize, Vec<(u32, i32)>)> {
    nodes.as_array().into_iter().flatten()
        .filter_map(|n| {
            let m: Vec<(u32, i32)> = n["materialsToUpgrade"].as_array()?.iter().map(|m| (u32_of(&m["itemHash"]), i32_of(&m["count"]))).collect();
            (!m.is_empty()).then(|| (n["nodeIndex"].as_u64().unwrap_or(0) as usize, m))
        })
        .collect()
}

/// Why an item's reported talent grid cannot be served, if it cannot: the client's definition
/// names another grid, or the node states do not fit the grid's nodes.
fn grid_problem(row: &crate::gear::Item, reported: Option<&Reported>) -> Option<String> {
    let rep = reported?;
    let grid = row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize));
    match grid {
        None => (rep.talent_grid != 0).then(|| format!("Bungie.net gives it talent grid {}, the client none", rep.talent_grid)),
        Some(g) if g.hash != rep.talent_grid => Some(format!("Bungie.net gives it talent grid {}, the client {}", rep.talent_grid, g.hash)),
        Some(g) => match crate::item_stats::solve(row, g, rep.item_level, rep.quality_level, &rep.nodes, &rep.stats) {
            Err(e) => Some(e),
            Ok((_, _, missed)) if !missed.is_empty() => Some(format!("no roll gives the reported value of stat rows {missed:?}")),
            Ok(_) => None,
        },
    }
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
            lost_items: vec![],
            loot: vec![],
            loot_received: vec![],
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
                let mut it = item(it, &index).map_err(|e| format!("character {id}: {e}"))?;
                // the item's own page, where the account has it: what its nodes still cost
                if let (Ok(page), Some(rep)) = (read(&folder.join("items").join(format!("{}.json", it.id))), it.reported.as_mut()) {
                    rep.materials = materials(&page["talentNodes"]);
                }
                match crate::gear::by_hash(it.hash) {
                    None => notes.push(format!("character {id}: item {} is not in the client's item table (kept, not served)", it.hash)),
                    // the node states must be those of the grid the client gives the item
                    Some(row) => {
                        if let Some(e) = grid_problem(row, it.reported.as_ref()) {
                            notes.push(format!("character {id}: item {}: {e} (served without its talent grid)", it.hash));
                        } else if let (Some(g), Some(rep)) = (row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize)), it.reported.as_ref()) {
                            if let Err(e) = crate::gear::material_choice(g, &rep.materials) {
                                notes.push(format!("character {id}: item {}: {e} (served without a material choice)", it.hash));
                            }
                        }
                    }
                }
                // Bungie.net has the item equipped, so its servers found the slot unlocked and the
                // item's requirements met: the flags those name are true. A flag is kept where the
                // client stores it (the account's or the character's list); one with no stored
                // slot is derived (the class, the weapon types) and not ours to keep.
                if let Some(row) = crate::gear::by_hash(it.hash).filter(|_| it.equipped) {
                    for f in crate::gear::equip_flags(row).0 {
                        match crate::invest::flag_slot(f as i64) {
                            Some(crate::invest::FlagSlot::Character(_)) => drop(ch.flags.insert(f, 2)),
                            Some(_) => drop(account.flags.insert(f, 2)),
                            None => {}
                        }
                    }
                }
                ch.items.push(it);
            }
        }
        // completed activities: the completion flag Bungie's manifest gives each activity, by its
        // hash in the client's flag storage (every one is a character flag)
        match read(&folder.join("activities.json")) {
            Err(e) => notes.push(format!("character {id}: no activity completions ({e})")),
            Ok(acts) => {
                for a in acts["available"].as_array().into_iter().flatten().filter(|a| a["isCompleted"].as_bool() == Some(true)) {
                    let hash = u32_of(&a["activityHash"]);
                    match completion_flag(hash) {
                        Some(f) => drop(ch.flags.insert(f as i32, 2)),
                        None => notes.push(format!("character {id}: activity {hash} has no completion flag the client stores")),
                    }
                }
            }
        }
        let level = crate::progression::character_level(defs, &ch.records);
        if level != i32_of(&c["characterLevel"]) {
            notes.push(format!("character {id}: level {level} from its record, Bungie.net says {}", c["characterLevel"]));
        }
        if level > 1 {
            crate::rewards::past_the_prologue(&mut account.flags, &mut ch);
        } else {
            ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 2);
        }
        account.characters.push(ch);
    }
    notes.push("not imported: backpack, vault and currencies (signed-in API calls only); grimoire cards (no known place in the families)".into());
    Ok((account, notes))
}

#[cfg(test)]
pub mod tests {
    use super::*;

    /// analysis/research/bungie-accounts/d1-Dattowatto.tar.xz, unpacked with the system's tar.
    pub fn dattowatto(test: &str) -> std::path::PathBuf {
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
        // what the equipped items prove: each character has the artifact slot (4998, kept with
        // the character) and the weapon slots; the account has the emblems' and emotes' unlocks
        // and a subclass's (2480). Flags the client keeps nowhere (2566, a class's) are not kept
        for c in &a.characters {
            for (f, v) in [(2502, 2), (2503, 2), (2504, 2), (2838, 1), (4998, 2)] {
                assert_eq!(c.flags.get(&f), Some(&v), "{f}");
            }
        }
        // and the completed activities their completion flags (Bungie's manifest by hash in the
        // client's flag storage): the Titan's 133 completed activities set 89 flags (tiers of one
        // activity share one), among them The Dark Within's (134), Cult of the Worm's (2981) and
        // Skolas's Revenge's (2983); the Warlock has not finished the Dreadnaught patrol (3374),
        // and nobody the Iron Temple (5752)
        let done = |c: &Character| c.flags.iter().filter(|(&f, &v)| v == 2 && ![2502, 2503, 2504, 4998].contains(&f)).count();
        assert_eq!(a.characters.iter().map(done).collect::<Vec<_>>(), [89, 68, 71]);
        assert!([134, 2981, 2983].iter().all(|f| a.characters[0].flags.get(f) == Some(&2)));
        assert_eq!(a.characters.iter().map(|c| c.flags.get(&3374) == Some(&2)).collect::<Vec<_>>(), [true, false, true]);
        assert!(a.characters.iter().all(|c| c.flags.get(&5752).is_none()));
        for f in [2120, 2480, 3263, 3265] {
            assert_eq!(a.flags.get(&f), Some(&2), "{f}");
        }
        assert!(!a.flags.contains_key(&5000) && !a.flags.contains_key(&2513));
        // the veteran flags no record sets (98, 3916); 2539, 2549 and 2566 the client derives from
        // the imported progression records, so the backend leaves them alone
        assert!([98, 3916].iter().all(|f| a.flags.get(f) == Some(&2)));
        assert!([2539, 2549].iter().all(|f| !a.flags.contains_key(f)));
        // the Titan's primary: Light 400, with its own progression and its grid as reported
        let primary = a.characters[0].items.iter().find(|i| i.hash == 3490124916).expect("primary");
        assert_eq!((primary.id, primary.primary), (6917529109527221583, Some(400)));
        assert_eq!(primary.record.map(|r| r.total), Some(55403));
        let rep = primary.reported.as_ref().unwrap();
        assert_eq!((rep.item_level, rep.talent_grid, rep.nodes.len(), rep.nodes[2]), (60, 3526033362, 13, (true, 0, 10)));
        use crate::invest::Value;
        // every item's talent grid is the one the client's definition names, and its node states
        // fit that grid (no note); the Titan's primary: 13 nodes, 8 activated, no rolls
        let grid = crate::gear::grids()[crate::gear::by_hash(primary.hash).unwrap().talent_grid.unwrap() as usize].clone();
        assert_eq!((grid.hash, grid.nodes.len()), (3526033362, 13));
        let (nodes, rolls) = crate::gear::instance_bytes(&grid, &rep.nodes).unwrap();
        assert_eq!((&nodes[..13], nodes[13..].iter().all(|&b| b == 0), rolls), (&[0u8, 0, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0][..], true, [0u8; 8]));
        // an item with rolled nodes: each roll byte gives every node that reads it its variant
        let mut rolled = 0;
        for it in a.characters.iter().flat_map(|c| &c.items) {
            let (row, rep) = (crate::gear::by_hash(it.hash).unwrap(), it.reported.as_ref().unwrap());
            let Some(g) = row.talent_grid else { continue };
            let grid = &crate::gear::grids()[g as usize];
            let (nodes, rolls) = crate::gear::instance_bytes(grid, &rep.nodes).unwrap();
            for ((def, &(activated, step, _)), &byte) in grid.nodes.iter().zip(&rep.nodes).zip(&nodes) {
                match (def.steps, def.roll) {
                    (1, Some(r)) if def.variants[0] > 1 => {
                        assert_eq!((rolls[r as usize] as i64 % def.variants[0], byte), (step as i64, activated as u8));
                        rolled += 1;
                    }
                    (1, _) => assert_eq!(byte, activated as u8),
                    _ => assert_eq!(byte, step as u8 + 1),
                }
            }
        }
        assert!(rolled > 100, "{rolled}");
        // the item object: level 60 (attack 400 on the stat's curve), required level 40, quality 0,
        // and the instance data with the record, the grid and the bytes
        let (_, Value::Struct(item)) = crate::gear::item_values(1, std::slice::from_ref(primary)).remove(0) else { panic!() };
        assert_eq!(item[2], Some(Value::Struct(vec![Some(Value::Int(60)), Some(Value::Int(40)), Some(Value::Int(0))])));
        let Some(Value::Struct(data)) = &item[5] else { panic!() };
        // (nothing left to pay for: the material choice cannot be seen and is served as 0)
        assert!(data[0].is_some() && data[1].is_none() && data[5] == Some(Value::Int(0)));
        assert_eq!(data[2], Some(Value::Int(1249)));
        assert_eq!(data[3], Some(Value::Array(nodes.iter().map(|&b| Some(Value::Int(b as i64))).collect())));
        assert_eq!(data[4], Some(Value::Array(vec![Some(Value::Int(0)); 8])));
        // the material choice: of the items whose pages list outstanding materials, the two
        // ghost shells (grid 1342, four choices) want Relic Iron, choice 1 (requirement set 642:
        // Glimmer 400 and Relic Iron 5); the ornaments' steps have one set, so any choice fits
        let paying: Vec<_> = a.characters.iter().flat_map(|c| &c.items).filter(|i| !i.reported.as_ref().unwrap().materials.is_empty()).collect();
        assert_eq!(paying.len(), 7);
        let choice = |i: &crate::account::Item| {
            let (_, Value::Struct(m)) = crate::gear::item_values(1, std::slice::from_ref(i)).remove(0) else { panic!() };
            let Some(Value::Struct(data)) = &m[5] else { panic!() };
            (crate::gear::by_hash(i.hash).unwrap().talent_grid, data[5].clone())
        };
        let mut choices: Vec<_> = paying.iter().map(|i| choice(i)).collect();
        choices.sort_by_key(|c| c.0);
        let int = |v| Some(Value::Int(v));
        assert_eq!(choices.iter().filter(|c| c == &&(Some(1342), int(1))).count(), 2, "{choices:?}");
        assert!(choices.iter().filter(|c| c.0 != Some(1342)).all(|c| c.1 == int(0)), "{choices:?}");
        // of each exclusive set at most one node is active (00284ca0 takes the first)
        let sets_ok = a.characters.iter().flat_map(|c| &c.items).all(|i| {
            let row = crate::gear::by_hash(i.hash).unwrap();
            let Some(grid) = row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize)) else { return true };
            let nodes = &i.reported.as_ref().unwrap().nodes;
            grid.nodes.iter().filter_map(|n| n.set).all(|set| {
                grid.nodes.iter().zip(nodes).filter(|(d, s)| d.set == Some(set) && s.0).count() <= 1
            })
        });
        assert!(sets_ok);
        // the subclasses: five ability slots filled, each naming an entry with an id (what the
        // character build reads: 00288500)
        let mut abilities = vec![];
        for i in a.characters.iter().flat_map(|c| &c.items) {
            let row = crate::gear::by_hash(i.hash).unwrap();
            let Some(g) = row.talent_grid.filter(|g| crate::gear::grids()[*g as usize].nodes.iter().any(|n| !n.slots.is_empty())) else { continue };
            let grid = &crate::gear::grids()[g as usize];
            let (nodes, rolls) = crate::gear::instance_of(row, grid, i.reported.as_ref().unwrap()).unwrap();
            let slots = crate::gear::ability_slots(grid, &nodes, &rolls, None).unwrap();
            abilities.push((i.equipped, g, crate::grid_slots::ids(grid, &rolls, &slots)));
            let (_, Value::Struct(m)) = crate::gear::item_values(1, std::slice::from_ref(i)).remove(0) else { panic!() };
            let Some(Value::Struct(data)) = &m[5] else { panic!() };
            assert!(matches!(&data[1], Some(Value::Array(l)) if l.len() == 5));
        }
        assert_eq!(abilities, vec![(true, 133, [28, 15, 7, 9, 13]), (true, 135, [22, 10, 16, 6, 13]), (true, 888, [37, 2, 8, 3, 13])]);
        // the same abilities go into each character's loadout, and the subclass's upgrades with them
        for (c, want) in a.characters.iter().zip([[28, 15, 7, 9, 13], [22, 10, 16, 6, 13], [37, 2, 8, 3, 13]]) {
            let (each, _) = crate::gear::abilities(&c.items);
            assert_eq!(each.each_ref().map(|e| e.0), want);
            assert!(each.iter().filter(|e| !e.1.is_empty()).count() >= 3, "{each:?}");
        }
        // the loadout's perk lists: the active perks the game simulates, by perk table row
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
