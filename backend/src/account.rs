//! Player accounts the backend serves: characters and family versions per player.
//!
//! The native client puts its online id in the sign-on request's access token. The
//! response carries it on to the BAP hello (`bap.rs`). Both the primary connection and
//! the activity host bind to the player's slot. Commands without --player use slot zero.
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
    collections::{BTreeMap, HashMap, HashSet},
    fs, io,
    path::PathBuf,
    sync::{Arc, Mutex},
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
    /// How far each goal of a quest's step or a bounty is (crate::quests).
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub progress: Vec<i32>,
    /// What the player set on it: 1 locked, 2 tracked (request 0x196).
    #[serde(default, skip_serializing_if = "is_zero")]
    pub marks: u8,
}

fn is_zero(n: &u8) -> bool {
    *n == 0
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
    /// The stats Bungie.net reported for an imported character: (stat hash, value), e.g. Light. What the game is given is
    /// worked out from the worn items (item_stats::character_stats); a test holds it to these.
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
    /// Until when (server time, seconds) each timer of a used item runs: its effect, or the wait before the next (crate::trade).
    #[serde(default)]
    pub timers: std::collections::BTreeMap<usize, i64>,
    /// unlock counters kept for this character (index -> value), e.g. the step each quest is at (crate::quests)
    #[serde(default)]
    pub counters: BTreeMap<i32, i32>,
}

#[derive(Serialize, Deserialize, Clone, Default)]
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
    /// A profile change waiting for this player's primary connection.
    #[serde(skip)]
    pub profile_dirty: bool,
    /// Character, activity and completion, shared by this player's host and primary connections.
    #[serde(skip)]
    pub activity: Option<(i64, i32, bool)>,
    /// The player's current network session id as reported to Xetrov (request kind 6,
    /// field 43.1, e.g. "FAK_..._000001@orb@<name>@02D100000001"); served to friends in
    /// family 7 so they can join.
    #[serde(skip)]
    pub session_id: Option<String>,
    /// Network compatibility value from the same report (field 43.7; 0x5001 in 01.33), which a
    /// joining friend compares with its own (0x78C210): family 7 slot 1 +0x90.
    #[serde(skip)]
    pub net_version: Option<u64>,
}

#[derive(Default)]
struct Stored {
    account: Account,
    file: Option<Saved>,
}

type SharedAccount = Arc<Mutex<Stored>>;

#[derive(Default)]
struct Store {
    dir: Option<PathBuf>,
    /// The order in players.json determines the high bits of every new id.
    slots: Vec<String>,
    players: Option<Saved>,
    accounts: HashMap<usize, SharedAccount>,
    /// Held until the backend or account command exits. OS locks end even on an abrupt exit.
    _lock: Option<fs::File>,
}

fn open<T: serde::de::DeserializeOwned + Default>(path: PathBuf) -> io::Result<(Saved, T)> {
    let (file, value, reason) = Saved::open(path, |b| serde_json::from_slice(b).ok());
    if let Some(reason) = reason {
        if !file.is_writable() {
            return Err(io::Error::other(reason));
        }
        warn!("account: {reason}");
    }
    Ok((file, value.unwrap_or_default()))
}

fn save(file: &mut Saved, value: &(impl Serialize + ?Sized), now: bool) -> io::Result<()> {
    if let Some(e) = file.save(serde_json::to_vec_pretty(value)?, now)? {
        // The primary is committed. Retrying a command like new-character would apply it twice.
        warn!("account: saved the primary, but its backup failed: {e}");
    }
    Ok(())
}

fn check_name(name: &str) -> io::Result<()> {
    // The online id is also a file stem. Keep the same data directory portable to Windows.
    let upper = name.to_ascii_uppercase();
    let device = matches!(upper.as_str(), "CON" | "PRN" | "AUX" | "NUL")
        || matches!(upper.as_bytes(), [b'C', b'O', b'M', b'1'..=b'9'] | [b'L', b'P', b'T', b'1'..=b'9']);
    if !crate::invitations::is_player_name(name) || device {
        return Err(io::Error::new(io::ErrorKind::InvalidInput, format!("invalid player name {name:?}")));
    }
    Ok(())
}

