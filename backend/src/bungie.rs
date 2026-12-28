//! Import of an account from Bungie.net's Destiny 1 API (`d1-backend import-bungie <dir>`).
//!
//! `<dir>` is one membership's folder of responses as tools/archive saves them (the layout of
//! analysis/research/bungie-accounts): `summary.json` (Account/Summary) and, per character,
//! `character-<id>/inventory.json` (Inventory) and `progression.json` (Progression). Refuse an
//! empty roster, a character with no level record or equipment, or ambiguous ids before replacing
//! an account. Activities and individual item pages are optional. What is taken (account.rs):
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
//! Only given to the account that signs in, and imported where `vault.json` is there: the vault, the
//! backpack with Lost Items, quests and bounties and how far their goals are, and the currencies
//! (reported as 0 without sign-in). Not carried by the families yet: grimoire cards
//! (docs/backend-accounts.md).

use crate::account::{Account, Character, Item, Reported};
use crate::appearance::{creation_request, Look};
use crate::progression::Record;
use serde_json::Value as Json;
use std::collections::{HashMap, HashSet};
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
    let mut v: Json = serde_json::from_slice(&bytes).map_err(|e| format!("{}: {e}", path.display()))?;
    if v.get("ErrorCode").is_some_and(|code| code != 1) || v.get("ErrorStatus").is_some_and(|s| s != "Success") {
        return Err(format!("{}: ErrorCode {} ({})", path.display(), v["ErrorCode"], v["ErrorStatus"]));
    }
    v.pointer_mut("/Response/data").filter(|d| d.is_object()).map(Json::take).ok_or_else(|| format!("{}: no Response.data", path.display()))
}

/// A missing or oversized number must not silently turn into zero or wrap into a different hash.
fn field<'a, T: serde::Deserialize<'a>>(object: &'a Json, name: &str) -> Result<T, String> {
    T::deserialize(&object[name]).map_err(|e| format!("{name}: {e}"))
}

/// Supplementary fields may be absent. When present they still need to fit.
fn optional<'a, T: serde::Deserialize<'a> + Default>(object: &'a Json, name: &str) -> Result<T, String> {
    Ok(field::<Option<T>>(object, name)?.unwrap_or_default())
}

fn list<T>(object: &Json, name: &str, parse: impl Fn(&Json) -> Result<T, String>) -> Result<Vec<T>, String> {
    match &object[name] {
        Json::Null => Ok(Vec::new()),
        Json::Array(entries) => entries.iter().map(parse).collect(),
        _ => Err(format!("{name}: expected an array")),
    }
}

/// Ids come as decimal strings.
fn id_of(v: &Json, what: &str) -> Result<i64, String> {
    v.as_str().and_then(|s| s.parse().ok()).filter(|&id| id >= 0).ok_or_else(|| format!("{what}: not an id: {v}"))
}

fn creation(base: &Json) -> Result<crate::invest::Value, String> {
    let c = &base["customization"];
    let look = Look {
        personality: optional(c, "personality")?,
        face: field(c, "face")?,
        skin_colour: field(c, "skinColor")?,
        lip_colour: field(c, "lipColor")?,
        eye_colour: field(c, "eyeColor")?,
        hair_colour: field(c, "hairColor")?,
        feature_colour: field(c, "featureColor")?,
        decal_colour: field(c, "decalColor")?,
        hair_index: optional::<i8>(c, "hairIndex")?.into(),
        feature_index: optional::<i8>(c, "featureIndex")?.into(),
        decal_index: optional::<i8>(c, "decalIndex")?.into(),
    };
    creation_request(field(base, "raceHash")?, field(base, "genderHash")?, field(base, "classHash")?, &look)
}

fn stat(s: &Json) -> Result<(u32, i32), String> {
    Ok((field(s, "statHash")?, field(s, "value")?))
}

/// A progression as a record of the client's table; None when the client has no such progression.
fn record(p: &Json, index: &HashMap<u32, usize>) -> Result<Option<Record>, String> {
    let hash: u32 = field(p, "progressionHash")?;
    let Some(&i) = index.get(&hash) else { return Ok(None) };
    Ok(Some(Record {
        total: field(p, "currentProgress")?,
        // the two capped accumulators (progression policies' cap_a / cap_b). Inferred from the
        // API's names and its definitions' daily and weekly limits; the order is not traced.
        accumulator_a: optional(p, "dailyProgress")?,
        accumulator_b: optional(p, "weeklyProgress")?,
        progression: i as i16,
    }))
}

