//! The two inventory lists the client keeps, and which section of them each item goes in.
//!
//! An item a character or the account has is an entry 0x808016E0 {i16 item index, i64 instance
//! id, i32 quantity, i32, u32 flags} of one of two fixed lists: the character's (active
//! character member 3 at +0x30, 0x80800F9F: {i32, 340 entries}) or the account's (profile
//! member 6 at +0x4C0, 0x80800FE6: {i32, 326 entries}). An entry whose index is -1 is free
//! (01017450, and the free-entry counter 0026c5xx).
//!
//! Each list is cut into fixed sections by inventory bucket. The table is investment root
//! +0x108 (tag 80a5ffb6, definitions manager slot +0x98 -> 0025d480): at +0x84 a count, at +0x88
//! that many 0x14-byte rows {u8 bucket code, i32 first entry @+4, i32 entries @+8, i32 @+0xc,
//! u8 list @+0x10 (0 the character's, 1 the account's), u8 @+0x11, u8 @+0x12}. An item's bucket
//! is its definition's +0x88 byte. The client only looks for an item inside its bucket's
//! section: the stack counter (0026be90) sums the quantity of the entries there with the item's
//! index (or, for an item whose units are instances of their own, definition +0x8b, matches the
//! instance id), and the entry finder (0026c3xx) and the remover (0026d120 -> 01017320) walk
//! the same range. An item outside its section is in the list but not where the client looks.
//!
//! Currencies and materials are such entries: Glimmer (bucket 31), Silver (34) and Legendary
//! Marks (35) have one entry each in the account's list, Vanguard and Crucible Marks (32, 33)
//! one each in the character's, and materials (5) and consumables (1) 20 each in the
//! character's. Their units stack in the entry's quantity, up to the definition's +0x84 per
//! entry, with no instance id and no item object.

use crate::account::Item;
use crate::gear;
use crate::invest::Value;

/// Entries of the character's list (0x80800FA1) and the account's (0x80800FE8).
pub const CHARACTER_ENTRIES: usize = 340;
pub const ACCOUNT_ENTRIES: usize = 326;

/// Which list a bucket's section is in (row +0x10).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum List {
    Character,
    Account,
}

/// A row of the bucket table.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Bucket {
    pub code: u8,
    pub first: usize,
    pub entries: usize,
    pub list: List,
}

/// The bucket table (investment root +0x108; data +0x84 count, +0x88 rows; a tag's data
/// starts 8 bytes into it).
pub fn buckets() -> &'static [Bucket] {
    static T: std::sync::OnceLock<Vec<Bucket>> = std::sync::OnceLock::new();
    T.get_or_init(|| {
        let b = crate::progression::tag(0x108);
        let n = crate::progression::u32_at(b, 8 + 0x84) as usize;
        (0..n)
            .map(|i| {
                let r = 8 + 0x88 + 0x14 * i;
                Bucket {
                    code: b[r],
                    first: crate::progression::u32_at(b, r + 4) as usize,
                    entries: crate::progression::u32_at(b, r + 8) as usize,
                    list: if b[r + 0x10] == 1 { List::Account } else { List::Character },
                }
            })
            .collect()
    })
}

pub fn bucket(code: u8) -> Option<&'static Bucket> {
    buckets().iter().find(|b| b.code == code)
}

/// One entry: (item index, instance id, quantity).
pub type Entry = (i64, i64, i32, u8);

/// The entries of one list, each item in its bucket's section: an item whose units are
/// instances takes one entry, its instance id with quantity 1; a stack takes as many entries
/// as its quantity needs at the definition's most per entry, with instance id 0. Items of a
/// bucket in the other list, or of no bucket, are not in this list; an item that finds its
/// section full is returned as an error (where it would go instead, the postmaster, is not
/// traced).
pub fn entries<'a>(items: impl IntoIterator<Item = &'a Item>, list: List) -> (Vec<Option<Entry>>, Vec<String>) {
    fill(items.into_iter().map(|it| (it, gear::by_hash(it.hash).and_then(|row| bucket(row.bucket)))), list)
}

