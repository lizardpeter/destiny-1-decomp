//! Player accounts the backend serves: characters and family versions per player.
//!
//! A player is named by their PSN online id, which reaches the backend through the PSN
//! authorization code (d1-native puts `D1NATIVE-<online id>` in it), the access token,
//! the sign-on security token and finally the BAP secure hello (`bap.rs`). Code running for
//! a BAP connection reads the player with [`current`]; everything else uses the first player.
//!
//! Players get a slot in order of first appearance (kept in `<data>/players.json`). Slot 0 is
//! the original single account: `<data>/account.json` and ids 0x4D31_0000_0000_0001 (account)
//! / 0x4D31_0000_0000_0100.. (characters). Slot n > 0 lives in `<data>/accounts/<name>.json`
//! with every id offset by n << 32.
//!
//! A character is stored as the bitstream of its creation request (0x1F5, type 0x80801860:
//! {race/gender/class, appearance, ...}), decoded again whenever its objects are built, with
//! what the server keeps for it: its item instances, its progression records and its unlock
//! flag states. The account keeps its own records, vault items, flag states and grimoire score.
//! Every family the backend serves is built from this storage (invest.rs, gear.rs); nothing is
//! made up per connection.

use crate::progression::Record;
use crate::saved::Saved;
use serde::{Deserialize, Serialize};
use std::{
    cell::RefCell,
    collections::{BTreeMap, HashMap},
    path::PathBuf,
    sync::Mutex,
};
use tracing::{info, warn};

/// An item instance (the server's side of inventory item 0x80801732): the item by its hash (as
/// in Bungie's data and the item table, gear::items), its instance id, stack size, whether it
/// is equipped, its primary stat value (attack or defense; the stat itself is the definition's
/// first) and its own progression record (items with a progression, e.g. weapon xp).
#[derive(Serialize, Deserialize, Clone, Debug, PartialEq)]
pub struct Item {
    pub id: i64,
    pub hash: u32,
    #[serde(default = "one")]
    pub quantity: i32,
    #[serde(default)]
    pub equipped: bool,
    #[serde(default)]
    pub primary: Option<i32>,
    #[serde(default)]
    pub record: Option<Record>,
    /// The instance data besides the above: what Bungie.net reported for an imported item, or
    /// what talent grid instance init made for an item the backend made (gear::make_instance).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub reported: Option<Reported>,
}

/// The instance data of an item: Bungie.net's, as reported, for an imported item; for an item the
/// backend made, its talent grid instance (gear::make_instance) in the same form, with level,
/// quality, stats and perks 0 or empty.
#[derive(Serialize, Deserialize, Clone, Debug, PartialEq, Default)]
pub struct Reported {
    pub item_level: i32,
    pub quality_level: i32,
    /// the character level the item needs to be equipped
    #[serde(default)]
    pub equip_level: i32,
    pub damage_type: i32,
    /// talent grid hash (0 none)
    pub talent_grid: u32,
    /// the grid's nodes in order: (activated, step index, state)
    pub nodes: Vec<(bool, i32, i32)>,
    /// (stat hash, value)
    pub stats: Vec<(u32, i32)>,
    /// the instance's perks: (perk hash, active)
    #[serde(default)]
    pub perks: Vec<(u32, bool)>,
    /// what activating the grid's nodes still costs, for the nodes that cost anything: (node
    /// index, [(material item hash, count)]). From the item's own page (items/<id>.json,
    /// talentNodes[].materialsToUpgrade); empty when the account has no page for the item.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub materials: Vec<(usize, Vec<(u32, i32)>)>,
    /// the instance's roll bytes, kept once the node states above have changed in the game
    /// (gear::grid_request): `stats` then no longer describe the item, so the rolls solved from
    /// them before the change are kept. None: solved from `stats` (item_stats::solve).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub rolls: Option<[u8; 8]>,
    /// the instance's ability slots (instance member 1, grid_slots), kept once the node states
    /// have changed in the game: a slot keeps its place across a change. None: all empty before.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub slots: Option<[[i8; 3]; 5]>,
    /// the grid's material choice (instance +0x4e), for an instance the backend made. None:
    /// found from `materials` (gear::material_choice).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub choice: Option<u8>,
}

fn one() -> i32 {
    1
}