impl Store {
    fn open(dir: Option<PathBuf>) -> io::Result<Self> {
        let mut s = Self::default();
        if let Some(dir) = dir {
            fs::create_dir_all(dir.join("accounts"))?;
            let lock = fs::File::options().create(true).truncate(false).read(true).write(true).open(dir.join(".account.lock"))?;
            lock.try_lock().map_err(|e| io::Error::other(format!("cannot lock {} (is another backend running?): {e}", dir.display())))?;
            s._lock = Some(lock);

            let (file, slots) = open::<Vec<String>>(dir.join("players.json"))?;
            let mut names = HashSet::new();
            for name in &slots {
                check_name(name)?;
                if !names.insert(name.to_ascii_lowercase()) {
                    return Err(io::Error::other(format!("players.json contains duplicate player {name:?}")));
                }
            }
            // Missing players.json is normal for a legacy single account. With secondary
            // saves it could reassign a used slot, even after restoring an older backup.
            let known: HashSet<_> = slots.iter().skip(1).map(String::as_str).collect();
            for entry in fs::read_dir(dir.join("accounts"))? {
                let path = entry?.path();
                let Some(file) = path.file_name().and_then(|n| n.to_str()) else { continue };
                let Some(name) = file.strip_suffix(".json").or_else(|| file.strip_suffix(".json.bak")) else { continue };
                if !known.contains(name) {
                    return Err(io::Error::other(format!("{} has no matching slot; restore players.json before continuing", path.display())));
                }
            }
            s.slots = slots;
            s.players = Some(file);
            s.dir = Some(dir);
        }
        let first = s.load(0, "")?;
        s.accounts.insert(0, first);
        Ok(s)
    }

    fn load(&self, slot: usize, name: &str) -> io::Result<SharedAccount> {
        if let Some(stored) = self.accounts.get(&slot) {
            return Ok(stored.clone());
        }
        let stored = if let Some(dir) = &self.dir {
            let path = if slot == 0 { dir.join("account.json") } else { dir.join("accounts").join(format!("{name}.json")) };
            let (file, account) = open(path)?;
            Stored { account, file: Some(file) }
        } else {
            Stored::default()
        };
        Ok(Arc::new(Mutex::new(stored)))
    }

    /// An empty name means the first account for a local command. It is never a registry entry.
    fn slot(&self, name: &str) -> io::Result<usize> {
        if name.is_empty() {
            return Ok(0);
        }
        check_name(name)?;
        if let Some(slot) = self.slots.iter().position(|n| n.eq_ignore_ascii_case(name)) {
            if self.slots[slot] != name {
                return Err(io::Error::new(io::ErrorKind::InvalidInput, format!("player {name:?} conflicts with {:?}", self.slots[slot])));
            }
            return Ok(slot);
        }
        Ok(self.slots.len())
    }

    /// Release the last slot only if the registry can also be rolled back on disk.
    fn release_last_name(&mut self) -> io::Result<()> {
        if let Some(file) = &mut self.players {
            save(file, &self.slots[..self.slots.len() - 1], true)?;
        }
        self.slots.pop();
        Ok(())
    }

    fn add_name(&mut self, name: &str) -> io::Result<()> {
        self.slots.push(name.to_owned());
        if let Some(file) = &mut self.players {
            if let Err(e) = save(file, &self.slots, true) {
                self.slots.pop();
                return Err(e);
            }
        }
        Ok(())
    }
}

static STORE: Mutex<Option<Store>> = Mutex::new(None);

pub struct Player {
    name: String,
    slot: usize,
    stored: SharedAccount,
}

tokio::task_local! {
    /// Both connections for one player use the same slot. The binding follows the task
    /// across threads and a temporary friend's binding ends even if its callback unwinds.
    pub static PLAYER: RefCell<Option<Player>>;
}

pub fn init(dir: Option<PathBuf>) -> io::Result<()> {
    let s = Store::open(dir)?;
    info!("account: {} players known; first account {} characters", s.slots.len(), s.accounts[&0].lock().unwrap().account.characters.len());
    *STORE.lock().unwrap() = Some(s);
    Ok(())
}

/// The name the player of this PC goes by. The first account is theirs: when they take another name, it goes with them
/// (players are told apart by name only, so it began an empty account before: B0381). A name another player of
/// this backend has stays that player's.
pub fn set_owner(name: &str) -> io::Result<()> {
    check_name(name)?;
    let mut guard = STORE.lock().unwrap();
    let s = guard.as_mut().expect("account store initialized");
    if s.slots.is_empty() {
        return s.add_name(name);
    }
    if s.slots[0] == name || s.slots.iter().skip(1).any(|n| n.eq_ignore_ascii_case(name)) {
        return Ok(());
    }
    let before = std::mem::replace(&mut s.slots[0], name.to_owned());
    if let Some(file) = &mut s.players {
        if let Err(e) = save(file, &s.slots, true) {
            s.slots[0] = before;
            return Err(e);
        }
    }
    info!("account: the first player goes by {name:?} now (was {before:?})");
    Ok(())
}