fn item(it: &Json, index: &HashMap<u32, usize>) -> Result<Item, String> {
    let id = id_of(&it["itemInstanceId"], "itemInstanceId")?;
    let hash = field(it, "itemHash")?;
    let equipped = field(it, "isEquipped")?;
    // Zero is the absence of an instance id on a stack, never the id of a piece of equipment.
    if id == 0 && (equipped || crate::gear::by_hash(hash).is_some_and(|row| row.unique)) {
        return Err(format!("item {hash}: missing itemInstanceId"));
    }
    let quantity = field::<i32>(it, "stackSize")?;
    if quantity <= 0 {
        return Err(format!("item {hash}: invalid stackSize {quantity}"));
    }
    Ok(Item {
        progress: list(it, "objectives", |o| optional(o, "progress"))?,
        marks: optional::<bool>(it, "locked")? as u8,
        id,
        hash,
        quantity,
        equipped,
        primary: it.get("primaryStat").filter(|s| !s.is_null()).map(|s| field(s, "value")).transpose()?,
        record: it.get("progression").filter(|p| !p.is_null()).map(|p| record(p, index)).transpose()?.flatten(),
        reported: Some(Reported {
            item_level: optional(it, "itemLevel")?,
            quality_level: optional::<i16>(it, "qualityLevel")?.into(), // item member 2 in gear::owned_item_values
            equip_level: optional(it, "equipRequiredLevel")?,
            damage_type: optional(it, "damageType")?,
            talent_grid: optional(it, "talentGridHash")?,
            nodes: list(it, "nodes", |n| Ok((field(n, "isActivated")?, field::<u8>(n, "stepIndex")?.into(), field(n, "state")?)))?,
            stats: list(it, "stats", stat)?,
            perks: list(it, "perks", |p| Ok((field(p, "perkHash")?, field(p, "isActive")?)))?,
            materials: vec![],
            rolls: None,
            slots: None,
            choice: None,
        }),
    })
}

/// Every bucket must be readable, including those with no items. Silently skipping a malformed
/// group can drop a whole character's equipment from a seemingly successful import.
/// Each comes with the hash of the bucket it is in. (The vault's buckets are not in groups.)
fn inventory_items(inventory: &Json) -> Result<Vec<(u64, &Json)>, String> {
    let groups: Vec<(&str, &Json)> = match &inventory["buckets"] {
        Json::Object(m) => m.iter().map(|(name, group)| (name.as_str(), group)).collect(),
        list @ Json::Array(_) => vec![("vault", list)],
        _ => return Err("no buckets".into()),
    };
    let mut items = Vec::new();
    for (name, group) in groups {
        for bucket in group.as_array().ok_or_else(|| format!("invalid bucket group {name}"))? {
            let hash = bucket["bucketHash"].as_u64().unwrap_or(0);
            items.extend(bucket["items"].as_array().ok_or_else(|| format!("{name}: no items array"))?.iter().map(|it| (hash, it)));
        }
    }
    Ok(items)
}

/// The postmaster's Lost Items (BUCKET_RECOVERY in Bungie's manifest).
const LOST_ITEMS: u64 = 215593132;

/// An item of the account, made to show the numbers Bungie.net gives; what could not be kept is noted for `who`.
fn owned(it: &Json, index: &HashMap<u32, usize>, instances: &mut HashSet<i64>, pages: &Path, who: &str, notes: &mut Vec<String>) -> Result<Item, String> {
    let mut it = item(it, index)?;
    if it.id != 0 && !instances.insert(it.id) {
        return Err(format!("duplicate itemInstanceId {}", it.id));
    }
    // the item's own page, where the account has it: what its nodes still cost
    if let (Ok(page), Some(rep)) = (read(&pages.join(format!("{}.json", it.id))), it.reported.as_mut()) {
        rep.materials = materials(&page["talentNodes"]);
    }
    let Some(row) = crate::gear::by_hash(it.hash) else {
        notes.push(format!("{who}: item {} is not in the client's item table (kept, not served)", it.hash));
        return Ok(it);
    };
    if let Some(e) = settle_quality(row, &mut it) {
        notes.push(format!("{who}: item {}: {e}", it.hash));
    }
    // the node states must be those of the grid the client gives the item
    if let Some(e) = grid_problem(row, it.reported.as_ref()) {
        notes.push(format!("{who}: item {}: {e}", it.hash));
    } else if let (Some(g), Some(rep)) = (row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize)), it.reported.as_ref()) {
        if let Err(e) = crate::gear::material_choice(g, &rep.materials) {
            notes.push(format!("{who}: item {}: {e} (served without a material choice)", it.hash));
        }
    }
    Ok(it)
}