/// The postmaster's sections, by the bucket hash list (investment root +0x268, tag 80a5e238,
/// definitions manager slot +0x158, read by bucket code in 0025b0e0): Bungie's manifest names
/// 16 BUCKET_MAIL (Messages), 20 BUCKET_RECOVERY (Lost Items) and 21 BUCKET_COMMERCIALIZATION
/// (Special Orders, the account's).
pub const MESSAGES: u8 = 16;
pub const LOST_ITEMS: u8 = 20;
pub const SPECIAL_ORDERS: u8 = 21;

/// The character's list: its items in their own sections and its Lost Items in bucket 20's.
pub fn character_entries<'a>(items: &'a [Item], lost: &'a [Item]) -> (Vec<Option<Entry>>, Vec<String>) {
    let own = items.iter().map(|it| (it, gear::by_hash(it.hash).and_then(|row| bucket(row.bucket))));
    fill(own.chain(lost.iter().map(|it| (it, bucket(LOST_ITEMS)))), List::Character)
}

/// Room left in Lost Items for one more item (an entry).
pub fn lost_items_room(lost: &[Item]) -> bool {
    let b = bucket(LOST_ITEMS).expect("bucket 20");
    let (out, errors) = fill(lost.iter().map(|it| (it, Some(b))), List::Character);
    errors.is_empty() && out[b.first..b.first + b.entries].iter().any(|e| e.is_none())
}

/// The account's list: the vault's items, each in the vault section its bucket transfers to
/// ([`vault_bucket`]), and the account-bucket items the characters carry. A vault item whose
/// bucket the vault takes no item of is returned as an error.
pub fn account_entries<'a>(vault: &'a [Item], carried: impl IntoIterator<Item = &'a Item>) -> (Vec<Option<Entry>>, Vec<String>) {
    let mut errors = vec![];
    let mut placed = vec![];
    for it in vault {
        let Some(row) = gear::by_hash(it.hash) else { continue };
        match vault_bucket(row.bucket).and_then(bucket) {
            Some(b) => placed.push((it, Some(b))),
            None => errors.push(format!("vault item {} ({}): the vault takes no item of bucket {}", it.id, it.hash, row.bucket)),
        }
    }
    for it in carried {
        placed.push((it, gear::by_hash(it.hash).and_then(|row| bucket(row.bucket))));
    }
    let (out, more) = fill(placed, List::Account);
    errors.extend(more);
    (out, errors)
}

fn fill<'a>(items: impl IntoIterator<Item = (&'a Item, Option<&'static Bucket>)>, list: List) -> (Vec<Option<Entry>>, Vec<String>) {
    let len = match list {
        List::Character => CHARACTER_ENTRIES,
        List::Account => ACCOUNT_ENTRIES,
    };
    let mut out: Vec<Option<Entry>> = vec![None; len];
    let mut errors = vec![];
    for (inst, b) in items {
        let Some(row) = gear::by_hash(inst.hash) else { continue };
        let Some(b) = b.filter(|b| b.list == list) else { continue };
        let mut left = if row.unique { 1 } else { inst.quantity.max(0) };
        while left > 0 {
            let take = if row.unique { 1 } else { left.min(row.max_stack.max(1)) };
            let section = b.first..(b.first + b.entries).min(len);
            let Some(free) = section.clone().find(|&i| out[i].is_none()) else {
                errors.push(format!("item {} ({}): bucket {} is full ({} entries)", inst.id, inst.hash, b.code, b.entries));
                break;
            };
            out[free] = Some((row.index, if row.unique { inst.id } else { 0 }, take, inst.marks));
            left -= take;
        }
    }
    (out, errors)
}

/// The vault vendor's hash (Bungie's manifest names vendor 892630493 "Vault"; row 26 of the
/// vendor list).
pub const VAULT_VENDOR: u32 = 892630493;

