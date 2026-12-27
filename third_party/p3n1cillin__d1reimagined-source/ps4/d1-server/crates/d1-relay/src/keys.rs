// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//! Tester keys: a JSON file of SHA-256 digests. The file is re-read whenever its content changes
//! (checked by content hash, so a rewrite that keeps the mtime and size is still noticed).

use serde::Deserialize;
use sha2::{Digest, Sha256};
use std::collections::HashSet;
use std::path::PathBuf;
use std::sync::Mutex;
use std::time::{Duration, Instant};

/// Handshakes check the file at most this often; the periodic poll forces a check.
const LOOKUP_THROTTLE: Duration = Duration::from_secs(1);

#[derive(Deserialize)]
struct KeyFile {
    keys: Vec<KeyEntry>,
}

#[derive(Deserialize)]
struct KeyEntry {
    key_sha256: String,
    tester: String,
    // Optional account fields; read loosely so a malformed value can never reject the key.
    #[serde(default)]
    account: Option<serde_json::Value>,
    #[serde(default)]
    name: Option<serde_json::Value>,
    #[serde(default)]
    start: Option<serde_json::Value>,
    /// `public` or `tester`; absent means `tester`. Anything else, null included, skips the record.
    #[serde(default, deserialize_with = "present")]
    tier: Option<serde_json::Value>,
}

/// Some(value) for any present field, null included (a plain `Option` would turn null into None).
fn present<'de, D: serde::Deserializer<'de>>(d: D) -> Result<Option<serde_json::Value>, D::Error> {
    serde_json::Value::deserialize(d).map(Some)
}

/// The tester's game account, passed to their server set (`D1R_NPID`, `D1R_ACCOUNT`, `D1R_START`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Account {
    /// `a` + 12 lowercase hex.
    pub account: String,
    /// `[A-Za-z0-9_-]{3,16}`.
    pub name: String,
    /// `fresh` or `geared`; None for the lab account.
    pub start: Option<String>,
}

/// What a key resolves to.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct KeyHit {
    pub tester: String,
    pub account: Option<Account>,
    /// tier=public: a keyless Our servers player (orbit and together only, one session).
    pub public: bool,
}

pub fn valid_account_id(a: &str) -> bool {
    a.len() == 13
        && a.starts_with('a')
        && a[1..]
            .bytes()
            .all(|c| c.is_ascii_digit() || (b'a'..=b'f').contains(&c))
}

pub fn valid_account_name(n: &str) -> bool {
    (3..=16).contains(&n.len())
        && n.bytes()
            .all(|c| c.is_ascii_alphanumeric() || c == b'_' || c == b'-')
}

/// All three fields valid together, or None. `start` null or absent means the lab account.
fn parse_account(e: &KeyEntry) -> Option<Account> {
    use serde_json::Value;
    let start_present = e.start.as_ref().is_some_and(|v| !v.is_null());
    if e.account.is_none() && e.name.is_none() && !start_present {
        return None;
    }
    let (Some(Value::String(account)), Some(Value::String(name))) = (&e.account, &e.name) else {
        return None;
    };
    if !valid_account_id(account) || !valid_account_name(name) {
        return None;
    }
    let start = match &e.start {
        None | Some(Value::Null) => None,
        Some(Value::String(s)) if s == "fresh" || s == "geared" => Some(s.clone()),
        _ => return None,
    };
    Some(Account {
        account: account.clone(),
        name: name.clone(),
        start,
    })
}

const DEVICE_NAMES: &[&str] = &[
    "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8",
    "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
];

/// Tester ids become directory names: lowercase letters, digits, `.`, `_`, `-` only, and not a
/// Windows device name (with or without an extension).
pub fn valid_tester_id(t: &str) -> bool {
    if t.is_empty() || t.len() > 64 || t.ends_with('.') || t.chars().all(|c| c == '.') {
        return false;
    }
    if !t.chars().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || matches!(c, '.' | '_' | '-')) {
        return false;
    }
    let base = t.split('.').next().unwrap_or("");
    !DEVICE_NAMES.contains(&base)
}

pub fn sha256_hex(key: &str) -> String {
    let d = Sha256::digest(key.as_bytes());
    d.iter().map(|b| format!("{b:02x}")).collect()
}