/// Retry from the latest state even after a disconnect. Release the registry
/// before touching account files. A player who is busy can wait for the next pass.
fn retry_pending() {
    fn retry(file: &mut Saved, value: &impl Serialize) {
        match file.retry(|| Ok(serde_json::to_vec_pretty(value)?)) {
            Err(e) => warn!("account: cannot save yet: {e}"),
            Ok(Some(e)) => warn!("account: cannot refresh backup yet: {e}"),
            Ok(None) => {}
        }
    }
    let accounts: Vec<_> = {
        let mut g = STORE.lock().unwrap();
        let Some(s) = g.as_mut() else { return };
        if let Some(file) = &mut s.players {
            retry(file, &s.slots);
        }
        s.accounts.values().cloned().collect()
    };
    for stored in accounts {
        if let Ok(mut guard) = stored.try_lock() {
            let Stored { file, account } = &mut *guard;
            if let Some(file) = file {
                retry(file, account);
            }
        }
    }
}

pub async fn retry_saves() {
    loop {
        tokio::time::sleep(std::time::Duration::from_secs(2)).await;
        if let Err(e) = tokio::task::spawn_blocking(retry_pending).await {
            warn!("account: save retry failed: {e}");
        }
    }
}

/// For tests that use the store: an empty in-memory store, and a guard that keeps other such
/// tests out until it is dropped (the store is one per process and tests run in parallel).
#[cfg(test)]
pub fn test_store() -> std::sync::MutexGuard<'static, ()> {
    static LOCK: Mutex<()> = Mutex::new(());
    let guard = LOCK.lock().unwrap_or_else(|e| e.into_inner());
    init(None).unwrap();
    guard
}

/// The current player's online id ("" when unknown).
pub fn current() -> String {
    PLAYER.try_with(|p| p.borrow().as_ref().map(|p| p.name.clone())).ok().flatten().unwrap_or_default()
}

/// A connection holds its own account handle. Reading or saving it takes no
/// registry lock. A disk write holds only that player's account lock.
fn current_account() -> SharedAccount {
    PLAYER.try_with(|p| p.borrow().as_ref().map(|p| p.stored.clone())).ok().flatten().unwrap_or_else(|| {
        STORE.lock().unwrap().as_ref().expect("account store initialized").accounts[&0].clone()
    })
}

/// Run synchronous code for another player, e.g. a friend whose family was requested.
pub fn as_player<R>(name: &str, f: impl FnOnce() -> R) -> io::Result<R> {
    Ok(PLAYER.sync_scope(RefCell::new(Some(register(name)?)), f))
}

/// Never carry pending activity-host work from one player to another.
pub fn set_current(name: &str) -> io::Result<()> {
    PLAYER.with(|p| {
        let mut binding = p.borrow_mut();
        if let Some(player) = &*binding {
            if player.name != name {
                return Err(io::Error::new(io::ErrorKind::InvalidInput, "cannot change player on a live connection"));
            }
        } else {
            let player = register(name)?;
            info!("account: connection is player {name:?} (slot {})", player.slot);
            *binding = Some(player);
        }
        Ok(())
    })
}

/// Publish the slot only after loading the account and saving the player's name.
pub fn register(name: &str) -> io::Result<Player> {
    if name.is_empty() {
        return Err(io::Error::new(io::ErrorKind::InvalidInput, "missing online id"));
    }
    let mut g = STORE.lock().unwrap();
    let s = g.as_mut().expect("account store initialized");
    let slot = s.slot(name)?;
    let stored = s.load(slot, name)?;
    if slot == s.slots.len() {
        s.add_name(name)?;
        info!("account: new player {name:?} -> slot {slot}");
    }
    s.accounts.entry(slot).or_insert_with(|| stored.clone());
    Ok(Player { name: name.to_owned(), slot, stored })
}

/// Every player the backend knows (slot order).
pub fn players() -> Vec<String> {
    let g = STORE.lock().unwrap();
    g.as_ref().map(|s| s.slots.clone()).unwrap_or_default()
}

/// Id offset of the current player's slot.
pub fn id_offset() -> i64 {
    let slot = PLAYER.try_with(|p| p.borrow().as_ref().map(|p| p.slot)).ok().flatten().unwrap_or(0);
    (slot as i64) << 32
}

/// Only the offline commands and the starter import use this path. Stage all their changes,
/// including any allocated ids, and publish the result once the whole command has succeeded.
pub fn edit<R>(name: &str, f: impl FnOnce(&mut Account, i64) -> Result<R, String>) -> Result<R, String> {
    let mut g = STORE.lock().unwrap();
    let s = g.as_mut().expect("account store initialized");
    let slot = s.slot(name).map_err(|e| e.to_string())?;
    let handle = s.load(slot, name).map_err(|e| e.to_string())?;
    let mut stored = handle.lock().unwrap();
    let mut staged = stored.account.clone();
    let result = f(&mut staged, (slot as i64) << 32)?;

    // Reserve a new slot first. An interruption may leave an empty slot, but
    // can never leave an account with ids the next player could be issued.
    let new = !name.is_empty() && slot == s.slots.len();
    if new {
        s.add_name(name).map_err(|e| e.to_string())?;
    }
    if let Some(file) = &mut stored.file {
        if let Err(e) = save(file, &staged, true) {
            if new {
                if let Err(rollback) = s.release_last_name() {
                    return Err(format!("{e}. Could not release slot {slot} in players.json: {rollback}"));
                }
            }
            return Err(e.to_string());
        }
    }
    stored.account = staged;
    drop(stored);
    s.accounts.insert(slot, handle);
    Ok(result)
}