/// Units that stack are kept as one item whatever entries Bungie.net shows them in: the lists are filled by the
/// client's own stack sizes (inventory::entries).
fn put(items: &mut Vec<Item>, it: Item) {
    match items.iter_mut().find(|other| it.id == 0 && other.id == 0 && other.hash == it.hash) {
        Some(other) => other.quantity += it.quantity,
        None => items.push(it),
    }
}

/// (node index, [(material item hash, count)]) of the nodes an item page says still cost anything.
fn materials(nodes: &Json) -> Vec<(usize, Vec<(u32, i32)>)> {
    nodes.as_array().into_iter().flatten()
        .filter_map(|n| {
            let m = list(n, "materialsToUpgrade", |m| Ok((field(m, "itemHash")?, field(m, "count")?))).ok()?;
            (!m.is_empty()).then_some((field(n, "nodeIndex").ok()?, m))
        })
        .collect()
}

/// Makes the client show the attack or defense Bungie.net reports (`primaryStat`), by the quality level.
///
/// An item upgraded before The Taken King is reported with the quality it dropped with, but with the primary and
/// the Intellect, Discipline and Strength of its upgrades: their level bonus was in nodes the grids of 01.33 no
/// longer have. The client works all of these out from level + (quality + the grid's bonus) / 10
/// (`item_stats`), so the missing bonus goes to the quality. Of the qualities that give the primary, the lowest
/// that also gives the other stats is taken. Returns why it could not, if it could not.
fn settle_quality(row: &crate::gear::Item, it: &mut Item) -> Option<String> {
    use crate::item_stats::{solve, stat, Instance};
    // (equipment slot row 10 is the vehicle, whose primary is its speed)
    let primary = it.primary.filter(|_| row.equipment_row.is_some_and(|r| r != 10))?;
    let rep = it.reported.as_mut()?;
    let grid = row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize));
    // the client's primary at a quality, and how many of the other stats no roll gives there
    let at = |quality: i32| {
        let solved = grid.and_then(|g| solve(row, g, rep.item_level, quality, &rep.nodes, &rep.stats).ok());
        let (grid, (nodes, rolls, missed)) = match solved {
            Some(s) => (grid, s),
            None => (None, ([0; 36], [0; 8], vec![])),
        };
        (stat(&Instance { item: row, grid, level: rep.item_level, quality, nodes, rolls }, 0), missed.len())
    };
    let now = at(rep.quality_level).0;
    if now == primary {
        return None;
    }
    // the quality curve ends at 100: ten levels
    let fit = (rep.quality_level + 1..=100).filter_map(|q| Some(at(q)).filter(|a| a.0 == primary).map(|a| (a.1, q))).min();
    match fit {
        Some((_, quality)) => {
            rep.quality_level = quality;
            None
        }
        None => Some(format!("Bungie.net reports attack or defense {primary}, the client will show {now}")),
    }
}

