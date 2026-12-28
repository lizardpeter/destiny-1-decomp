//! What a player does with items outside a fight: buys them, wears them, takes them apart. Each is a world server
//! request; the client checks first whether it may (price, requirements, room) and shows what the next profile says.
//! A request the backend refuses is answered like any other (no failure status is known) and changes nothing.
//!
//! What a sale is and costs is the client's own data: analysis/ps4-0133/investment/vendor_sales.tsv. D1 Reimagined found
//! the requests and what a purchase, an equip and a dismantle do to the profile, with this game on a PS4.

use crate::{account::{Account, Item}, gear, inventory, inventory::List, invest, progression::Unlocks, quests};

/// {i8 vendor, i16 sale, i64 the client's time}
pub const BUY: u16 = 0x385;
/// {i64 instance}
pub const EQUIP: u16 = 0x193;
/// {i64 instance}
pub const UNEQUIP: u16 = 0x194;
/// {{bool instanced, i64 instance, i16 item index}, i32}: the item's own action: "shard" (a dismantle) for gear, else a use
pub const ACTION: u16 = 0x192;
/// Lock or track an item: {its instance and row, its marks from now on} (0x80801A03; 00a29d30: 1 locked, 2 tracked).
pub const MARK: u16 = 0x196;

/// A sale of a vendor's: vendor_sales.tsv.
#[derive(Clone, Debug, PartialEq)]
pub struct Sale {
    pub item: usize,
    /// what it is sold at; 0: the item's own
    pub level: i32,
    /// the character level the item needs to be worn; 0: what the item's own rule says
    pub required: i32,
    pub quantity: i32,
    /// (item index, quantity)
    pub price: Vec<(usize, i32)>,
}

pub fn sale(vendor: i64, sale: i64) -> Option<&'static Sale> {
    static T: std::sync::OnceLock<std::collections::HashMap<(i64, i64), Sale>> = std::sync::OnceLock::new();
    T.get_or_init(|| {
        let text = include_str!("../../analysis/ps4-0133/investment/vendor_sales.tsv");
        text.lines().filter(|l| !l.starts_with('#')).skip(1).map(|l| {
            let c: Vec<&str> = l.split('\t').collect();
            let n = |i: usize| c[i].parse::<i64>().expect("a number");
                        ((n(0), n(1)), Sale { item: n(2) as usize, level: n(3) as i32, required: n(4) as i32, quantity: n(5) as i32, price: quantities(c[6]) })
        }).collect()
    }).get(&(vendor, sale))
}

/// Is the item's action a dismantle (item_actions.tsv)?
fn can_dismantle(index: i64) -> bool {
    static T: std::sync::OnceLock<Vec<(i64, i64)>> = std::sync::OnceLock::new();
    let runs = T.get_or_init(|| {
        let text = include_str!("../../analysis/ps4-0133/investment/item_actions.tsv");
        text.lines().filter(|l| !l.starts_with('#')).skip(1).map(|l| {
            let (a, b) = l.split_once('\t').expect("first, last");
            (a.parse().expect("first"), b.parse().expect("last"))
        }).collect()
    });
    runs.iter().any(|&(a, b)| (a..=b).contains(&index))
}

fn row(index: usize) -> Result<&'static gear::Item, String> {
    gear::items().get(index).ok_or_else(|| format!("no item {index}"))
}

/// Sections whose items are held once ("Can only hold one at a time"): ships, vehicles, emblems, shaders, emotes, horns.
const COLLECTIONS: [u8; 6] = [12, 13, 25, 27, 28, 30];
/// Items that stand for something else to be given (a package's contents, a bounty's rewards): one entry, never kept.
const TEMPORARY: u8 = 19;

/// Take `quantity` of an item from where the client counts it (0026d6e0): its own section, of the account's list or the
/// character's. An item that is worn is not money.
fn take(a: &mut Account, k: usize, index: usize, quantity: i32) -> Result<(), String> {
    let row = row(index)?;
    let list = inventory::bucket(row.bucket).ok_or_else(|| format!("item {index} is kept nowhere"))?.list;
    // (an account section's items can be with the account's or with a character's: inventory::account_entries)
    let mut held: Vec<&mut Vec<Item>> = match list {
        List::Character => vec![&mut a.characters[k].items],
        List::Account => std::iter::once(&mut a.vault).chain(a.characters.iter_mut().map(|c| &mut c.items)).collect(),
    };
    let is = |i: &Item| i.hash == row.hash && !i.equipped;
    let have: i64 = held.iter().flat_map(|l| l.iter()).filter(|i| is(i)).map(|i| i.quantity.max(0) as i64).sum();
    if have < quantity as i64 {
        return Err(format!("{have} of item {index} there, {quantity} asked"));
    }
    let mut left = quantity;
    for items in &mut held {
        items.retain_mut(|i| {
            if left == 0 || !is(i) {
                return true;
            }
            let some = i.quantity.clamp(0, left);
            i.quantity -= some;
            left -= some;
            i.quantity > 0
        });
    }
    Ok(())
}