struct Loaded {
    /// Hash of the last file content seen (good or bad). None after a read failure, so a file that
    /// comes back with the previous content is parsed again.
    content_hash: Option<[u8; 32]>,
    entries: Vec<(String, KeyHit)>, // (hex digest, hit)
    checked: Instant,
    /// Since when the file has been missing or unparseable; None while it is healthy.
    failing_since: Option<Instant>,
    /// Consecutive reload checks that found the file missing or unparseable.
    failures: u64,
    /// The "grace expired" error was already logged for this failure run.
    expiry_logged: bool,
}

pub struct KeyStore {
    path: PathBuf,
    /// How long a missing or unparseable file keeps the last good keys for NEW connections.
    grace: Duration,
    /// Serialises whole refreshes (read + parse + swap) so a stale read cannot overwrite a newer
    /// one. Never held by lookups; they only take `cur`, briefly and never across file IO.
    refresh_gate: Mutex<()>,
    cur: Mutex<Loaded>,
}

/// Default grace before a missing or unparseable keys file stops admitting new connections.
pub const DEFAULT_KEYS_GRACE: Duration = Duration::from_secs(60);

/// `D1R_KEYS_GRACE_SECS`: seconds (0 = fail closed at once); invalid or unset means the default.
fn grace_from_env() -> Duration {
    std::env::var("D1R_KEYS_GRACE_SECS")
        .ok()
        .and_then(|v| v.trim().parse::<u64>().ok())
        .map(Duration::from_secs)
        .unwrap_or(DEFAULT_KEYS_GRACE)
}

fn parse(bytes: &[u8]) -> anyhow::Result<Vec<(String, KeyHit)>> {
    let kf: KeyFile = serde_json::from_slice(bytes)?;
    let mut entries = Vec::new();
    for e in kf.keys {
        if !valid_tester_id(&e.tester) {
            tracing::warn!("keys file: skipping an entry with an invalid tester id");
            continue;
        }
        let public = match &e.tier {
            None => false,
            Some(serde_json::Value::String(t)) if t == "tester" => false,
            Some(serde_json::Value::String(t)) if t == "public" => true,
            _ => {
                tracing::warn!("keys file: skipping an entry with an unknown tier");
                continue;
            }
        };
        let mut account = parse_account(&e);
        // One Guardian name, one account: a name already held by another account (case aside) is refused
        // for this key, which keeps working without the account.
        if let Some(a) = &account {
            let taken = entries.iter().filter_map(|(_, h): &(String, KeyHit)| h.account.as_ref())
                .any(|o| o.name.eq_ignore_ascii_case(&a.name) && o.account != a.account);
            if taken {
                tracing::warn!(tester = %e.tester, "keys file: the Guardian name is already another account's; this key gets no account");
                account = None;
            }
        }
        if account.is_none() && (e.account.is_some() || e.name.is_some() || e.start.is_some()) {
            let any = e.account.is_some()
                || e.name.is_some()
                || e.start.as_ref().is_some_and(|v| !v.is_null());
            if any {
                tracing::warn!(
                    key = %e.key_sha256.chars().take(8).collect::<String>(),
                    "keys file: ignoring malformed or partial account fields for a key"
                );
            }
        }
        entries.push((
            e.key_sha256.to_ascii_lowercase(),
            KeyHit {
                tester: e.tester,
                account,
                public,
            },
        ));
    }
    Ok(entries)
}

impl KeyStore {
    pub fn open(path: PathBuf) -> anyhow::Result<Self> {
        Self::open_with_grace(path, grace_from_env())
    }

    pub fn open_with_grace(path: PathBuf, grace: Duration) -> anyhow::Result<Self> {
        let bytes = std::fs::read(&path)?;
        let entries = parse(&bytes)?;
        Ok(KeyStore {
            path,
            grace,
            refresh_gate: Mutex::new(()),
            cur: Mutex::new(Loaded {
                content_hash: Some(Sha256::digest(&bytes).into()),
                entries,
                checked: Instant::now(),
                failing_since: None,
                failures: 0,
                expiry_logged: false,
            }),
        })
    }

    /// What every key in the file resolves to.
    pub fn hits(&self) -> Vec<KeyHit> {
        self.cur.lock().unwrap().entries.iter().map(|(_, h)| h.clone()).collect()
    }

    /// Consecutive reload checks that found the keys file missing or unparseable (0 = healthy).
    pub fn failures(&self) -> u64 {
        self.cur.lock().unwrap().failures
    }

    /// True while the failure has lasted longer than the grace: new connections get no keys.
    fn closed(&self, cur: &Loaded) -> bool {
        cur.failing_since.is_some_and(|t| t.elapsed() > self.grace)
    }