/// The transfer rows {from bucket, to bucket} of a vendor (analysis/ps4-0133/investment/vendors.tsv,
/// tools/packages/vendor_table.py: the list 00290a30 walks).
pub fn vendor_transfers(vendor: u32) -> Option<Vec<(u8, u8)>> {
    static TSV: &str = include_str!("../../analysis/ps4-0133/investment/vendors.tsv");
    let line = TSV.lines().filter(|l| !l.starts_with('#')).skip(1).find(|l| l.split('\t').nth(1) == Some(&vendor.to_string()))?;
    let cell = line.split('\t').nth(3).unwrap_or("");
    Some(cell.split(',').filter(|c| !c.is_empty()).map(|c| {
        let (a, b) = c.split_once(':').expect("from:to");
        (a.parse().expect("from"), b.parse().expect("to"))
    }).collect())
}

/// The bucket an item of bucket `code` sits in while it is in the vault: the vault's transfer
/// row for `code` (0026d970 -> 00290a30 -> 0026d850 -> 0026c0e0), or `code` itself for a bucket
/// of the account's list the vault has no row for (Glimmer and the other account currencies).
/// None when the row says 255 (the vault's own sections) or for a character bucket it has no
/// row for (subclasses, marks).
pub fn vault_bucket(code: u8) -> Option<u8> {
    static T: std::sync::OnceLock<Vec<(u8, u8)>> = std::sync::OnceLock::new();
    let rows = T.get_or_init(|| vendor_transfers(VAULT_VENDOR).expect("the vault vendor"));
    match rows.iter().find(|r| r.0 == code) {
        Some(&(_, 255)) => None,
        Some(&(_, to)) => Some(to),
        None => bucket(code).filter(|b| b.list == List::Account).map(|_| code),
    }
}

/// The list as its type wants it: {i32 entries in use, the entries}; a free entry has index -1.
pub fn list_value(entries: &[Option<Entry>]) -> Value {
    use Value::*;
    let used = entries.iter().filter(|e| e.is_some()).count();
    let elems = entries
        .iter()
        .map(|e| {
            Some(Struct(match *e {
                Some((index, id, quantity, marks)) => vec![Some(Int(index)), Some(Int(id)), Some(Int(quantity as i64)), None, (marks != 0).then(|| Int(marks as i64))],
                None => vec![Some(Int(-1))],
            }))
        })
        .collect();
    Struct(vec![Some(Int(used as i64)), Some(Array(elems))])
}

/// Room left for `hash` in its section, in units, given the items already there.
pub fn room<'a>(items: impl IntoIterator<Item = &'a Item>, hash: u32) -> i64 {
    let Some(row) = gear::by_hash(hash) else { return 0 };
    let Some(b) = bucket(row.bucket) else { return 0 };
    let (out, _) = entries(items, b.list);
    let section = &out[b.first..(b.first + b.entries).min(out.len())];
    let per = if row.unique { 1 } else { row.max_stack.max(1) as i64 };
    let free = section.iter().filter(|e| e.is_none()).count() as i64 * per;
    let topping = section.iter().flatten().filter(|e| e.0 == row.index && !row.unique).map(|e| per - e.2 as i64).sum::<i64>();
    free + topping
}

/// Add `quantity` units of a stacking item to `items` (merged into an existing stack of it).
/// Returns how many fitted.
pub fn add_stack(items: &mut Vec<Item>, new: impl FnOnce() -> Item, hash: u32, quantity: i32) -> i32 {
    let fit = room(items.iter(), hash).min(quantity.max(0) as i64) as i32;
    if fit <= 0 {
        return 0;
    }
    match items.iter_mut().find(|it| it.hash == hash) {
        Some(it) => it.quantity += fit,
        None => {
            let mut it = new();
            it.quantity = fit;
            items.push(it);
        }
    }
    fit
}

/// The hash of the vendor at `index` of the vendor list (vendors.tsv), the index a transfer
/// request names.
pub fn vendor_hash(index: i64) -> Option<u32> {
    static TSV: &str = include_str!("../../analysis/ps4-0133/investment/vendors.tsv");
    let line = TSV.lines().filter(|l| !l.starts_with('#')).skip(1).find(|l| l.split('\t').next() == Some(&index.to_string()))?;
    line.split('\t').nth(1)?.parse().ok()
}