/// Give a stack, as many units as fit. Returns how many did.
fn add(a: &mut Account, k: usize, offset: i64, hash: u32, quantity: i32) -> i32 {
    let account = gear::by_hash(hash).and_then(|r| inventory::bucket(r.bucket)).is_some_and(|b| b.list == List::Account);
    let mut items = std::mem::take(if account { &mut a.vault } else { &mut a.characters[k].items });
    let fit = inventory::add_stack(&mut items, || crate::account::new_item(a, offset, hash), hash, quantity);
    *(if account { &mut a.vault } else { &mut a.characters[k].items }) = items;
    fit
}

/// What an item's action does when it is used (item_uses.tsv; 0026ebf0).
#[derive(Clone, Debug, PartialEq)]
struct Use {
    seconds: i64,
    /// the character's timer it sets to now + seconds: how long the effect lasts, and how long until the next use
    timer: Option<usize>,
    /// the item it gives
    gives: Option<usize>,
    used_up: bool,
    /// the whole stack at once
    all: bool,
    /// performed when the item is received: the item itself is never kept
    by_itself: bool,
    /// an engram: gear comes out
    decodes: bool,
    takes: Vec<(usize, i32)>,
}

fn quantities(list: &str) -> Vec<(usize, i32)> {
    list.split(',').filter(|p| !p.is_empty()).map(|p| {
        let (item, quantity) = p.split_once(':').expect("item:quantity");
        (item.parse().expect("item"), quantity.parse().expect("quantity"))
    }).collect()
}

fn use_of(index: usize) -> Option<&'static Use> {
    static T: std::sync::OnceLock<std::collections::HashMap<usize, Use>> = std::sync::OnceLock::new();
    T.get_or_init(|| {
        let text = include_str!("../../analysis/ps4-0133/investment/item_uses.tsv");
        text.lines().filter(|l| !l.starts_with('#')).skip(1).map(|l| {
            let c: Vec<&str> = l.split('\t').collect();
            let n = |i: usize| c[i].parse::<i64>().expect("a number");
            let some = |i: usize| usize::try_from(n(i)).ok();
            (n(0) as usize, Use { seconds: n(1), timer: some(2), gives: some(3), used_up: n(4) != 0, all: n(5) != 0, by_itself: n(6) != 0,
                                  decodes: n(7) != 0,
                                  takes: quantities(c[8]) })
        }).collect()
    }).get(&index)
}

/// What a request works with: the account being changed, the character, its unlock state, the id offset and the time.
pub(crate) struct Work<'a> {
    pub a: &'a mut Account,
    pub k: usize,
    pub state: &'a Unlocks,
    pub offset: i64,
    pub now: i64,
}