    /// Re-read when the content changed. The file IO and parse happen outside the lock; only the
    /// swap is under it. A file that cannot be read or parsed keeps the previous keys for
    /// established connections and, after the grace, admits no new ones (one log line per change).
    ///
    /// A handshake lookup (`force == false`) that finds another refresh already running skips its
    /// own and goes on with the current set, so it waits only for the brief `cur` lock. `poll`
    /// (`force == true`) waits its turn.
    fn refresh(&self, force: bool) {
        let _gate = if force {
            self.refresh_gate.lock().unwrap_or_else(|e| e.into_inner())
        } else {
            match self.refresh_gate.try_lock() {
                Ok(g) => g,
                Err(std::sync::TryLockError::Poisoned(e)) => e.into_inner(),
                Err(std::sync::TryLockError::WouldBlock) => return,
            }
        };
        {
            let mut cur = self.cur.lock().unwrap();
            if !force && cur.checked.elapsed() < LOOKUP_THROTTLE {
                return;
            }
            cur.checked = Instant::now();
        }
        let (hash, parsed) = match std::fs::read(&self.path) {
            Ok(bytes) => {
                let h: [u8; 32] = Sha256::digest(&bytes).into();
                let mut cur = self.cur.lock().unwrap();
                if cur.content_hash == Some(h) {
                    // unchanged: a bad file stays a failure, a good one stays healthy
                    if cur.failing_since.is_some() {
                        cur.failures += 1;
                    }
                    self.note_expiry(&mut cur);
                    return;
                }
                drop(cur);
                (Some(h), parse(&bytes))
            }
            Err(e) => (None, Err(anyhow::Error::from(e))),
        };
        let mut cur = self.cur.lock().unwrap();
        cur.content_hash = hash;
        match parsed {
            Ok(entries) => {
                tracing::info!("keys file reloaded: {} entries", entries.len());
                cur.entries = entries;
                if cur.failing_since.take().is_some() {
                    tracing::info!("keys file is readable again");
                }
                cur.failures = 0;
                cur.expiry_logged = false;
            }
            Err(e) => {
                cur.failures += 1;
                if cur.failing_since.is_none() {
                    cur.failing_since = Some(Instant::now());
                    cur.expiry_logged = false;
                    tracing::error!(
                        "keys file missing or unparseable ({e}): keeping the last good keys for {} s, then refusing new connections",
                        self.grace.as_secs()
                    );
                }
            }
        }
        self.note_expiry(&mut cur);
    }

    fn note_expiry(&self, cur: &mut Loaded) {
        if self.closed(cur) && !cur.expiry_logged {
            cur.expiry_logged = true;
            tracing::error!("keys file still unusable after the grace: no new connections are admitted");
        }
    }

    /// Re-check the file now and return every tester that still has a key. During a failure the
    /// last good set is returned, so established connections are not cut off by a bad file.
    pub fn poll(&self) -> HashSet<String> {
        self.refresh(true);
        self.cur
            .lock()
            .unwrap()
            .entries
            .iter()
            .map(|(_, h)| h.tester.clone())
            .collect()
    }

    /// Tester id for a key, or None. A changed file applies to the next handshake.
    pub fn lookup(&self, key: &str) -> Option<String> {
        self.lookup_hit(key).map(|h| h.tester)
    }