#[derive(Serialize, Deserialize, Clone)]
pub struct Character {
    pub id: i64,
    /// hex of the 0x1F5 request body (without the u16 message id and has_extra bit)
    pub creation: String,
    /// the character's client state (0x8080193C, active character member 7) as the client
    /// last reported it (world server request 0x2BE), hex of its encoding
    #[serde(default)]
    pub client_state: Option<String>,
    /// item instances carried by the character (equipped or in its buckets)
    #[serde(default)]
    pub items: Vec<Item>,
    /// character-scope progression records (0x8080176B; scope 1), e.g. the level
    #[serde(default)]
    pub records: Vec<Record>,
    /// unlock flag states kept for this character (master flag index -> 1 false / 2 true)
    #[serde(default)]
    pub flags: BTreeMap<i32, i64>,
    /// the character's stats as the server last computed them: (stat hash, value), e.g. Light.
    /// Imported characters carry Bungie.net's values; the backend does not compute them yet.
    #[serde(default)]
    pub stats: Vec<(u32, i32)>,
    /// items waiting at the postmaster's Lost Items (bucket 20, inventory.rs): what found its
    /// own section full
    #[serde(default)]
    pub lost_items: Vec<Item>,
    /// items lying in the world for the character (crate::loot), and what has already paid it one
    #[serde(default)]
    pub loot: Vec<crate::loot::Pending>,
    #[serde(default)]
    pub loot_received: Vec<String>,
}

#[derive(Serialize, Deserialize, Default)]
pub struct Account {
    pub characters: Vec<Character>,
    /// account-scope progression records (scope 0), by account slot
    #[serde(default)]
    pub records: Vec<Record>,
    /// items in the vault
    #[serde(default)]
    pub vault: Vec<Item>,
    /// unlock flag states kept for the account (master flag index -> 1 false / 2 true)
    #[serde(default)]
    pub flags: BTreeMap<i32, i64>,
    /// grimoire score (summary 0x80801923 member 1)
    #[serde(default)]
    pub grimoire: i32,
    /// item instances created so far (instance ids are allocated from it: item_id)
    #[serde(default)]
    pub items_created: i64,
    /// last version sent per family type (queuez versions must keep increasing)
    #[serde(default)]
    pub versions: HashMap<u32, i32>,
    /// the account's client state (0x80801716, profile member 5: seen / acknowledged bits,
    /// settings) as the client last reported it (world server request 0x2BD), hex
    #[serde(default)]
    pub client_state: Option<String>,
    /// The character the player is playing: chosen on the character screen (0x1F8) or just
    /// created. Not kept between runs: the client chooses again after every sign-in.
    #[serde(skip)]
    pub active: Option<i64>,
    /// The player's current network session id as reported to Xetrov (request kind 6,
    /// field 43.1, e.g. "FAK_..._000001@orb@<name>@02D100000001"); served to friends in
    /// family 7 so they can join.
    #[serde(default, skip_serializing)]
    pub session_id: Option<String>,
    /// Network compatibility value from the same report (field 43.7; 0x5001 in 01.33), which a
    /// joining friend compares with its own (0x78C210): family 7 slot 1 +0x90.
    #[serde(default, skip_serializing)]
    pub net_version: Option<u64>,
}

struct Store {
    dir: Option<PathBuf>,
    /// online id -> slot
    slots: Vec<String>,
    accounts: HashMap<usize, Account>,
    /// players.json, and each loaded account's file
    players: Option<Saved>,
    files: HashMap<usize, Saved>,
}
impl Store {
    fn empty() -> Store {
        Store { dir: None, slots: Vec::new(), accounts: HashMap::new(), players: None, files: HashMap::new() }
    }
}

static STORE: Mutex<Option<Store>> = Mutex::new(None);

tokio::task_local! {
    /// The player a BAP connection serves (set from its secure hello).
    pub static PLAYER: RefCell<Option<String>>;
}

/// Default online id when nothing names the player (the first slot's name, if any).
const DEFAULT_PLAYER: &str = "";

pub fn init(dir: Option<PathBuf>) {
    if let Some(d) = &dir {
        let _ = std::fs::create_dir_all(d.join("accounts"));
    }
    let mut s = Store { dir, ..Store::empty() };
    if let Some(d) = &s.dir {
        let (file, slots, why) = Saved::open(d.join("players.json"), |b| serde_json::from_slice(b).ok());
        if let Some(why) = why {
            warn!("account: {why}");
        }
        s.slots = slots.unwrap_or_default();
        s.players = Some(file);
    }
    let a = load(&mut s, 0);
    info!("account: {} players known; first account {} characters", s.slots.len(), a.characters.len());
    s.accounts.insert(0, a);
    *STORE.lock().unwrap() = Some(s);
}

/// For tests that use the store: an empty in-memory store, and a guard that keeps other such
/// tests out until it is dropped (the store is one per process and tests run in parallel).
#[cfg(test)]
pub fn test_store() -> std::sync::MutexGuard<'static, ()> {
    static LOCK: Mutex<()> = Mutex::new(());
    let guard = LOCK.lock().unwrap_or_else(|e| e.into_inner());
    init(None);
    guard
}