/// What is wrong with an item's reported talent grid, if anything: the client's definition names
/// another grid, the node states do not fit the grid's nodes (it is then served without one), or no
/// roll gives a reported stat (it is then served with the closest).
fn grid_problem(row: &crate::gear::Item, reported: Option<&Reported>) -> Option<String> {
    let rep = reported?;
    let grid = row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize));
    match grid {
        None => (rep.talent_grid != 0).then(|| format!("Bungie.net gives it talent grid {}, the client none", rep.talent_grid)),
        Some(g) if g.hash != rep.talent_grid => Some(format!("Bungie.net gives it talent grid {}, the client {}", rep.talent_grid, g.hash)),
        Some(g) => match crate::item_stats::solve(row, g, rep.item_level, rep.quality_level, &rep.nodes, &rep.stats) {
            Err(e) => Some(format!("{e} (served without its talent grid)")),
            Ok((_, _, missed)) if !missed.is_empty() => Some(format!("no roll gives the reported value of stat rows {missed:?} (served with the closest)")),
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
    let mut account = Account { grimoire: optional(&summary, "grimoireScore")?, client_state: Some(crate::invest::seen_everything_state()), ..Default::default() };
    let characters = summary["characters"].as_array().filter(|c| !c.is_empty()).ok_or("summary.json: no characters")?;
    // The account and profile each have ten id slots (invest::character_list).
    if characters.len() > 10 {
        return Err("summary.json: too many characters".into());
    }
    let mut instances = HashSet::new();
    let mut currencies: Option<Vec<(u32, i32)>> = None;
    for c in characters {
        let base = &c["characterBase"];
        let id = id_of(&base["characterId"], "characterId")?;
        if id == 0 {
            return Err("summary.json: zero characterId".into());
        }
        if account.characters.iter().any(|ch| ch.id == id) {
            return Err(format!("summary.json: duplicate characterId {id}"));
        }
        for key in ["membershipId", "membershipType"] {
            if let (Some(expected), Some(actual)) = (summary.get(key), base.get(key)) {
                if actual != expected {
                    return Err(format!("summary.json: character {id} has a different {key}"));
                }
            }
        }
        let request = creation(base).map_err(|e| format!("character {id}: {e}"))?;
        let mut w = crate::invest::BitWriter::default();
        crate::invest::encode(&mut w, crate::invest::TYPE_CREATE_REQUEST, &request);
        let mut ch = Character {
            id,
            creation: w.finish().iter().map(|x| format!("{x:02x}")).collect(),
            client_state: None,
            items: vec![],
            records: vec![],
            flags: Default::default(),
            stats: match &base["stats"] {
                Json::Null => Vec::new(),
                Json::Object(m) => m.values().map(stat).collect::<Result<_, _>>()?,
                _ => return Err(format!("character {id}: invalid stats")),
            },
            lost_items: vec![],
            loot: vec![],
            loot_received: vec![],
            timers: Default::default(),
            counters: Default::default(),
        };
        let folder = dir.join(format!("character-{id}"));
        let progression = read(&folder.join("progression.json"))?;
        let mut seen = HashSet::new();
        for p in progression["progressions"].as_array().ok_or_else(|| format!("character {id}: progression.json: no progressions"))? {
            let Some(r) = record(p, &index).map_err(|e| format!("character {id}: progression.json: {e}"))? else {
                notes.push(format!("character {id}: progression {} is not in the client's table", p["progressionHash"]));
                continue;
            };
            if !seen.insert(r.progression) {
                return Err(format!("character {id}: progression.json: duplicate progression {}", p["progressionHash"]));
            }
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
        let level = crate::progression::character_level(defs, &ch.records);
        if level == 0 {
            return Err(format!("character {id}: progression.json: missing or invalid level progression"));
        }
        let inventory = read(&folder.join("inventory.json"))?;
        let invalid_inventory = |e: String| format!("character {id}: inventory.json: {e}");
        // the account's (Glimmer, Legendary Marks, Silver), the same in every character's inventory
        if currencies.is_none() {
            currencies = Some(list(&inventory, "currencies", |c| Ok((field(c, "itemHash")?, optional(c, "value")?))).map_err(invalid_inventory)?
                .into_iter().filter(|c| c.1 > 0).collect());
        }
        let (lost, own): (Vec<_>, Vec<_>) = inventory_items(&inventory).map_err(invalid_inventory)?.into_iter().partition(|(bucket, _)| *bucket == LOST_ITEMS);
        let lost = lost.into_iter().map(|(_, it)| it);
        for (_, it) in own {
            // equipped, or could be: its servers found the item's requirements met
            let usable = field(it, "isEquipped").map_err(invalid_inventory)? || optional(it, "canEquip").map_err(invalid_inventory)?;
            let it = owned(it, &index, &mut instances, &folder.join("items"), &format!("character {id}"), &mut notes).map_err(invalid_inventory)?;
            // Bungie.net has the item equipped, or says it can be, so its servers found the slot unlocked
            // and the item's requirements met: the flags those name are true. A flag is kept where the
            // client stores it (the account's or the character's list); one with no stored
            // slot is derived (the class, the weapon types) and not ours to keep.
            if let Some(row) = crate::gear::by_hash(it.hash).filter(|_| usable) {
                for f in crate::gear::equip_flags(row).0 {
                    match crate::invest::flag_slot(f as i64) {
                        Some(crate::invest::FlagSlot::Character(_)) => drop(ch.flags.insert(f, 2)),
                        Some(_) => drop(account.flags.insert(f, 2)),
                        None => {}
                    }
                }
            }
            // a quest is at the step whose item is carried
            if let Some((counter, value)) = crate::quests::carried(&it) {
                ch.counters.insert(counter, value);
            }
            put(&mut ch.items, it);
        }
        for it in lost {
            let it = owned(it, &index, &mut instances, &folder.join("items"), &format!("character {id}: Lost Items"), &mut notes).map_err(invalid_inventory)?;
            put(&mut ch.lost_items, it);
        }
        for e in crate::inventory::character_entries(&ch.items, &ch.lost_items).1 {
            notes.push(format!("character {id}: {e} (not shown)"));
        }
        if !ch.items.iter().any(|it| it.equipped) {
            return Err(invalid_inventory("no equipped items".into()));
        }
        // completed activities: the completion flag Bungie's manifest gives each activity, by its
        // hash in the client's flag storage (every one is a character flag)
        match read(&folder.join("activities.json")) {
            Err(e) => notes.push(format!("character {id}: no activity completions ({e})")),
            Ok(acts) => {
                for a in acts["available"].as_array().into_iter().flatten().filter(|a| a["isCompleted"].as_bool() == Some(true)) {
                    let Ok(hash) = field(a, "activityHash") else {
                        notes.push(format!("character {id}: completed activity has no valid activityHash"));
                        continue;
                    };
                    match completion_flag(hash) {
                        Some(f) => drop(ch.flags.insert(f as i32, 2)),
                        None => notes.push(format!("character {id}: activity {hash} has no completion flag the client stores")),
                    }
                }
            }
        }
        if level != optional::<i32>(c, "characterLevel")? {
            notes.push(format!("character {id}: level {level} from its record, Bungie.net says {}", c["characterLevel"]));
        }
        if level > 1 {
            crate::rewards::past_the_prologue(&mut account.flags, &mut ch);
            crate::rewards::finish_unreported(&mut ch);
        } else {
            ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 2);
        }
        account.characters.push(ch);
    }
    // The vault is given to the account that signs in, and only then does the inventory hold the backpack and the
    // currencies their amounts.
    if let Ok(vault) = read(&dir.join("vault.json")) {
        let invalid = |e: String| format!("vault.json: {e}");
        for (_, it) in inventory_items(&vault).map_err(invalid)? {
            put(&mut account.vault, owned(it, &index, &mut instances, &dir.join("items"), "vault", &mut notes).map_err(invalid)?);
        }
        if let Some(c) = currencies {
            for (hash, value) in c {
                put(&mut account.vault, Item { id: 0, hash, quantity: value, equipped: false, primary: None, record: None, reported: None, progress: vec![], marks: 0 });
            }
        }
        for e in crate::inventory::account_entries(&account.vault, account.characters.iter().flat_map(|c| &c.items)).1 {
            notes.push(format!("vault: {e} (not shown)"));
        }
    } else {
        notes.push("not imported: backpack, vault and currencies (only given to the account that signs in)".into());
    }
    notes.push("not imported: grimoire cards (no known place in the families)".into());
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

    /// Helmet 1777045417 as Bungie.net gave it for a character last played before The Taken King: level 24 and
    /// quality 60 are defense 150 in the client, with its upgrades it had 170.
    #[test]
    fn upgraded_item_keeps_its_numbers() {
        use crate::item_stats::{solve, stat, Instance};
        let node = |(on, step, state): (bool, i32, i32)| serde_json::json!({"isActivated": on, "stepIndex": step, "state": state});
        let nodes: Vec<Json> = [(false, 1, 6), (false, 0, 3), (true, 0, 13), (true, 3, 13), (true, 0, 13), (false, 0, 3)].map(node).to_vec();
        let page = |defense: i32| serde_json::json!({
            "itemHash": 1777045417, "itemInstanceId": "1", "isEquipped": true, "stackSize": 1, "itemLevel": 24, "qualityLevel": 60,
            "talentGridHash": 3076184456u32, "nodes": nodes, "primaryStat": {"statHash": 3897883278u32, "value": defense},
            "stats": [{"statHash": 144602215, "value": 16}, {"statHash": 1735777505, "value": 16}, {"statHash": 4244567218u32, "value": 0}]});
        let row = crate::gear::by_hash(1777045417).unwrap();
        let grid = &crate::gear::grids()[row.talent_grid.unwrap() as usize];
        // defense, Intellect, Discipline and Strength in the client, and the stats no roll gives
        let shown = |it: &Item| {
            let rep = it.reported.as_ref().unwrap();
            let (nodes, rolls, missed) = solve(row, grid, rep.item_level, rep.quality_level, &rep.nodes, &rep.stats).unwrap();
            let i = Instance { item: row, grid: Some(grid), level: rep.item_level, quality: rep.quality_level, nodes, rolls };
            ([0, 5, 6, 7].map(|s| stat(&i, s)), missed)
        };
        let mut it = item(&page(170), &HashMap::new()).unwrap();
        assert_eq!(shown(&it), ([150, 15, 15, 0], vec![5, 6]));
        assert_eq!(settle_quality(row, &mut it), None);
        assert_eq!(shown(&it), ([170, 16, 16, 0], vec![]));
        assert_eq!(it.reported.as_ref().unwrap().quality_level, 100);
        assert_eq!(grid_problem(row, it.reported.as_ref()), None);
        // a number no quality gives is said, and changes nothing
        for defense in [140, 999] {
            let mut it = item(&page(defense), &HashMap::new()).unwrap();
            assert!(settle_quality(row, &mut it).unwrap().contains("the client will show 150"));
            assert_eq!(it.reported.as_ref().unwrap().quality_level, 60);
        }
    }

    #[test]
    fn incomplete_archive_is_not_a_replacement_account() {
        use serde_json::json;
        use std::fs;
        let dir = dattowatto("incomplete");
        let reject = |file: &Path, at: &str, replacement: Json, why: &str| {
            let bytes = fs::read(file).unwrap();
            let mut response: Json = serde_json::from_slice(&bytes).unwrap();
            *response.pointer_mut(at).unwrap() = replacement;
            fs::write(file, response.to_string()).unwrap();
            let err = import(&dir).err().unwrap_or_else(|| panic!("accepted {} {at}", file.display()));
            assert!(err.contains(why), "{at}: {err}");
            fs::write(file, bytes).unwrap();
        };
        let summary = dir.join("summary.json");
        let chars = &read(&summary).unwrap()["characters"];
        let first = &chars[0]["characterBase"]["characterId"];
        reject(&summary, "/ErrorCode", json!(5), "ErrorCode");
        reject(&summary, "/ErrorStatus", json!("DestinyAccountNotFound"), "DestinyAccountNotFound");
        reject(&summary, "/Response/data/characters", json!([]), "no characters");
        reject(&summary, "/Response/data/characters/0/characterBase/characterId", json!("0"), "characterId");
        reject(&summary, "/Response/data/characters/0/characterBase/membershipId", json!("1"), "membershipId");
        reject(&summary, "/Response/data/characters/1/characterBase/characterId", first.clone(), "duplicate characterId");
        reject(&summary, "/Response/data/characters/0/characterBase/customization/hairIndex", json!(261), "hairIndex");

        let folder = dir.join(format!("character-{}", first.as_str().unwrap()));
        let progression = folder.join("progression.json");
        reject(&progression, "/Response/data/progressions", json!([]), "level progression");
        reject(&progression, "/Response/data/progressions/0/currentProgress", json!(1i64 << 32), "currentProgress");
        let duplicate = read(&progression).unwrap()["progressions"][0].clone();
        reject(&progression, "/Response/data/progressions/1", duplicate, "duplicate progression");
        let inventory = folder.join("inventory.json");
        reject(&inventory, "/Response/data/buckets", json!({}), "equipped");
        reject(&inventory, "/Response/data/buckets/Equippable", json!({}), "Equippable");
        reject(&inventory, "/Response/data/buckets/Equippable/0/items", Json::Null, "items");
        reject(&inventory, "/Response/data/buckets/Equippable/0/items/0/itemHash", json!(1u64 << 32), "itemHash");
        reject(&inventory, "/Response/data/buckets/Equippable/0/items/0/itemInstanceId", json!("0"), "itemInstanceId");
        reject(&inventory, "/Response/data/buckets/Equippable/0/items/0/stackSize", json!(-1), "stackSize");
        reject(&inventory, "/Response/data/buckets/Equippable/0/items/0/nodes/0/stepIndex", json!(-1), "stepIndex");
        let second = dir.join(format!("character-{}/inventory.json", chars[1]["characterBase"]["characterId"].as_str().unwrap()));
        let other = read(&second).unwrap()["buckets"]["Equippable"][0]["items"][0]["itemInstanceId"].clone();
        reject(&inventory, "/Response/data/buckets/Equippable/0/items/0/itemInstanceId", other, "duplicate itemInstanceId");
        fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
    }

    #[test]
    fn optional_pages_and_items_without_instance_ids() {
        use serde_json::json;
        use std::fs;
        let dir = dattowatto("optional");
        let folder = dir.join("character-2305843009215854418");
        fs::remove_file(folder.join("activities.json")).unwrap();
        fs::remove_dir_all(folder.join("items")).unwrap();
        let path = folder.join("inventory.json");
        let mut inventory = read(&path).unwrap();
        let stack = json!({"itemInstanceId":"0", "itemHash":crate::rewards::GLIMMER, "isEquipped":false, "stackSize":2});
        let unknown = json!({"itemInstanceId":"1", "itemHash":u32::MAX, "isEquipped":false, "stackSize":1});
        inventory["buckets"]["Item"][0]["items"] = json!([stack, stack, unknown]);
        fs::write(path, json!({"Response":{"data":inventory}}).to_string()).unwrap();
        let (account, notes) = import(&dir).unwrap();
        let items = &account.characters[0].items;
        assert_eq!(items.iter().filter(|i| i.id == 0).map(|i| i.quantity).collect::<Vec<_>>(), [4], "one stack");
        assert!(items.iter().any(|i| i.id == 1 && i.hash == u32::MAX));
        assert!(notes.iter().any(|n| n.contains("no activity completions")));
        assert!(notes.iter().any(|n| n.contains("kept, not served")));
        fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
    }

    /// What only the account that signs in is given: the vault, the backpack, Lost Items, goals and currencies.
    #[test]
    fn signed_in_account_has_its_vault() {
        use serde_json::json;
        use std::fs;
        let _store = crate::account::test_store();
        let dir = dattowatto("signed_in");
        let folder = dir.join("character-2305843009215854418");
        let path = folder.join("inventory.json");
        let answer = |data: Json| json!({"ErrorCode": 1, "Response": {"data": data}}).to_string();
        let mut inventory = read(&path).unwrap();
        // a weapon that is not worn (a copy of the worn one, locked), a stack in two entries, a quest's step, a bounty
        let weapon = inventory_items(&inventory).unwrap().into_iter().map(|(_, it)| it.clone())
            .find(|it| it["itemHash"].as_u64().and_then(|h| crate::gear::by_hash(h as u32)).is_some_and(|r| r.bucket == 2)).expect("a primary weapon");
        let copy = |id: &str| {
            let mut it = weapon.clone();
            (it["itemInstanceId"], it["isEquipped"], it["locked"]) = (json!(id), json!(false), json!(true));
            it
        };
        let hash_of = |index: usize| crate::gear::items().iter().find(|r| r.index == index as i64).expect("an item").hash;
        let line = crate::quests::lines().values().find(|l| l.steps.len() > 2).expect("a quest");
        let (value, step) = line.steps[1];
        let stack = |hash: u32, n: i32| json!({"itemInstanceId": "0", "itemHash": hash, "isEquipped": false, "stackSize": n});
        const SPINMETAL: u32 = 2882093969;
        inventory["buckets"]["Item"] = json!([
            {"bucketHash": 1, "items": [stack(SPINMETAL, 200), stack(SPINMETAL, 5), copy("71")]},
            {"bucketHash": 2, "items": [{"itemInstanceId": "72", "itemHash": hash_of(step), "isEquipped": false, "stackSize": 1,
                                         "objectives": [{"progress": 3}]}]},
            {"bucketHash": LOST_ITEMS, "items": [copy("73")]}]);
        inventory["currencies"] = json!([{"itemHash": crate::rewards::GLIMMER, "value": 18061}, {"itemHash": 2534352370u32, "value": 0}]);
        fs::write(&path, answer(inventory)).unwrap();
        let without = import(&dir).unwrap();
        assert!(without.0.vault.is_empty() && without.1.iter().any(|n| n.contains("backpack, vault and currencies")));
        fs::write(dir.join("vault.json"), answer(json!({"buckets": [{"bucketHash": 3, "items": [copy("74"), stack(SPINMETAL, 200)]}]}))).unwrap();
        let (account, notes) = import(&dir).unwrap();
        assert!(!notes.iter().any(|n| n.contains(": item ") || n.contains("not shown") || n.contains("vault")), "{notes:?}");
        let ch = &account.characters.iter().find(|c| c.id == 2305843009215854418).unwrap();
        let by_id = |items: &[Item], id: i64| items.iter().find(|i| i.id == id).cloned();
        assert_eq!(ch.items.iter().filter(|i| i.hash == SPINMETAL).map(|i| i.quantity).collect::<Vec<_>>(), [205]);
        assert_eq!(by_id(&ch.items, 71).map(|i| (i.marks, i.equipped)), Some((1, false)));
        assert_eq!(by_id(&ch.items, 72).map(|i| i.progress), Some(vec![3]));
        assert_eq!(ch.counters.get(&line.counter), Some(&value), "the quest is at the step it carries");
        assert_eq!(ch.lost_items.iter().map(|i| i.id).collect::<Vec<_>>(), [73]);
        assert_eq!(account.vault.iter().map(|i| (i.id, i.quantity)).collect::<Vec<_>>(), [(74, 1), (0, 200), (0, 18061)]);
        assert_eq!(account.vault[2].hash, crate::rewards::GLIMMER);
        // an id in two places is not two items
        fs::write(dir.join("vault.json"), answer(json!({"buckets": [{"items": [copy("71")]}]}))).unwrap();
        assert!(import(&dir).err().unwrap().contains("duplicate itemInstanceId 71"));
        fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
    }

    #[test]
    fn dattowatto_account() {
        let dir = dattowatto("account");
        let (a, notes) = import(&dir).expect("import");
        std::fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
        assert_eq!((a.characters.len(), a.grimoire), (3, 5450));
        // every item's numbers are the client's own
        assert!(!notes.iter().any(|n| n.contains(": item ")), "{notes:?}");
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
        // and nobody the Iron Temple (5752). Three more each are ours, not reported (B0377): the prologue's (130), the
        // reveal's (131) and Hangar Stakes' (3819)
        assert!(a.characters.iter().all(|c| [130, 131, 3819].iter().all(|f| c.flags.get(f) == Some(&2))));
        let done = |c: &Character| c.flags.iter().filter(|(&f, &v)| v == 2 && ![2502, 2503, 2504, 4998, 130, 131, 3819].contains(&f)).count();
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
        let (_, Value::Struct(item)) = crate::gear::owned_item_values(1, crate::gear::OWNER_CHARACTER, std::slice::from_ref(primary)).remove(0) else { panic!() };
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
            let (_, Value::Struct(m)) = crate::gear::owned_item_values(1, crate::gear::OWNER_CHARACTER, std::slice::from_ref(i)).remove(0) else { panic!() };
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
            let (_, Value::Struct(m)) = crate::gear::owned_item_values(1, crate::gear::OWNER_CHARACTER, std::slice::from_ref(i)).remove(0) else { panic!() };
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
        assert_eq!(notes.len(), 2, "{notes:?}");
        // Light 400 among the 13 stats Bungie.net computed
        assert_eq!(a.characters[0].stats.len(), 13);
        assert!(a.characters.iter().all(|c| c.stats.contains(&(crate::gear::LIGHT_STAT, 400))));
    }

    /// The stats worked out from what a character wears are the ones Bungie.net computed, Light with them.
    #[test]
    fn dattowatto_character_stats_follow_from_the_worn_items() {
        let (a, _) = import(&dattowatto("stats")).unwrap();
        for ch in &a.characters {
            let flags = crate::invest::flag_settings_of(a.flags.iter().map(|(&f, &v)| (f, v)).collect(), Some(ch));
            let ours = crate::item_stats::character_stats(&ch.items, &crate::rewards::unlock_state(&flags, crate::invest::server_time()));
            assert_eq!(ours.len(), 12);
            for &(hash, value) in &ch.stats {
                let row = crate::gear::stat_index(hash).unwrap() as i8;
                // (Bungie.net lists a defense, always 0, which is no character's)
                assert_eq!(ours.iter().find(|s| s.0 == row).map_or(0, |s| s.1), value, "stat row {row}");
            }
            // all but the weapon's own, which the reported list leaves out when they are 0
            assert!(ours.iter().all(|&(row, v)| v == 0 || ch.stats.iter().any(|s| crate::gear::stat_index(s.0) == Some(row as i64))));
        }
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
                let r = record(p, &index).expect("valid record").expect("known progression");
                let rank = crate::progression::walk_steps(defs.progression(r.progression), r.total).0;
                // Bungie.net reports -1 for a progression that has no steps
                if defs.progressions[r.progression as usize].steps.is_empty() {
                    continue;
                }
                assert_eq!(rank, field::<i32>(p, "level").unwrap(), "progression {} total {}", p["progressionHash"], r.total);
                checked += 1;
            }
        }
        std::fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
        assert!(checked > 100, "{checked}");
    }
}