    /// Like `lookup`, with the key's account when it has a valid one.
    pub fn lookup_hit(&self, key: &str) -> Option<KeyHit> {
        self.refresh(false);
        let h = sha256_hex(key);
        let cur = self.cur.lock().unwrap();
        if self.closed(&cur) {
            return None; // fail closed for new connections
        }
        let mut found = None;
        for (digest, hit) in &cur.entries {
            // Compare every entry, without early exit on the first differing byte.
            let eq = digest.len() == h.len()
                && digest.bytes().zip(h.bytes()).fold(0u8, |a, (x, y)| a | (x ^ y)) == 0;
            if eq {
                found = Some(hit.clone());
            }
        }
        found
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sha_known_vector() {
        assert_eq!(
            sha256_hex("abc"),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
    }

    #[test]
    fn lookup_and_reload_even_with_same_size() {
        let dir = std::env::temp_dir().join(format!("d1relay-keys-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("keys.json");
        let body = |k: &str, t: &str| {
            format!(r#"{{"keys":[{{"key_sha256":"{}","tester":"{}"}}]}}"#, sha256_hex(k), t)
        };
        std::fs::write(&p, body("k1", "alice")).unwrap();
        let ks = KeyStore::open(p.clone()).unwrap();
        assert_eq!(ks.lookup("k1").as_deref(), Some("alice"));
        assert_eq!(ks.lookup("k2"), None);
        // same length, so only the content differs
        std::fs::write(&p, body("k2", "bobby")).unwrap();
        assert!(ks.poll().contains("bobby"));
        assert_eq!(ks.lookup("k1"), None);
        assert_eq!(ks.lookup("k2").as_deref(), Some("bobby"));
        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn tier_parses_and_unknown_fields_are_tolerated() {
        let body = r#"{"keys":[
            {"key_sha256":"a1","tester":"alice"},
            {"key_sha256":"a2","tester":"bobby","tier":"tester","future":{"x":1}},
            {"key_sha256":"a3","tester":"carol","tier":"public","extra":7},
            {"key_sha256":"a4","tester":"dave","tier":"admin"},
            {"key_sha256":"a5","tester":"erin","tier":5},
            {"key_sha256":"a6","tester":"fred","tier":null}]}"#;
        let v = parse(body.as_bytes()).unwrap();
        let got: Vec<(&str, bool)> = v.iter().map(|(_, h)| (h.tester.as_str(), h.public)).collect();
        assert_eq!(got, [("alice", false), ("bobby", false), ("carol", true)]);
    }

    fn parse_one(extra: &str) -> Option<Account> {
        let body = format!(r#"{{"keys":[{{"key_sha256":"ab","tester":"alice"{extra}}}]}}"#);
        let v = parse(body.as_bytes()).unwrap();
        assert_eq!(v.len(), 1, "the key stays usable");
        assert_eq!(v[0].1.tester, "alice");
        v[0].1.account.clone()
    }

    #[test]
    fn a_guardian_name_belongs_to_one_account() {
        let body = r#"{"keys":[
            {"key_sha256":"a1","tester":"alice","account":"a000000000001","name":"Ghost","start":"fresh"},
            {"key_sha256":"a2","tester":"alice","account":"a000000000001","name":"Ghost","start":"fresh"},
            {"key_sha256":"b1","tester":"bob","account":"a000000000002","name":"gHOST","start":"fresh"}]}"#;
        let v = parse(body.as_bytes()).unwrap();
        assert_eq!(v.len(), 3, "every key stays usable");
        assert!(v[0].1.account.is_some() && v[1].1.account.is_some(), "the same account may hold several keys");
        assert_eq!(v[2].1.account, None, "another account may not take the name");
    }

    #[test]
    fn account_all_fields() {
        let a = parse_one(r#","account":"a8c1925cfb72e","name":"Some_Name-1","start":"geared""#)
            .unwrap();
        assert_eq!(a.account, "a8c1925cfb72e");
        assert_eq!(a.name, "Some_Name-1");
        assert_eq!(a.start.as_deref(), Some("geared"));
        let a = parse_one(r#","account":"a8c1925cfb72e","name":"abc","start":"fresh""#).unwrap();
        assert_eq!(a.start.as_deref(), Some("fresh"));
    }

    #[test]
    fn account_none() {
        assert_eq!(parse_one(""), None);
        assert_eq!(parse_one(r#","start":null"#), None);
    }

    #[test]
    fn account_lab_start_null() {
        let a = parse_one(r#","account":"a00000000d1ab","name":"D1Lab","start":null"#).unwrap();
        assert_eq!(a.start, None);
        let a = parse_one(r#","account":"a00000000d1ab","name":"D1Lab""#).unwrap();
        assert_eq!(a.start, None);
    }

    #[test]
    fn account_partial_or_malformed_ignored() {
        for extra in [
            r#","account":"a8c1925cfb72e""#,
            r#","name":"abc","start":"fresh""#,
            r#","start":"fresh""#,
            r#","account":"a8c1925cfb72e","name":"abc","start":"other""#,
            r#","account":"a8c1925cfb72e","name":"abc","start":5"#,
            r#","account":"A8c1925cfb72e","name":"abc","start":"fresh""#,
            r#","account":"a8c1925cfb72","name":"abc","start":"fresh""#,
            r#","account":"a8c1925cfb72eX","name":"abc","start":"fresh""#,
            r#","account":"a8c1925cfb72g","name":"abc","start":"fresh""#,
            r#","account":"a8c1925cfb72e","name":"ab","start":"fresh""#,
            r#","account":"a8c1925cfb72e","name":"seventeen_chars_x","start":"fresh""#,
            r#","account":"a8c1925cfb72e","name":"bad name","start":"fresh""#,
            r#","account":7,"name":"abc","start":"fresh""#,
            r#","account":null,"name":"abc","start":"fresh""#,
        ] {
            assert_eq!(parse_one(extra), None, "{extra}");
        }
    }

    #[test]
    fn lookup_hit_carries_account() {
        let dir = std::env::temp_dir().join(format!("d1relay-keys-acct-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("keys.json");
        std::fs::write(
            &p,
            format!(
                r#"{{"keys":[{{"key_sha256":"{}","tester":"alice","account":"a8c1925cfb72e","name":"abc","start":"fresh"}},{{"key_sha256":"{}","tester":"bobby"}}]}}"#,
                sha256_hex("k1"),
                sha256_hex("k2")
            ),
        )
        .unwrap();
        let ks = KeyStore::open(p).unwrap();
        assert_eq!(
            ks.lookup_hit("k1").unwrap().account.unwrap().account,
            "a8c1925cfb72e"
        );
        assert_eq!(ks.lookup_hit("k2").unwrap().account, None);
        assert_eq!(ks.lookup("k1").as_deref(), Some("alice"));
        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn tester_ids() {
        assert!(valid_tester_id("tester-01_a.b"));
        assert!(!valid_tester_id(".."));
        assert!(!valid_tester_id("a/b"));
        assert!(!valid_tester_id(""));
        assert!(!valid_tester_id("..."), "all dots");
        assert!(!valid_tester_id("name."), "trailing dot");
        assert!(valid_tester_id("a.b"));
        assert!(!valid_tester_id("Alice"), "uppercase is refused");
    }

    #[test]
    fn device_names_refused() {
        for n in ["con", "prn", "aux", "nul", "com1", "com9", "lpt1", "lpt9", "con.txt", "nul.a.b"] {
            assert!(!valid_tester_id(n), "{n}");
        }
        assert!(valid_tester_id("console"));
        assert!(valid_tester_id("com10"));
    }

    fn key_body(k: &str, t: &str) -> String {
        format!(r#"{{"keys":[{{"key_sha256":"{}","tester":"{}"}}]}}"#, sha256_hex(k), t)
    }

    #[test]
    fn broken_file_keeps_established_then_fails_closed_after_grace() {
        let dir = std::env::temp_dir().join(format!("d1relay-keys-bad-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("keys.json");
        std::fs::write(&p, key_body("k1", "alice")).unwrap();
        let ks = KeyStore::open_with_grace(p.clone(), Duration::from_millis(150)).unwrap();
        std::fs::write(&p, "{ not json").unwrap();
        // inside the grace: old keys still admit, poll keeps established testers
        assert!(ks.poll().contains("alice"));
        assert_eq!(ks.failures(), 1);
        assert_eq!(ks.lookup("k1").as_deref(), Some("alice"));
        std::thread::sleep(Duration::from_millis(250));
        // after the grace: new connections get nothing, established testers are not revoked
        assert!(ks.poll().contains("alice"));
        assert_eq!(ks.lookup("k1"), None);
        assert!(ks.failures() >= 2);
        // recovery
        std::fs::write(&p, key_body("k1", "alice")).unwrap();
        ks.poll();
        assert_eq!(ks.failures(), 0);
        assert_eq!(ks.lookup("k1").as_deref(), Some("alice"));
        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn deleted_file_fails_closed_and_same_content_recovers() {
        let dir = std::env::temp_dir().join(format!("d1relay-keys-del-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("keys.json");
        std::fs::write(&p, key_body("k1", "alice")).unwrap();
        let ks = KeyStore::open_with_grace(p.clone(), Duration::ZERO).unwrap();
        std::fs::remove_file(&p).unwrap();
        ks.poll();
        std::thread::sleep(Duration::from_millis(5));
        assert_eq!(ks.lookup("k1"), None);
        // the very same content coming back must recover
        std::fs::write(&p, key_body("k1", "alice")).unwrap();
        ks.poll();
        assert_eq!(ks.lookup("k1").as_deref(), Some("alice"));
        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn parsed_file_that_drops_a_key_still_revokes() {
        let dir = std::env::temp_dir().join(format!("d1relay-keys-rev-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("keys.json");
        std::fs::write(&p, key_body("k1", "alice")).unwrap();
        let ks = KeyStore::open_with_grace(p.clone(), DEFAULT_KEYS_GRACE).unwrap();
        std::fs::write(&p, r#"{"keys":[]}"#).unwrap();
        assert!(ks.poll().is_empty());
        assert_eq!(ks.lookup("k1"), None);
        let _ = std::fs::remove_dir_all(dir);
    }
}