impl Work<'_> {
    /// Perform an item's action (0026ebf0): what it takes, its timer, what it gives. The item itself is the caller's to remove.
    fn perform(&mut self, index: usize, how: &Use) -> Result<(), String> {
        for &(item, quantity) in &how.takes {
            take(self.a, self.k, item, quantity)?;
        }
        if let Some(t) = how.timer {
            let timers = &mut self.a.characters[self.k].timers;
            let left = timers.get(&t).copied().unwrap_or(0) - self.now;
            if left > 0 {
                return Err(format!("item {index} again in {left} s"));
            }
            timers.insert(t, self.now + how.seconds);
        }
        if how.decodes {
            return self.decode(index);
        }
        match how.gives {
            Some(item) => self.receive(item, 1, 0, 0),
            None if how.timer.is_some() => Ok(()),
            None => Err(format!("item {index} stands for rewards the backend does not know")),
        }
    }

    /// The gear an engram becomes, in the slot the engram is for.
    fn decode(&mut self, index: usize) -> Result<(), String> {
        let row = row(index)?;
        let level = invest::level(&self.a.characters[self.k]).0 as i32;
        let mut rng = (self.now as u32).wrapping_mul(31).wrapping_add(self.a.items_created as u32);
        let item = crate::drops::decoded(self.a, self.offset, self.k, (row.bucket, row.tier.unwrap_or(0)), level, self.state, &mut rng)?
            .ok_or_else(|| format!("no gear for engram {index}"))?;
        self.keep(item)
    }

    /// Gear for one of `slots`, of a tier, as an engram would give; to Lost Items when there is no room.
    pub(crate) fn gear(&mut self, slots: &[u8], tier: u8) -> Result<(), String> {
        let level = invest::level(&self.a.characters[self.k]).0 as i32;
        let mut rng = (self.now as u32).wrapping_mul(31).wrapping_add(self.a.items_created as u32);
        let slot = slots[self.a.items_created as usize % slots.len()];
        let item = crate::drops::decoded(self.a, self.offset, self.k, (slot, tier), level, self.state, &mut rng)?
            .ok_or_else(|| format!("no gear of tier {tier} for slot {slot}"))?;
        let ch = &mut self.a.characters[self.k];
        if inventory::room(&ch.items, item.hash) < 1 && inventory::lost_items_room(&ch.lost_items) {
            ch.lost_items.push(item);
            return Ok(());
        }
        self.keep(item)
    }

    /// Put an item among the character's; its slot opens with the first item for it, as with a drop (loot::give).
    fn keep(&mut self, item: Item) -> Result<(), String> {
        let ch = &mut self.a.characters[self.k];
        if inventory::room(&ch.items, item.hash) < 1 {
            return Err("no room for it".to_string());
        }
        for f in gear::by_hash(item.hash).map(|r| gear::equip_flags(r).0).unwrap_or_default() {
            ch.flags.insert(f, 2);
        }
        ch.items.push(item);
        Ok(())
    }

    /// The character gets an item (0026c890): kept, or used at once when its action is performed by itself.
    pub(crate) fn receive(&mut self, index: usize, quantity: i32, level: i32, required: i32) -> Result<(), String> {
        let row = row(index)?;
        if let Some(how) = use_of(index).filter(|u| u.by_itself) {
            return (0..quantity).try_for_each(|_| self.perform(index, how));
        }
        if row.bucket == TEMPORARY || inventory::bucket(row.bucket).is_none() {
            return Err(format!("item {index} stands for rewards the backend does not know"));
        }
        self.not_held(row)?;
        if !row.unique {
            let fit = add(self.a, self.k, self.offset, row.hash, quantity);
            return if fit == quantity { Ok(()) } else { Err(format!("room for {fit} of {quantity}")) };
        }
        if inventory::bucket(row.bucket).is_some_and(|b| b.list == List::Account) {
            return Err(format!("item {index} is an instance of the account's: not known where it is kept"));
        }
        let mut item = crate::account::new_item(self.a, self.offset, row.hash);
        gear::make_instance_at(&mut item, self.state, level, required)?;
        self.keep(item)
    }

    /// Refuses a second one of what is held once.
    fn not_held(&self, row: &gear::Item) -> Result<(), String> {
        let mut everywhere = self.a.vault.iter().chain(self.a.characters[self.k].items.iter());
        if COLLECTIONS.contains(&row.bucket) && everywhere.any(|i| i.hash == row.hash) {
            return Err("one at a time, and there is one".to_string());
        }
        Ok(())
    }

    fn buy(&mut self, sale: &Sale) -> Result<&'static gear::Item, String> {
        self.not_held(row(sale.item)?)?;
        for &(index, quantity) in &sale.price {
            take(self.a, self.k, index, quantity)?;
        }
        self.receive(sale.item, sale.quantity, sale.level, sale.required)?;
        row(sale.item)
    }

    /// Use an item of the character's: one of a stack, or an instance.
    fn use_item(&mut self, index: usize, instance: Option<i64>) -> Result<&'static gear::Item, String> {
        let how = use_of(index).ok_or_else(|| format!("item {index}: what using it does is not known"))?;
        let row = row(index)?;
        let mine = |i: &Item| i.hash == row.hash && !i.equipped && instance.is_none_or(|id| i.id == id);
        let items = &mut self.a.characters[self.k].items;
        let at = items.iter().position(mine).ok_or("not an item the character carries")?;
        if how.used_up {
            let stack = &mut items[at];
            stack.quantity -= if how.all { stack.quantity } else { 1 };
            if stack.quantity <= 0 {
                items.remove(at);
            }
        }
        self.perform(index, how)?;
        Ok(row)
    }
}