pub fn with<R>(f: impl FnOnce(&mut Account) -> R) -> R {
    let stored = current_account();
    let mut guard = stored.lock().unwrap();
    let Stored { file, account } = &mut *guard;
    let r = f(account);
    if let Some(file) = file {
        if let Err(e) = save(file, account, false) {
            if e.kind() != io::ErrorKind::WouldBlock {
                warn!("account: cannot save yet: {e}");
            }
        }
    }
    r
}

/// Only for session state that never goes to disk.
pub fn transient<R>(f: impl FnOnce(&mut Account) -> R) -> R {
    f(&mut current_account().lock().unwrap().account)
}

/// Reading a profile does not write or reserialize it.
pub fn read<R>(f: impl FnOnce(&Account) -> R) -> R {
    transient(|a| f(a))
}

pub fn characters() -> Vec<Character> {
    read(|a| a.characters.clone())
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

/// A new item instance with the player's slot offset, not yet placed anywhere.
pub fn new_item(a: &mut Account, offset: i64, hash: u32) -> Item {
    let id = FIRST_ITEM_ID + offset + a.items_created;
    a.items_created += 1;
    Item { id, hash, quantity: 1, equipped: false, primary: None, record: None, reported: None, progress: vec![], marks: 0 }
}

/// Replace a player's stored account (`d1-backend import-bungie`); the family versions sent so far
/// are kept, so a client that reconnects sees them increase.
pub fn replace(name: &str, mut account: Account) -> Result<(), String> {
    edit(name, |a, _| {
        account.versions = std::mem::take(&mut a.versions);
        *a = account;
        Ok(())
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn connection_keeps_its_own_player_after_nested_subscriptions() {
        let _guard = test_store();
        PLAYER.sync_scope(RefCell::new(None), || {
            set_current("Ann").unwrap();
            set_current("Ann").unwrap();
            assert!(set_current("Anna").is_err());
            assert_eq!(players(), ["Ann"]);
            with(|a| a.grimoire = 7);
            as_player("Anna", || {
                assert_eq!(id_offset(), 1 << 32);
                assert_eq!(read(|a| a.grimoire), 0);
                with(|a| a.grimoire = 8);
                as_player("Ann", || assert_eq!(read(|a| a.grimoire), 7)).unwrap();
                assert_eq!(current(), "Anna");
                assert_eq!(read(|a| a.grimoire), 8);
            }).unwrap();
            assert_eq!(current(), "Ann");
            assert_eq!(id_offset(), 0);
            let friend = crate::invest::account_id_for_slot(1);
            let update = crate::invest::family_baseline(crate::invest::FAMILY_STATUS, friend).unwrap();
            assert_eq!((update.root, update.version), (friend, 1));
            assert!(read(|a| a.versions.is_empty()));
            assert_eq!(read(|a| a.grimoire), 7);
        });
    }

    #[test]
    fn the_first_account_goes_with_its_players_name() {
        let _guard = test_store();
        set_owner("Guardian1").unwrap();
        as_player("Guardian1", || with(|a| a.grimoire = 7)).unwrap();
        as_player("Bob", || with(|a| a.grimoire = 8)).unwrap();
        set_owner("Ann").unwrap();
        assert_eq!(players(), ["Ann", "Bob"]);
        assert_eq!(as_player("Ann", || (id_offset(), read(|a| a.grimoire))).unwrap(), (0, 7));
        // another player's name stays theirs, and so does the first account
        set_owner("Bob").unwrap();
        assert_eq!(players(), ["Ann", "Bob"]);
        assert!(set_owner("a b").is_err());
    }

    #[test]
    fn replacement_preserves_versions_but_drops_session_state() {
        let _guard = test_store();
        as_player("Ann", || {
            assert_eq!(next_version(4), 1);
            transient(|a| {
                a.activity = Some((7, 164, true));
                a.profile_dirty = true;
                a.active = Some(7);
            });
            let saved = read(|a| serde_json::to_value(a).unwrap());
            for key in ["active", "activity", "profile_dirty"] {
                assert!(saved.get(key).is_none());
            }
            replace("Ann", Account::default()).unwrap();
            assert!(read(|a| a.active.is_none() && a.activity.is_none() && !a.profile_dirty));
            assert_eq!(next_version(4), 2);
        }).unwrap();
    }
}