/// Is `code` one of the vault's own sections (a bucket the vault's rows move items to)?
pub fn is_vault_section(code: u8) -> bool {
    vendor_transfers(VAULT_VENDOR).unwrap_or_default().iter().any(|r| r.1 == code)
}

/// Units of a stacking item, or 1 for an instanced one, that fit in bucket `b`'s section of
/// a list laid out as `out`.
fn free_units(out: &[Option<Entry>], b: &Bucket, row: &gear::Item) -> i64 {
    let section = &out[b.first.min(out.len())..(b.first + b.entries).min(out.len())];
    let per = if row.unique { 1 } else { row.max_stack.max(1) as i64 };
    let free = section.iter().filter(|e| e.is_none()).count() as i64 * per;
    let topping = section.iter().flatten().filter(|e| e.0 == row.index && !row.unique).map(|e| per - e.2 as i64).sum::<i64>();
    free + topping
}

/// Which way a transfer goes: into or out of the vault, or out of Lost Items.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Direction {
    ToVault,
    FromVault,
    FromLostItems,
}

/// The direction of a transfer request through vendor `vendor` (a vendor list index) for an
/// item that is now in bucket `category`, as the client checks it before it sends the request
/// (0026d970: the vendor's row whose `from` is `category`, 00290a30; its `to`, 255 meaning the
/// item's own bucket, 0026c0e0). The vault's, and a postmaster's for Lost Items; the backend
/// keeps no Messages or Special Orders.
pub fn transfer_direction(vendor: i64, category: u8) -> Result<Direction, String> {
    let hash = vendor_hash(vendor).ok_or_else(|| format!("no vendor {vendor}"))?;
    let rows = vendor_transfers(hash).unwrap_or_default();
    if hash != VAULT_VENDOR {
        return match rows.iter().find(|r| r.0 == category) {
            Some(&(LOST_ITEMS, 255)) => Ok(Direction::FromLostItems),
            Some(_) => Err(format!("vendor {vendor} ({hash}): bucket {category} is not kept")),
            None => Err(format!("vendor {vendor} ({hash}) takes no item of bucket {category}")),
        };
    }
    // the vault's rows for its own sections say 255 (back to the item's own bucket); every
    // other row names one of its sections
    rows.iter().find(|r| r.0 == category).ok_or_else(|| format!("the vault takes no item of bucket {category}"))?;
    Ok(if is_vault_section(category) { Direction::FromVault } else { Direction::ToVault })
}