/// Put on an item the active character carries; what it wore in that slot goes back to the inventory. The client has
/// checked the item's requirements (00269a50); the class and the one exotic weapon and one exotic armour are checked again.
fn put_on(ch: &mut crate::account::Character, instance: i64) -> Result<&'static gear::Item, String> {
    let at = ch.items.iter().position(|i| i.id == instance).ok_or("not an item the character carries")?;
    let row = gear::by_hash(ch.items[at].hash).ok_or("no such item")?;
    let (Some(slot), Some(_)) = (row.slot, row.equipment_row) else { return Err("not an item that is worn".to_string()) };
    let class = ["titan", "hunter", "warlock"].get(invest::creation_class(&ch.creation) as usize).copied();
    if row.class.is_some() && row.class.as_deref() != class {
        return Err(format!("it is a {}'s", row.class.as_deref().unwrap_or("")));
    }
    let worn = |i: &&Item| i.equipped && i.id != instance;
    let exotic = |r: &gear::Item| r.tier == Some(EXOTIC);
    let other = ch.items.iter().filter(worn).filter_map(|i| gear::by_hash(i.hash))
        .find(|r| exotic(r) && r.slot != Some(slot) && kind(r).is_some() && kind(r) == kind(row));
    if let Some(other) = other.filter(|_| exotic(row)) {
        return Err(format!("{} is worn, and is exotic too", other.name.as_deref().unwrap_or("another")));
    }
    for i in &mut ch.items {
        if gear::by_hash(i.hash).is_some_and(|r| r.slot == Some(slot)) {
            i.equipped = i.id == instance;
        }
    }
    Ok(row)
}

/// Take an item off. What a guardian always has (weapons, armour, the subclass, the Ghost) only changes for another.
fn take_off(ch: &mut crate::account::Character, instance: i64) -> Result<&'static gear::Item, String> {
    let item = ch.items.iter_mut().find(|i| i.id == instance && i.equipped).ok_or("not an item the character wears")?;
    let row = gear::by_hash(item.hash).ok_or("no such item")?;
    if kind(row).is_some() || matches!(row.slot, Some(6 | 14)) {
        return Err("a guardian is not without one".to_string());
    }
    item.equipped = false;
    Ok(row)
}

const EXOTIC: u8 = 5;

#[derive(Clone, Copy, Debug, PartialEq)]
enum Kind {
    Weapon,
    Armour,
}

fn kind(row: &gear::Item) -> Option<Kind> {
    match row.slot? {
        2..=4 => Some(Kind::Weapon),
        7..=11 => Some(Kind::Armour),
        _ => None,
    }
}

const GLIMMER: usize = 869;
const LEGENDARY_MARKS: usize = 4548;
const WEAPON_PARTS: usize = 1604;
const ARMOR_MATERIALS: usize = 4556;
const EXOTIC_SHARD: usize = 879;

/// What a dismantled item leaves. The amounts were the server's own, and the client's data has none: these are what D1
/// Reimagined read from a capture of the live game (one to three items of each; uncommon weapons gave 26 to 31 Glimmer).
/// None was captured for an exotic, which gives the one shard it is known for, or for a common item, which gives nothing here.
fn left_over(row: &gear::Item) -> Vec<(usize, i32)> {
    let Some(kind) = kind(row) else { return vec![] };
    let material = if kind == Kind::Weapon { WEAPON_PARTS } else { ARMOR_MATERIALS };
    match (row.tier, kind) {
        (Some(2), Kind::Weapon) => vec![(GLIMMER, 31), (material, 1)],
        (Some(2), Kind::Armour) => vec![(GLIMMER, 25), (material, 1)],
        (Some(3), Kind::Weapon) => vec![(material, 1)],
        (Some(3), Kind::Armour) => vec![(material, 2)],
        (Some(4), Kind::Weapon) => vec![(LEGENDARY_MARKS, 3), (material, 3), (GLIMMER, 88)],
        (Some(4), Kind::Armour) => vec![(LEGENDARY_MARKS, 3), (material, 3)],
        (Some(EXOTIC), _) => vec![(EXOTIC_SHARD, 1)],
        _ => vec![],
    }
}

