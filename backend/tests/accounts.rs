//! Run actual account commands. Each invocation starts with no process-local state.
use serde_json::{json, Value};
use std::{fs, path::PathBuf, process::Command};

struct Data(PathBuf);

impl Data {
    fn new(test: &str) -> Self {
        let path = std::env::temp_dir().join(format!("d1-account-{}-{test}", std::process::id()));
        fs::create_dir(&path).unwrap();
        Self(path)
    }

    fn run(&self, args: &[&str], success: bool) {
        let result = Command::new(env!("CARGO_BIN_EXE_d1-backend"))
            .arg("--data-dir")
            .arg(&self.0)
            .args(args)
            .output()
            .unwrap();
        assert_eq!(result.status.code(), Some(if success { 0 } else { 1 }), "{args:?}: {result:?}");
        if !success {
            let stdout = String::from_utf8_lossy(&result.stdout);
            assert!(!stdout.lines().any(|l| l.starts_with("character ") || l.starts_with("item ")), "{stdout}");
            assert!(!result.stderr.is_empty());
        }
    }

    fn create(&self, name: &str, success: bool) {
        self.run(&["new-character", "--race", "0", "--gender", "0", "--class", "0", "--player", name], success);
    }

    fn bytes(&self, file: &str) -> Vec<u8> {
        fs::read(self.0.join(file)).unwrap()
    }

    fn json(&self, file: &str) -> Value {
        serde_json::from_slice(&self.bytes(file)).unwrap()
    }
}

impl Drop for Data {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

#[test]
fn a_failed_command_neither_undresses_the_character_nor_spends_an_id() {
    let d = Data::new("dress");
    d.create("Alpha", true);
    let before = d.bytes("account.json");
    // A bad node fails *after* finding the item it replaces. The equipped subclass must survive.
    d.run(&["dress", "--item", "2455559914", "--node", "9999"], false);
    assert_eq!(d.bytes("account.json"), before);
    assert_eq!(d.bytes("account.json.bak"), before);
    d.run(&["dress", "--item", "2455559914"], true);
    let saved = d.json("account.json");
    assert_eq!(saved["items_created"], 9); // a new character's eight, and the one it took
    assert_eq!(saved["characters"][0]["items"][0]["equipped"], true);
    assert_eq!(d.bytes("account.json"), d.bytes("account.json.bak"));
}

#[test]
fn player_slots_survive_restarts_and_recovery_of_either_file() {
    let d = Data::new("slots");
    d.create("", true); // original single-player directory
    let first = d.json("account.json");
    assert!(first["client_state"].is_string());
    assert_eq!(first, d.json("account.json.bak"));
    d.create("Alpha", true);
    d.create("Beta", true);
    let alpha = d.bytes("account.json");
    let beta = d.json("accounts/Beta.json");
    let a = &first["characters"][0];
    let b = &beta["characters"][0];
    for path in ["/id", "/items/0/id"] {
        assert_eq!(b.pointer(path).unwrap().as_i64().unwrap() - a.pointer(path).unwrap().as_i64().unwrap(), 1 << 32);
    }
    fs::remove_file(d.0.join("players.json")).unwrap();
    fs::write(d.0.join("accounts/Beta.json"), "{").unwrap();
    d.create("Beta", true);
    assert_eq!(d.json("players.json"), json!(["Alpha", "Beta"]));
    assert_eq!(d.bytes("account.json"), alpha);
    assert_eq!(d.bytes("accounts/Beta.json.damaged1"), b"{");
    let recovered = d.json("accounts/Beta.json");
    assert_eq!(&recovered["characters"][0], b);
    assert_eq!(recovered["characters"].as_array().unwrap().len(), 2);
    assert_eq!(recovered, d.json("accounts/Beta.json.bak"));
    // An old registry must not reuse Beta's slot for another player.
    fs::write(d.0.join("players.json"), r#"["Alpha"]"#).unwrap();
    d.create("Gamma", false);
    assert_eq!(d.json("accounts/Beta.json"), recovered);
    assert!(!d.0.join("accounts/Gamma.json").exists());
}

#[test]
fn no_success_when_the_primary_or_registry_cannot_be_written() {
    let d = Data::new("failure");
    let registry = d.0.join("players.json.new");
    fs::create_dir(&registry).unwrap();
    d.create("Alpha", false);
    assert!(!d.0.join("players.json").exists() && !d.0.join("account.json").exists());
    fs::remove_dir(registry).unwrap();
    // A failed first write must not claim an unnamed account, either.
    d.create("", true);
    let block = d.0.join("account.json.new");
    fs::create_dir(&block).unwrap();
    d.create("Beta", false);
    assert_eq!(d.json("players.json"), json!([]));
    assert_eq!(d.json("players.json.bak"), json!([]));
    fs::remove_dir(block).unwrap();
    d.create("Alpha", true);
    let before = d.bytes("account.json");
    fs::create_dir(d.0.join("account.json.new")).unwrap();
    d.create("Alpha", false);
    assert_eq!(d.bytes("account.json"), before);
    assert_eq!(d.bytes("account.json.bak"), before);
    fs::write(d.0.join("account.json"), "{").unwrap();
    fs::write(d.0.join("account.json.bak"), "?").unwrap();
    d.create("Alpha", false);
    assert_eq!(d.bytes("account.json"), b"{");
    assert_eq!(d.bytes("account.json.bak"), b"?");
}

#[test]
fn invalid_names_and_registry_entries_never_select_a_player() {
    let d = Data::new("names");
    d.create("Alpha", true);
    let before = d.bytes("account.json");
    for name in ["alpha", "Beta/One", "B.eta", "too_long_for_a_player", "NUL", "Com1"] {
        d.create(name, false);
    }
    assert_eq!(d.json("players.json"), json!(["Alpha"]));
    for invalid in [r#"[""]"#, r#"["Alpha","alpha"]"#, r#"["Alpha","a/b"]"#] {
        fs::write(d.0.join("players.json"), invalid).unwrap();
        d.create("Beta", false);
        assert_eq!(d.bytes("players.json"), invalid.as_bytes());
    }
    assert_eq!(d.bytes("account.json"), before);
    assert_eq!(fs::read_dir(d.0.join("accounts")).unwrap().count(), 0);
}

#[test]
fn only_one_process_can_write_a_data_directory() {
    let d = Data::new("lock");
    d.create("Alpha", true);
    let before = d.bytes("account.json");
    let lock = fs::File::options().read(true).write(true).open(d.0.join(".account.lock")).unwrap();
    lock.try_lock().unwrap();
    d.create("Alpha", false);
    assert_eq!(d.bytes("account.json"), before);
    drop(lock);
    d.create("Alpha", true);
    assert_eq!(d.json("account.json")["characters"].as_array().unwrap().len(), 2);
}