/// Move `quantity` units of item `hash` (an instanced item: the one with `instance`) from the
/// items of `from` to those of `to`, if `to` has room for them: a stack is split (the rest stays
/// behind) and merged into a stack of the same item at the other end. An equipped item does not
/// move (0026d850's error 9). The vault's room is in the section its row gives the item.
pub fn transfer(direction: Direction, character: &mut Vec<Item>, lost: &mut Vec<Item>, vault: &mut Vec<Item>, instance: i64,
                hash: u32, quantity: i32) -> Result<(), String> {
    let row = gear::by_hash(hash).ok_or_else(|| format!("no item {hash}"))?;
    let (from, to) = match direction {
        Direction::ToVault => (character, vault),
        Direction::FromVault => (vault, character),
        Direction::FromLostItems => (lost, character),
    };
    let units = if row.unique { 1 } else { quantity };
    if units <= 0 {
        return Err(format!("quantity {quantity}"));
    }
    let at = from.iter().position(|it| it.hash == hash && (!row.unique || it.id == instance))
        .ok_or_else(|| format!("item {instance} ({hash}) is not there"))?;
    if from[at].equipped {
        return Err(format!("item {instance} ({hash}) is equipped"));
    }
    if !row.unique && from[at].quantity < units {
        return Err(format!("{units} of item {hash} asked, {} there", from[at].quantity));
    }
    let room = match direction {
        Direction::ToVault => {
            let b = vault_bucket(row.bucket).and_then(bucket).ok_or_else(|| format!("the vault takes no item of bucket {}", row.bucket))?;
            free_units(&account_entries(to, std::iter::empty()).0, b, row)
        }
        Direction::FromVault | Direction::FromLostItems => {
            let b = bucket(row.bucket).ok_or_else(|| format!("no bucket {}", row.bucket))?;
            free_units(&entries(to.iter(), b.list).0, b, row)
        }
    };
    if room < units as i64 {
        return Err(format!("no room for {units} of item {hash} (room for {room})"));
    }
    if row.unique {
        let it = from.remove(at);
        to.push(it);
        return Ok(());
    }
    from[at].quantity -= units;
    let template = if from[at].quantity == 0 { from.remove(at) } else { from[at].clone() };
    match to.iter_mut().find(|it| it.hash == hash) {
        Some(it) => it.quantity += units,
        None => to.push(Item { quantity: units, ..template }),
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn item(id: i64, hash: u32, quantity: i32) -> Item {
        Item { id, hash, quantity, equipped: false, primary: None, record: None, reported: None, progress: vec![], marks: 0 }
    }

    const GLIMMER: u32 = 3159615086;
    const VANGUARD_MARKS: u32 = 1415355173;

    #[test]
    fn the_bucket_table() {
        let all = buckets();
        assert_eq!(all.len(), 39);
        assert_eq!(bucket(31), Some(&Bucket { code: 31, first: 308, entries: 1, list: List::Account }));
        assert_eq!(bucket(2), Some(&Bucket { code: 2, first: 93, entries: 10, list: List::Character }));
        assert_eq!(bucket(5).map(|b| (b.first, b.entries)), Some((0, 20)));
        // every section fits its list and no two of a list overlap
        for l in [List::Character, List::Account] {
            let len = if l == List::Character { CHARACTER_ENTRIES } else { ACCOUNT_ENTRIES };
            let mut used = vec![false; len];
            for b in all.iter().filter(|b| b.list == l) {
                for i in b.first..b.first + b.entries {
                    assert!(!used[i], "bucket {} overlaps at {i}", b.code);
                    used[i] = true;
                }
            }
        }
        let glimmer = gear::by_hash(GLIMMER).unwrap();
        assert_eq!((glimmer.bucket, glimmer.unique, glimmer.max_stack), (31, false, 25000));
    }

    #[test]
    fn items_go_in_their_sections() {
        // a weapon of each weapon bucket, an armour piece, and a stack too large for one entry
        let weapon = gear::items().iter().find(|it| it.bucket == 2 && it.unique).unwrap();
        let helmet = gear::items().iter().find(|it| it.bucket == 7 && it.unique).unwrap();
        let material = gear::items().iter().find(|it| it.bucket == 5 && !it.unique && it.max_stack > 1 && it.max_stack < 1000).unwrap();
        let items = vec![item(10, weapon.hash, 1), item(11, helmet.hash, 1), item(12, weapon.hash, 1),
                         item(0, material.hash, material.max_stack * 2 + 3), item(0, VANGUARD_MARKS, 40), item(0, GLIMMER, 900)];
        let (ch, errors) = entries(&items, List::Character);
        assert!(errors.is_empty(), "{errors:?}");
        assert_eq!(ch[93], Some((weapon.index, 10, 1, 0)));
        assert_eq!(ch[94], Some((weapon.index, 12, 1, 0)));
        assert_eq!(ch[43], Some((helmet.index, 11, 1, 0)));
        assert_eq!(ch[0..3], [Some((material.index, 0, material.max_stack, 0)), Some((material.index, 0, material.max_stack, 0)),
                              Some((material.index, 0, 3, 0))]);
        let marks = bucket(32).unwrap().first;
        assert_eq!(ch[marks], Some((gear::by_hash(VANGUARD_MARKS).unwrap().index, 0, 40, 0)));
        assert_eq!(ch.iter().flatten().count(), 7, "Glimmer is not the character's");
        let (acc, _) = entries(&items, List::Account);
        assert_eq!(acc[308], Some((869, 0, 900, 0)));
        assert_eq!(acc.iter().flatten().count(), 1);
        // a full section
        let many: Vec<Item> = (0..11).map(|i| item(100 + i, weapon.hash, 1)).collect();
        let (_, errors) = entries(&many, List::Character);
        assert_eq!(errors.len(), 1);
        assert_eq!(room(&many[..10], weapon.hash), 0);
        assert_eq!(room(&many[..9], weapon.hash), 1);
    }

    #[test]
    fn vault_items_go_in_the_vault_sections() {
        // the vault vendor's transfer rows (vendors.tsv row 26)
        assert_eq!((vault_bucket(2), vault_bucket(4), vault_bucket(7), vault_bucket(11)), (Some(24), Some(24), Some(22), Some(22)));
        assert_eq!((vault_bucket(5), vault_bucket(1), vault_bucket(31), vault_bucket(35)), (Some(23), Some(23), Some(31), Some(35)));
        assert_eq!((vault_bucket(6), vault_bucket(32), vault_bucket(22)), (None, None, None));
        assert_eq!(vendor_transfers(2021251983), Some(vec![(16, 255), (21, 255), (20, 255)]), "the Tower's postmaster");
        let weapon = gear::items().iter().find(|it| it.bucket == 3 && it.unique).unwrap();
        let helmet = gear::items().iter().find(|it| it.bucket == 7 && it.unique).unwrap();
        let material = gear::items().iter().find(|it| it.bucket == 5 && !it.unique && it.max_stack > 1).unwrap();
        let subclass = gear::items().iter().find(|it| it.bucket == 6 && it.unique).unwrap();
        let vault = vec![item(20, weapon.hash, 1), item(21, helmet.hash, 1), item(0, material.hash, 5),
                         item(0, GLIMMER, 700), item(22, subclass.hash, 1)];
        let carried = vec![item(30, weapon.hash, 1), item(0, gear::items()[873].hash, 3)];
        let (acc, errors) = account_entries(&vault, &carried);
        assert_eq!(errors.len(), 1, "{errors:?}");
        assert!(errors[0].contains("bucket 6"), "{errors:?}");
        assert_eq!(acc[200], Some((weapon.index, 20, 1, 0)));
        assert_eq!(acc[20], Some((helmet.index, 21, 1, 0)));
        assert_eq!(acc[128], Some((material.index, 0, 5, 0)));
        assert_eq!(acc[308], Some((869, 0, 700, 0)));
        assert_eq!(acc[309], Some((873, 0, 3, 0)), "Silver a character carries is the account's");
        assert_eq!(acc.iter().flatten().count(), 5, "the carried weapon is the character's");
    }

    fn transfer_(d: Direction, ch: &mut Vec<Item>, vault: &mut Vec<Item>, instance: i64, hash: u32, quantity: i32) -> Result<(), String> {
        transfer(d, ch, &mut vec![], vault, instance, hash, quantity)
    }

    #[test]
    fn lost_items_and_the_postmaster() {
        assert_eq!(bucket(LOST_ITEMS).map(|b| (b.first, b.entries, b.list)), Some((189, 20, List::Character)));
        assert_eq!(transfer_direction(20, LOST_ITEMS), Ok(Direction::FromLostItems));
        assert_eq!(transfer_direction(36, LOST_ITEMS), Ok(Direction::FromLostItems), "the Reef's postmaster");
        assert!(transfer_direction(20, MESSAGES).is_err() && transfer_direction(20, SPECIAL_ORDERS).is_err());
        assert!(transfer_direction(20, 3).is_err());
        let weapon = gear::items().iter().find(|it| it.bucket == 3 && it.unique).unwrap();
        let mut ch: Vec<Item> = (0..10).map(|i| item(100 + i, weapon.hash, 1)).collect();
        let mut lost = vec![item(200, weapon.hash, 1)];
        let (out, errors) = character_entries(&ch, &lost);
        assert!(errors.is_empty());
        assert_eq!(out[189], Some((weapon.index, 200, 1, 0)), "the first entry of Lost Items");
        assert!(lost_items_room(&lost));
        assert!(!lost_items_room(&(0..20).map(|i| item(300 + i, weapon.hash, 1)).collect::<Vec<_>>()));
        // claimed with the section full: refused; with room: back in the special weapons
        assert!(transfer(Direction::FromLostItems, &mut ch, &mut lost, &mut vec![], 200, weapon.hash, 1).is_err());
        ch.pop();
        transfer(Direction::FromLostItems, &mut ch, &mut lost, &mut vec![], 200, weapon.hash, 1).unwrap();
        assert!(lost.is_empty() && ch.iter().any(|i| i.id == 200));
    }

    #[test]
    fn transfers_through_the_vault() {
        assert_eq!(vendor_hash(26), Some(VAULT_VENDOR));
        assert_eq!(transfer_direction(26, 3), Ok(Direction::ToVault));
        assert_eq!(transfer_direction(26, 24), Ok(Direction::FromVault));
        assert!(transfer_direction(26, 6).is_err(), "subclasses do not go in the vault");
        assert!(transfer_direction(20, 16).is_err(), "no Messages are kept");
        let weapon = gear::items().iter().find(|it| it.bucket == 3 && it.unique).unwrap();
        let material = gear::items().iter().find(|it| it.bucket == 5 && !it.unique && it.max_stack >= 10).unwrap();
        let mut ch = vec![item(40, weapon.hash, 1), item(41, weapon.hash, 1), item(0, material.hash, 10)];
        ch[1].equipped = true;
        let mut vault = vec![];
        transfer_(Direction::ToVault, &mut ch, &mut vault, 40, weapon.hash, 1).unwrap();
        assert!(transfer_(Direction::ToVault, &mut ch, &mut vault, 41, weapon.hash, 1).is_err(), "equipped");
        transfer_(Direction::ToVault, &mut ch, &mut vault, 0, material.hash, 4).unwrap();
        transfer_(Direction::ToVault, &mut ch, &mut vault, 0, material.hash, 2).unwrap();
        assert!(transfer_(Direction::ToVault, &mut ch, &mut vault, 0, material.hash, 5).is_err(), "only 4 left");
        assert_eq!(ch.iter().map(|i| (i.id, i.quantity)).collect::<Vec<_>>(), vec![(41, 1), (0, 4)]);
        assert_eq!(vault.iter().map(|i| (i.id, i.quantity)).collect::<Vec<_>>(), vec![(40, 1), (0, 6)]);
        let (acc, errors) = account_entries(&vault, std::iter::empty());
        assert!(errors.is_empty());
        assert_eq!((acc[200], acc[128]), (Some((weapon.index, 40, 1, 0)), Some((material.index, 0, 6, 0))));
        transfer_(Direction::FromVault, &mut ch, &mut vault, 0, material.hash, 6).unwrap();
        assert_eq!(ch[1].quantity, 10);
        assert_eq!(vault.len(), 1);
        // a full vault weapon section (108 entries) takes no more
        let mut full: Vec<Item> = (0..108).map(|i| item(1000 + i, weapon.hash, 1)).collect();
        assert!(transfer_(Direction::ToVault, &mut vec![item(50, weapon.hash, 1)], &mut full, 50, weapon.hash, 1).is_err());
        // a character's full special weapon section takes nothing out of the vault
        let mut ten: Vec<Item> = (0..10).map(|i| item(2000 + i, weapon.hash, 1)).collect();
        assert!(transfer_(Direction::FromVault, &mut ten, &mut vault, 40, weapon.hash, 1).is_err());
    }

    #[test]
    fn stacks_merge_up_to_their_room() {
        let mut items = vec![];
        assert_eq!(add_stack(&mut items, || item(0, GLIMMER, 0), GLIMMER, 24000), 24000);
        assert_eq!(add_stack(&mut items, || item(0, GLIMMER, 0), GLIMMER, 5000), 1000, "one entry of 25,000");
        assert_eq!(items.len(), 1);
        assert_eq!(items[0].quantity, 25000);
        let v = list_value(&entries(&items, List::Account).0);
        let Value::Struct(f) = v else { panic!() };
        assert_eq!(f[0], Some(Value::Int(1)));
    }
}