fn dismantled(a: &mut Account, k: usize, offset: i64, instance: i64, index: i64) -> Result<&'static gear::Item, String> {
    let items = &mut a.characters[k].items;
    let at = items.iter().position(|i| i.id == instance).ok_or("not an item the character carries")?;
    let row = gear::by_hash(items[at].hash).ok_or("no such item")?;
    if row.index != index || !can_dismantle(index) {
        return Err(format!("item {} is not one to dismantle (asked for {index})", row.index));
    }
    if items[at].equipped {
        return Err("it is worn".to_string());
    }
    if items[at].marks & 1 != 0 {
        return Err("it is locked".to_string());
    }
    items.remove(at);
    for (item, quantity) in left_over(row) {
        add(a, k, offset, self::row(item)?.hash, quantity);  // (what does not fit is lost)
    }
    Ok(row)
}

/// Do what a request asks for: all of it, or nothing.
pub fn answer(id: u16, body: &invest::Value) -> Result<String, String> {
    let member = |v: &invest::Value, i: usize| if let invest::Value::Struct(f) = v { f.get(i).cloned().flatten() } else { None };
    let int = |i: usize| member(body, i).map(|v| v.int()).ok_or("a request without its fields");
    // (its instance, its row)
    let item = || -> Result<(Option<i64>, i64), String> {
        let what = member(body, 0).ok_or("a request without its item")?;
        let part = |i: usize| member(&what, i).map(|v| v.int()).ok_or("a request without its item");
        Ok((if part(0)? != 0 { Some(part(1)?) } else { None }, part(2)?))
    };
    let named = |r: &gear::Item| format!("{} ({})", r.name.as_deref().unwrap_or("an item"), r.hash);
    let said = crate::loot::with_active(|a, k, state, offset| {
        let mut work = a.clone();
        let mut on = Work { a: &mut work, k, state, offset, now: invest::server_time() };
        let said = match id {
            BUY => {
                let (vendor, n) = (int(0)?, int(1)?);
                let sale = sale(vendor, n).ok_or_else(|| format!("vendor {vendor} has no sale {n}"))?;
                let row = on.buy(sale).map_err(|e| format!("vendor {vendor} sale {n}: {e}"))?;
                quests::reclaimed(&mut on.a.characters[k], sale.item);
                format!("bought {} x{} of vendor {vendor} (sale {n}) for {:?}", named(row), sale.quantity, sale.price)
            }
            quests::ANSWER => {
                let (vendor, conversation, reply) = (int(0)?, int(1)?, int(2)?);
                quests::answer(&mut on, vendor, conversation, reply)?
            }
            MARK => {
                let (Some(instance), _) = item()? else { return Err("a stack cannot be marked".to_string()) };
                let marks = int(1)?;
                let of = on.a.characters[k].items.iter_mut().chain(&mut on.a.vault).find(|i| i.id == instance).ok_or("no such item")?;
                of.marks = u8::try_from(marks & 3).expect("two bits");
                format!("item {instance}: marks {marks}")
            }
            EQUIP => {
                let row = put_on(&mut on.a.characters[k], int(0)?)?;
                quests::count(&mut on, &quests::Event::Equipped(row.index as usize));
                format!("wears {}", named(row))
            }
            UNEQUIP => format!("took off {}", named(take_off(&mut on.a.characters[k], int(0)?)?)),
            ACTION => {
                let (instance, index) = item()?;
                let of_quest = instance.and_then(|id| quests::act(&mut on, id));
                match instance {
                    _ if of_quest.is_some() => of_quest.expect("an answer")?,
                    Some(id) if can_dismantle(index) => {
                        let row = dismantled(on.a, k, offset, id, index)?;
                        quests::count(&mut on, &quests::Event::Dismantled(row.index as usize));
                        format!("dismantled {}", named(row))
                    }
                    _ => format!("used {}", named(on.use_item(usize::try_from(index).map_err(|_| "no item")?, instance)?)),
                }
            }
            _ => return Err(format!("no such request {id:#x}")),
        };
        quests::settle(&mut on);
        *a = work;
        Ok(said)
    })?;
    invest::mark_profile_dirty();
    Ok(said)
}

#[cfg(test)]
mod tests {
    use super::*;
    use invest::Value::{Int, Struct};