fn file(s: &Store, slot: usize) -> Option<PathBuf> {
    let d = s.dir.as_ref()?;
    Some(if slot == 0 { d.join("account.json") } else { d.join("accounts").join(format!("{}.json", s.slots[slot])) })
}

fn load(s: &mut Store, slot: usize) -> Account {
    let Some(path) = file(s, slot) else { return Account::default() };
    let (file, account, why) = Saved::open(path, |b| serde_json::from_slice(b).ok());
    if let Some(why) = why {
        warn!("account: {why}");
    }
    s.files.insert(slot, file);
    account.unwrap_or_default()
}

/// The current player's online id ("" when unknown).
pub fn current() -> String {
    if let Some(n) = OVERRIDE.with(|o| o.borrow().clone()) {
        return n;
    }
    PLAYER.try_with(|p| p.borrow().clone()).ok().flatten().unwrap_or_else(|| DEFAULT_PLAYER.to_string())
}

thread_local! {
    static OVERRIDE: RefCell<Option<String>> = const { RefCell::new(None) };
}

/// Run `f` as another player (synchronous code only): e.g. building that player's families
/// for a friend who subscribed to them.
pub fn as_player<R>(name: &str, f: impl FnOnce() -> R) -> R {
    let prev = OVERRIDE.with(|o| o.replace(Some(name.to_string())));
    let r = f();
    OVERRIDE.with(|o| *o.borrow_mut() = prev);
    r
}

/// Name the player of the current BAP connection.
pub fn set_current(name: &str) {
    let _ = PLAYER.try_with(|p| *p.borrow_mut() = Some(name.to_string()));
    let slot = slot_of(name);
    info!("account: connection is player {name:?} (slot {slot})");
}

/// Slot of a player (assigned on first use; "" is slot 0).
pub fn slot_of(name: &str) -> usize {
    let mut g = STORE.lock().unwrap();
    let s = g.get_or_insert_with(Store::empty);
    if name.is_empty() {
        return 0;
    }
    if let Some(i) = s.slots.iter().position(|n| n == name) {
        return i;
    }
    s.slots.push(name.to_string());
    let i = s.slots.len() - 1;
    if let Some(file) = &mut s.players {
        let saved = serde_json::to_vec_pretty(&s.slots).map_err(std::io::Error::from).and_then(|b| file.save(b, true));
        if let Err(e) = saved {
            warn!("account: cannot save the players: {e}");
        }
    }
    info!("account: new player {name:?} -> slot {i}");
    i
}

/// Every player the backend knows (slot order).
pub fn players() -> Vec<String> {
    let g = STORE.lock().unwrap();
    g.as_ref().map(|s| s.slots.clone()).unwrap_or_default()
}

/// Id offset of the current player's slot.
pub fn id_offset() -> i64 {
    (slot_of(&current()) as i64) << 32
}

pub fn with<R>(f: impl FnOnce(&mut Account) -> R) -> R {
    let slot = slot_of(&current());
    let mut g = STORE.lock().unwrap();
    let s = g.get_or_insert_with(Store::empty);
    if !s.accounts.contains_key(&slot) {
        let a = load(s, slot);
        s.accounts.insert(slot, a);
    }
    let r = f(s.accounts.get_mut(&slot).unwrap());
    if let Some(file) = s.files.get_mut(&slot) {
        let saved = serde_json::to_vec_pretty(&s.accounts[&slot]).map_err(std::io::Error::from).and_then(|b| file.save(b, false));
        if let Err(e) = saved {
            warn!("account: cannot save slot {slot} yet: {e}");
        }
    }
    r
}

pub fn characters() -> Vec<Character> {
    with(|a| a.characters.clone())
}

/// Next queuez version for a family (baselines start at 1).
pub fn next_version(family: u32) -> i32 {
    with(|a| {
        let v = a.versions.entry(family).or_insert(0);
        *v += 1;
        *v
    })
}

/// First item instance id of slot 0; ids of slot n are offset by n << 32 like every other id.
pub const FIRST_ITEM_ID: i64 = 0x4D31_0000_1000_0000;

/// A new item instance on an account whose ids are offset by `offset` (id_offset(), read
/// before `with` takes the store), not yet placed anywhere.
pub fn new_item(a: &mut Account, offset: i64, hash: u32) -> Item {
    let id = FIRST_ITEM_ID + offset + a.items_created;
    a.items_created += 1;
    Item { id, hash, quantity: 1, equipped: false, primary: None, record: None, reported: None }
}

/// Replace a player's stored account (`d1-backend import-bungie`); the family versions sent so far
/// are kept, so a client that reconnects sees them increase.
pub fn replace(name: &str, mut account: Account) {
    as_player(name, || {
        with(|a| {
            account.versions = std::mem::take(&mut a.versions);
            *a = account;
        })
    })
}