    fn hash(index: usize) -> u32 {
        gear::items()[index].hash
    }
    /// A new character that carries `items` (index, quantity) with an account that has `glimmer`.
    fn player<R>(name: &str, items: &[(usize, i32)], glimmer: i32, f: impl FnOnce() -> R) -> R {
        let _store = crate::account::test_store();
        crate::account::as_player(name, || {
            invest::new_character(String::new());
            assert!(invest::select_character(crate::account::characters()[0].id));
            let offset = crate::account::id_offset();
            crate::account::with(|a| {
                add(a, 0, offset, hash(GLIMMER), glimmer);
                for &(i, n) in items {
                    let mut item = crate::account::new_item(a, offset, hash(i));
                    item.quantity = n;
                    a.characters[0].items.push(item);
                }
            });
            invest::take_profile_dirty();
            f()
        }).unwrap()
    }
    fn have(index: usize) -> i32 {
        crate::account::read(|a| a.vault.iter().chain(&a.characters[0].items).filter(|i| i.hash == hash(index)).map(|i| i.quantity).sum())
    }
    fn buy(vendor: i64, sale: i64) -> Result<String, String> {
        answer(BUY, &Struct(vec![Some(Int(vendor)), Some(Int(sale)), Some(Int(0xB11))]))
    }
    fn reply(vendor: i64, conversation: i64, reply: i64) -> Result<String, String> {
        answer(quests::ANSWER, &Struct(vec![Some(Int(vendor)), Some(Int(conversation)), Some(Int(reply)), Some(Int(-1))]))
    }

    #[test]
    fn a_locked_item_stays() {
        let rifle = gear::items().iter().position(|r| r.slot == Some(2) && r.tier == Some(3)).unwrap();
        player("Ann", &[(rifle, 1)], 0, || {
            let id = crate::account::read(|a| a.characters[0].items.last().unwrap().id);
            let what = || Some(Struct(vec![Some(Int(1)), Some(Int(id)), Some(Int(rifle as i64))]));
            let mark = |m| answer(MARK, &Struct(vec![what(), Some(Int(m))]));
            mark(1).unwrap();
            assert!(answer(ACTION, &Struct(vec![what(), Some(Int(1))])).is_err());
            assert_eq!(have(rifle), 1);
            mark(0).unwrap();
            answer(ACTION, &Struct(vec![what(), Some(Int(1))])).unwrap();
            assert_eq!(have(rifle), 0);
        });
    }

    #[test]
    fn a_quest_is_taken_or_declined_and_reclaimed() {
        let state = || crate::account::read(|a| (a.characters[0].counters.get(&747).copied(), a.characters[0].flags.get(&7597).copied()));
        player("Ann", &[], 0, || {
            assert!(reply(7, 1, 2).is_err());
            assert!(reply(7, 1, 0).unwrap().contains("7822"));  // Complete a Bounty
            assert_eq!((state(), have(7822)), ((Some(100), Some(1)), 1));
            // clicked again before the profile arrived: once
            assert!(reply(7, 1, 0).is_err() && reply(7, 1, 1).is_err());
            assert_eq!((state(), have(7822)), ((Some(100), Some(1)), 1));
        });
        player("Bob", &[], 0, || {
            reply(7, 1, 1).unwrap();
            assert_eq!((state(), have(7822)), ((Some(100), Some(2)), 0));
            // the Abandoned Quest Kiosk's first sale
            buy(34, 0).unwrap();
            assert_eq!((state(), have(7822)), ((Some(100), Some(1)), 1));
        });
    }

    fn id_of(index: usize) -> i64 {
        crate::account::characters()[0].items.iter().find(|i| i.hash == hash(index)).expect("carried").id
    }
    fn worn() -> Vec<u32> {
        crate::account::characters()[0].items.iter().filter(|i| i.equipped).map(|i| i.hash).collect()
    }
    fn first(f: impl Fn(&gear::Item) -> bool) -> usize {
        gear::items().iter().position(|r| r.unique && r.equipment_row.is_some() && f(r)).expect("an item")
    }

    /// The purchase D1 Reimagined saw a PS4 make: the Guardian Outfitter's Command emblem.
    #[test]
    fn an_emblem_costs_its_glimmer_and_is_held_once() {
        player("buyer", &[], 1000, || {
            assert_eq!(sale(6, 23), Some(&Sale { item: 840, level: 0, required: 0, quantity: 1, price: vec![(GLIMMER, 570)] }));
            buy(6, 23).unwrap();
            assert_eq!((have(GLIMMER), have(840)), (430, 1));
            assert!(invest::take_profile_dirty());
            assert!(buy(6, 23).unwrap_err().contains("one at a time"));
            assert!(buy(6, 24).unwrap_err().contains("430 of item 869"), "the other emblem is too dear now");
            assert_eq!((have(GLIMMER), have(840), have(841)), (430, 1, 0));
            assert!(!invest::take_profile_dirty(), "refused: nothing changed");
            assert!(buy(6, 9999).is_err() && buy(-1, 0).is_err());
        });
    }

    #[test]
    fn materials_come_by_the_bundle() {
        player("bundle", &[(LEGENDARY_MARKS, 15)], 0, || {
            buy(16, 36).unwrap();
            assert_eq!((have(LEGENDARY_MARKS), have(1594)), (5, 20));
            assert!(buy(16, 36).is_err());
            assert_eq!((have(LEGENDARY_MARKS), have(1594)), (5, 20), "all or nothing");
        });
    }

    /// The Gunsmith's Duke Mk. 21: the shop shows 22 Attack and "Requires Level 4", from the level it is sold at (4) and
    /// the definition's quality (5).
    #[test]
    fn what_is_bought_is_what_the_shop_showed() {
        player("shooter", &[(870, 200)], 150, || {
            buy(25, 14).unwrap();
            let made = |i: usize| crate::account::characters()[0].items.iter().find(|x| x.hash == hash(i)).unwrap().reported.clone().unwrap();
            assert_eq!((made(2030).item_level, made(2030).quality_level, made(2030).equip_level), (4, 5, 4));
            // sold at level 20 with the level it needs given
            buy(16, 0).unwrap();
            assert_eq!((made(2324).item_level, made(2324).equip_level), (20, 20));
        });
    }

    #[test]
    fn wearing_swaps_and_one_exotic_weapon_is_enough() {
        let rifle = first(|r| r.slot == Some(2) && r.tier == Some(3));
        let (one, two) = (first(|r| r.slot == Some(2) && r.tier == Some(5)), first(|r| r.slot == Some(3) && r.tier == Some(5)));
        player("wearer", &[(rifle, 1), (one, 1), (two, 1)], 0, || {
            let request = |id, index| answer(id, &Struct(vec![Some(Int(id_of(index)))]));
            let bare = worn();
            request(EQUIP, rifle).unwrap();
            assert_eq!(worn().len(), bare.len() + 1);
            request(EQUIP, one).unwrap();
            assert!(worn().contains(&hash(one)) && !worn().contains(&hash(rifle)), "one per slot");
            assert!(request(EQUIP, two).unwrap_err().contains("exotic"));
            request(EQUIP, rifle).unwrap();
            request(EQUIP, two).unwrap();
            assert!(worn().contains(&hash(two)) && worn().contains(&hash(rifle)));
            assert!(request(UNEQUIP, rifle).is_err(), "a weapon only changes for another");
            assert!(answer(EQUIP, &Struct(vec![Some(Int(1))])).is_err());
        });
    }

    #[test]
    fn another_classs_armour_stays_off() {
        let robe = first(|r| r.slot == Some(9) && r.class.as_deref() == Some("warlock"));
        player("titan", &[(robe, 1)], 0, || {
            crate::account::with(|a| a.characters[0].creation = String::new());
            let class = invest::creation_class("");
            let r = answer(EQUIP, &Struct(vec![Some(Int(id_of(robe)))]));
            assert_eq!(r.is_ok(), class == 2, "{r:?}");
        });
    }

    /// The Cryptarch: an engram is the price, and gear of its slot, for the class and near the level, comes out.
    #[test]
    fn an_engram_becomes_gear() {
        let sales = || (0..).map_while(|n| sale(17, n).map(|s| (n, s)));
        let (n, s) = sales().find(|(_, s)| use_of(s.item).is_some_and(|u| u.decodes) && s.price[0].0 != GLIMMER
            && gear::items()[s.item].bucket == 8 && gear::items()[s.item].tier == Some(3)).expect("a decode");
        player("decoder", &[(s.price[0].0, 1)], 0, || {
            let before = crate::account::characters()[0].items.len();
            buy(17, n).unwrap();
            let items = crate::account::characters()[0].items.clone();
            assert_eq!((items.len(), have(s.price[0].0), have(s.item)), (before, 0, 0));
            let got = gear::by_hash(items.last().unwrap().hash).unwrap();
            assert_eq!((got.slot, got.tier), (Some(8), Some(3)), "{:?}", got.name);
            let made = items.last().unwrap().reported.clone().unwrap();
            println!("{:?} item level {} quality {} for level {}", got.name, made.item_level, made.quality_level, made.equip_level);
            assert!(buy(17, n).is_err());
        });
    }

    /// Ammo Synthesis: one is used, its hidden item (717) sets the ten second timer that gives the ammo, and the next has to wait
    /// five minutes. Another kind shares that wait.
    #[test]
    fn a_synthesis_sets_its_timers() {
        player("synth", &[(716, 3), (714, 1), (733, 1)], 0, || {
            let request = |index: i64| answer(ACTION, &Struct(vec![Some(Struct(vec![Some(Int(0)), Some(Int(0)), Some(Int(index))])), Some(Int(0))]));
            let now = invest::server_time();
            request(716).unwrap();
            let timers = crate::account::characters()[0].timers.clone();
            assert_eq!(have(716), 2);
            assert!((299..=302).contains(&(timers[&0] - now)) && (9..=12).contains(&(timers[&2] - now)), "{timers:?}");
            // the game is told of the ten second one, not of the wait
            assert!((0..45).filter(|&t| gear::timer_is_simulated(t)).take(3).eq(1..4) && !gear::timer_is_simulated(0));
            let invest::Value::Array(told) = gear::effects_value(&timers, now) else { panic!() };
            assert_eq!(told[0], Some(Struct(vec![Some(Int(2)), Some(Int(timers[&2]))])));
            assert_eq!(told[1], Some(Struct(vec![Some(Int(-1)), Some(Int(0))])));
            assert!(request(716).unwrap_err().contains("again in"));
            assert!(request(714).unwrap_err().contains("again in"));
            assert_eq!((have(716), have(714), have(717)), (2, 1, 0), "refused: nothing used");
            crate::account::with(|a| a.characters[0].timers.values_mut().for_each(|t| *t -= 301));
            request(714).unwrap();
            assert_eq!(have(714), 0);
            assert!(request(733).unwrap_err().contains("not known") && have(733) == 1, "a use nobody knows keeps the item");
            assert!(request(716 + 1).is_err());
        });
    }

    #[test]
    fn a_dismantled_rifle_leaves_its_parts() {
        let rifle = first(|r| r.slot == Some(2) && r.tier == Some(4) && can_dismantle(r.index));
        player("breaker", &[(rifle, 1)], 0, || {
            let id = id_of(rifle);
            let request = |index: usize| answer(ACTION, &Struct(vec![Some(Struct(vec![Some(Int(1)), Some(Int(id)), Some(Int(index as i64))])), Some(Int(0))]));
            answer(EQUIP, &Struct(vec![Some(Int(id))])).unwrap();
            assert!(request(rifle).unwrap_err().contains("worn"));
            crate::account::with(|a| a.characters[0].items.iter_mut().for_each(|i| i.equipped = false));
            assert!(request(rifle + 1).is_err(), "another item's index");
            request(rifle).unwrap();
            assert_eq!((have(rifle), have(LEGENDARY_MARKS), have(WEAPON_PARTS), have(GLIMMER)), (0, 3, 3, 88));
            assert!(request(rifle).is_err());
        });
    }

    /// Every sale whose item is kept can be bought by someone who has the price and an empty inventory.
    #[test]
    fn every_kept_sale_can_be_made() {
        let state = crate::rewards::unlock_state(&[], 0);
        let mut made = 0;
        let mut refused = std::collections::BTreeMap::new();
        for vendor in 0..124 {
            for n in 0.. {
                let Some(s) = sale(vendor, n) else { break };
                let mut a = Account::default();
                invest::add_character(&mut a, 0, String::new());
                let row = &gear::items()[s.item];
                for &(i, q) in &s.price {
                    // (as many entries as it takes: the price is what is tested, not the room for money)
                    let account = inventory::bucket(gear::items()[i].bucket).is_some_and(|b| b.list == List::Account);
                    let units = if gear::items()[i].unique { q } else { 1 };
                    for _ in 0..units {
                        let mut item = crate::account::new_item(&mut a, 0, hash(i));
                        item.quantity = q / units;
                        if account { &mut a.vault } else { &mut a.characters[0].items }.push(item);
                    }
                }
                match (Work { a: &mut a, k: 0, state: &state, offset: 0, now: 1000 }).buy(s) {
                    Ok(_) => {
                        made += 1;
                        let kept: i32 = a.vault.iter().chain(&a.characters[0].items).filter(|i| i.hash == row.hash).map(|i| i.quantity).sum();
                        assert!(kept >= s.quantity || use_of(s.item).is_some_and(|u| u.by_itself), "vendor {vendor} sale {n}");
                    }
                    Err(e) => *refused.entry((row.bucket, e.split(|c: char| c.is_ascii_digit()).next().unwrap_or("").to_string())).or_insert(0) += 1,
                }
            }
        }
        println!("{made} made; refused, by section: {refused:?}");
        assert!(made > 8450, "{made} made; {refused:?}");
    }
}
