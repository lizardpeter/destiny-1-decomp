//! File storage for player progress. The game can stop the backend at any moment.
//! Write a sibling file before replacing the primary, keep a second copy and
//! distinguish a missing save from one we cannot read.
//! The standalone tests use only the standard library (`rustc --test --edition 2021 saved.rs`).

use std::{
    fs, io,
    io::Write,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

const COPY_EVERY: Duration = Duration::from_secs(60);
const RETRY_AFTER: Duration = Duration::from_secs(2);

pub struct Saved {
    path: PathBuf,
    /// what the file holds (None: not known to hold anything)
    held: Option<Vec<u8>>,
    /// false: it couldn't be read or recovered, and is left as it is
    writable: bool,
    /// The primary is ahead of its copy. Keep the original deadline across changes.
    copy_pending: bool,
    copy_at: Instant,
    /// After failing to write the primary, when to try again.
    wait: Option<Instant>,
}

fn beside(path: &Path, end: &str) -> PathBuf {
    let mut p = path.as_os_str().to_owned();
    p.push(end);
    p.into()
}

/// Tries again for a third of a second while another program has the file.
fn patiently<T>(mut f: impl FnMut() -> io::Result<T>) -> io::Result<T> {
    let mut pause = 5;
    loop {
        match f() {
            // (5 access denied, 32 sharing violation, 33 lock violation: Windows' numbers)
            Err(e) if cfg!(windows) && pause < 320 && matches!(e.raw_os_error(), Some(5 | 32 | 33)) => {
                std::thread::sleep(Duration::from_millis(pause));
                pause *= 2;
            }
            r => return r,
        }
    }
}

fn read(path: &Path) -> io::Result<Option<Vec<u8>>> {
    match patiently(|| fs::read(path)) {
        Ok(b) => Ok(Some(b)),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(e) => Err(e),
    }
}

fn put(path: &Path, bytes: &[u8], to_disk: bool) -> io::Result<()> {
    let new = beside(path, ".new");
    patiently(|| {
        // An interrupted write can leave a .new behind. Never truncate through a link.
        let mut f = match fs::File::create_new(&new) {
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => {
                fs::remove_file(&new)?;
                fs::File::create_new(&new)?
            }
            r => r?,
        };
        f.write_all(bytes)?;
        if to_disk {
            f.sync_all()?;
        }
        Ok(())
    })
    .and_then(|()| patiently(|| fs::rename(&new, path)))
    .map_err(|e| io::Error::new(e.kind(), format!("cannot write {}: {e}", path.display())))
}

fn keep_damage(path: &Path) -> io::Result<PathBuf> {
    let mut n = 1;
    loop {
        let kept = beside(path, &format!(".damaged{n}"));
        if !kept.try_exists()? {
            patiently(|| fs::rename(path, &kept))?;
            return Ok(kept);
        }
        n += 1;
    }
}

impl Saved {
    /// Contents and an optional warning. Only two absent files mean a fresh start.
    /// If the primary can't be read or repaired, any usable copy is read-only.
    pub fn open<T>(path: PathBuf, parse: impl Fn(&[u8]) -> Option<T>) -> (Saved, Option<T>, Option<String>) {
        let mut s = Saved { path, held: None, writable: true, copy_pending: false, copy_at: Instant::now(), wait: None };
        let name = s.path.display().to_string();
        let copy = beside(&s.path, ".bak");
        let blocked = |mut file: Self, value: Option<T>, reason: String| {
            file.writable = false;
            (file, value, Some(format!("{name} {reason}. NOTHING IS SAVED until the next start")))
        };
        let (missing, mut reason) = match read(&s.path) {
            Ok(None) => (true, "is missing".to_string()),
            Ok(Some(b)) => {
                if let Some(v) = parse(&b) {
                    // The last process may have stopped before its copy was due.
                    s.copy_pending = !matches!(read(&copy), Ok(Some(c)) if c == b);
                    s.held = Some(b);
                    return (s, Some(v), None);
                }
                (false, "is damaged".to_string())
            }
            Err(e) => {
                s.writable = false;
                (false, format!("can't be read ({e})"))
            }
        };
        // Verify the copy *before* moving anything. Without one, moving a damaged
        // primary would make the next start mistake this for a brand new player.
        let bytes = match read(&copy) {
            Ok(None) if missing => return (s, None, None),
            Ok(None) => return blocked(s, None, format!("{reason} and its copy is missing")),
            Ok(Some(b)) => b,
            Err(e) => return blocked(s, None, format!("{reason} and its copy can't be read ({e})")),
        };
        let Some(value) = parse(&bytes) else {
            return blocked(s, None, format!("{reason} and its copy is damaged"));
        };
        if !s.writable {
            return blocked(s, Some(value), format!("{reason}. Only its copy could be read"));
        }
        if !missing {
            match keep_damage(&s.path) {
                Ok(kept) => reason.push_str(&format!(" (kept as {})", kept.display())),
                Err(e) => return blocked(s, Some(value), format!("{reason} and can't be moved ({e}). Its copy is intact")),
            }
        }
        // An interruption after the rename is safe: a missing primary takes this same path.
        if let Err(e) = put(&s.path, &bytes, true) {
            return blocked(s, Some(value), format!("{reason}. Its copy is intact, but restoration failed ({e})"));
        }
        s.held = Some(bytes);
        (s, Some(value), Some(format!("{name} {reason}. Restored from {}", copy.display())))
    }

    pub fn is_writable(&self) -> bool {
        self.writable
    }

    /// Called periodically, even for idle players. Only a failed primary write needs
    /// serialization. A backup uses the committed bytes verbatim, including unknown fields.
    pub fn retry(&mut self, current: impl FnOnce() -> io::Result<Vec<u8>>) -> io::Result<Option<io::Error>> {
        if self.wait.is_some_and(|t| Instant::now() >= t) {
            return self.save(current()?, false);
        }
        Ok(self.copy(false))
    }

    fn copy(&mut self, now: bool) -> Option<io::Error> {
        if !self.copy_pending || (!now && Instant::now() < self.copy_at) {
            return None;
        }
        let bytes = self.held.as_ref().expect("only committed bytes can be pending");
        let error = put(&beside(&self.path, ".bak"), bytes, true).err();
        self.copy_pending = error.is_some();
        self.copy_at = Instant::now() + if self.copy_pending { RETRY_AFTER } else { COPY_EVERY };
        error
    }

    /// Err: the primary wasn't saved. Ok(Some(error)): the primary was committed but
    /// its copy failed. `now` forces both writes to disk even if the contents match,
    /// and the caller rolls back its change if the primary fails.
    pub fn save(&mut self, bytes: Vec<u8>, now: bool) -> io::Result<Option<io::Error>> {
        if !self.is_writable() {
            return Err(io::Error::new(io::ErrorKind::PermissionDenied, format!("{} is read-only", self.path.display())));
        }
        if now || self.held.as_ref() != Some(&bytes) {
            if !now && self.wait.is_some_and(|t| Instant::now() < t) {
                return Err(io::Error::new(io::ErrorKind::WouldBlock, format!("waiting to retry {}", self.path.display())));
            }
            if let Err(e) = put(&self.path, &bytes, now) {
                if !now {
                    self.wait = Some(Instant::now() + RETRY_AFTER);
                }
                return Err(e);
            }
            self.held = Some(bytes);
            self.copy_pending = true;
        }
        self.wait = None; // also if a failed change was rolled back
        Ok(self.copy(now))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn folder(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("d1b-saved-{}-{name}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }
    /// "whole:..." is a good file.
    fn parse(b: &[u8]) -> Option<String> {
        String::from_utf8(b.to_vec()).ok()?.strip_prefix("whole:").and_then(|s| s.strip_suffix(";")).map(str::to_string)
    }

    fn idle(s: &mut Saved) {
        assert!(s.retry(|| panic!("unexpected serialization")).unwrap().is_none());
    }

    #[test]
    fn a_new_file_then_its_contents() {
        let d = folder("new");
        let p = d.join("a.json");
        let (mut s, v, why) = Saved::open(p.clone(), parse);
        assert!(v.is_none() && why.is_none());
        assert!(s.save(b"whole:1;".to_vec(), false).unwrap().is_none());
        assert!(s.save(b"whole:2;".to_vec(), false).unwrap().is_none());
        assert_eq!(fs::read(&p).unwrap(), b"whole:2;");
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:1;", "the copy is made at most once a minute");
        assert!(!d.join("a.json.new").exists());
        idle(&mut s);
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:1;");
        s.copy_at = Instant::now(); // a minute later, even a player who went idle gets a current copy
        idle(&mut s);
        assert!(!s.copy_pending);
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:2;");
        assert_eq!(Saved::open(p, parse).1.unwrap(), "2");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn nothing_changed_writes_nothing_unless_forced() {
        let d = folder("same");
        let p = d.join("a.json");
        let copy = d.join("a.json.bak");
        fs::write(&p, "whole:1;").unwrap();
        fs::write(&copy, "whole:1;").unwrap();
        let (mut s, _, _) = Saved::open(p.clone(), parse);
        fs::remove_file(&p).unwrap();
        fs::remove_file(&copy).unwrap();
        idle(&mut s);
        assert!(s.save(b"whole:1;".to_vec(), false).unwrap().is_none());
        assert!(!p.exists() && !copy.exists());
        assert!(s.save(b"whole:1;".to_vec(), true).unwrap().is_none());
        assert_eq!(fs::read(&p).unwrap(), b"whole:1;");
        assert_eq!(fs::read(&copy).unwrap(), b"whole:1;");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_current_primary_takes_precedence_over_a_stale_or_missing_copy() {
        let d = folder("stale");
        let p = d.join("a.json");
        let copy = d.join("a.json.bak");
        fs::write(&p, "whole:2;").unwrap();
        fs::create_dir(d.join("a.json.new")).unwrap(); // a backup refresh must not rewrite the primary
        for stale in [false, true] {
            if stale {
                fs::write(&copy, "whole:1;").unwrap();
            }
            let (mut s, v, _) = Saved::open(p.clone(), parse);
            assert_eq!(v.unwrap(), "2");
            idle(&mut s);
            assert_eq!(fs::read(&copy).unwrap(), b"whole:2;");
            assert!(!s.copy_pending);
        }
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_damaged_file_is_kept_and_its_copy_used() {
        let d = folder("damaged");
        let p = d.join("a.json");
        let mut s = Saved::open(p.clone(), parse).0;
        assert!(s.save(b"whole:1;".to_vec(), true).unwrap().is_none());
        for damage in [&b""[..], b"whole:1", &[0; 8]] {
            fs::write(&p, damage).unwrap();
            let (mut s, v, why) = Saved::open(p.clone(), parse);
            assert_eq!(v.unwrap(), "1");
            assert!(why.unwrap().contains("damaged"));
            assert_eq!(fs::read(&p).unwrap(), b"whole:1;");
            assert_eq!(Saved::open(p.clone(), parse).1.unwrap(), "1");
            assert!(s.save(b"whole:3;".to_vec(), false).unwrap().is_none());
            assert_eq!(fs::read(&p).unwrap(), b"whole:3;");
            assert!(s.save(b"whole:1;".to_vec(), true).unwrap().is_none());
        }
        assert_eq!(fs::read(d.join("a.json.damaged2")).unwrap(), b"whole:1");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn recovery_can_itself_be_interrupted() {
        let d = folder("recovery");
        let p = d.join("a.json");
        fs::write(&p, "partial").unwrap();
        fs::write(d.join("a.json.bak"), "whole:1;").unwrap();
        let new = d.join("a.json.new");
        fs::create_dir(&new).unwrap(); // can't restore after moving the damaged primary
        let (mut s, v, why) = Saved::open(p.clone(), parse);
        assert_eq!(v.unwrap(), "1");
        assert!(!s.is_writable() && why.unwrap().contains("restoration failed"));
        assert!(s.save(b"whole:2;".to_vec(), true).is_err());
        assert!(!p.exists());
        assert_eq!(fs::read(d.join("a.json.damaged1")).unwrap(), b"partial");
        fs::remove_dir(&new).unwrap();
        fs::write(&new, "whole:uncommitted;").unwrap();
        let (s, v, why) = Saved::open(p.clone(), parse);
        assert!(s.is_writable() && why.unwrap().contains("missing"));
        assert_eq!(v.unwrap(), "1");
        assert_eq!(fs::read(&p).unwrap(), b"whole:1;");
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:1;");
        assert!(!new.exists());
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn damage_without_a_good_copy_stays_visible_across_restarts() {
        let d = folder("nocopy");
        let p = d.join("a.json");
        let copy = d.join("a.json.bak");
        fs::write(&p, "partial").unwrap();
        for _ in 0..2 {
            let (mut s, v, why) = Saved::open(p.clone(), parse);
            assert!(v.is_none() && why.is_some() && !s.is_writable());
            assert!(s.save(b"whole:2;".to_vec(), true).is_err());
            assert_eq!(fs::read(&p).unwrap(), b"partial");
        }
        fs::write(&copy, "partial copy").unwrap();
        assert!(!Saved::open(p.clone(), parse).0.is_writable());
        fs::remove_file(&p).unwrap();
        assert!(!Saved::open(p.clone(), parse).0.is_writable());
        assert_eq!(fs::read(&copy).unwrap(), b"partial copy");
        fs::remove_file(&copy).unwrap();
        fs::create_dir(&copy).unwrap();
        assert!(!Saved::open(p, parse).0.is_writable());
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_file_that_cannot_be_read_is_not_written_over() {
        let d = folder("unreadable");
        let p = d.join("a.json");
        fs::create_dir(&p).unwrap(); // (a folder can't be read as a file on any system)
        let (mut s, v, why) = Saved::open(p.clone(), parse);
        assert!(v.is_none() && why.unwrap().contains("NOTHING IS SAVED"));
        assert_eq!(s.save(b"whole:1;".to_vec(), false).unwrap_err().kind(), io::ErrorKind::PermissionDenied);
        fs::write(d.join("a.json.bak"), "whole:1;").unwrap();
        let (mut s, v, _) = Saved::open(p.clone(), parse);
        assert_eq!(v.unwrap(), "1");
        assert!(!s.is_writable());
        idle(&mut s);
        assert!(s.save(b"whole:2;".to_vec(), true).is_err());
        assert!(p.is_dir() && !d.join("a.json.new").exists());
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:1;");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn only_failed_live_writes_are_retried_with_the_latest_state() {
        let d = folder("retry");
        let p = d.join("a.json");
        let new = d.join("a.json.new");
        let mut s = Saved::open(p.clone(), parse).0;
        fs::create_dir(&new).unwrap();
        assert!(s.save(b"whole:1;".to_vec(), true).is_err());
        assert!(s.wait.is_none()); // a failed registration was rolled back by its caller
        idle(&mut s);
        assert!(s.save(b"whole:2;".to_vec(), false).is_err());
        fs::remove_dir(new).unwrap();
        idle(&mut s); // during backoff
        assert!(!p.exists());
        s.wait = Some(Instant::now());
        assert!(s.retry(|| Ok(b"whole:3;".to_vec())).unwrap().is_none());
        assert_eq!(fs::read(&p).unwrap(), b"whole:3;");
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:3;");
        idle(&mut s);
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn failed_primary_saves_are_reported_until_retried_or_rolled_back() {
        let d = folder("write");
        let p = d.join("a.json");
        let new = d.join("a.json.new");
        let mut s = Saved::open(p.clone(), parse).0;
        assert!(s.save(b"whole:1;".to_vec(), true).unwrap().is_none());
        fs::create_dir(&new).unwrap();
        assert!(s.save(b"whole:2;".to_vec(), false).is_err());
        idle(&mut s);
        assert_eq!(s.save(b"whole:2;".to_vec(), false).unwrap_err().kind(), io::ErrorKind::WouldBlock);
        assert_eq!(fs::read(&p).unwrap(), b"whole:1;");
        s.wait = Some(Instant::now());
        assert!(s.retry(|| Ok(b"whole:1;".to_vec())).unwrap().is_none());
        assert!(s.wait.is_none());
        assert!(s.save(b"whole:2;".to_vec(), false).is_err());
        fs::remove_dir(new).unwrap();
        assert!(s.save(b"whole:2;".to_vec(), true).unwrap().is_none()); // bypass the delay
        assert_eq!(fs::read(&p).unwrap(), b"whole:2;");
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:2;");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_failed_copy_does_not_undo_the_primary_and_is_retried_on_its_own() {
        let d = folder("copy");
        let p = d.join("a.json");
        let copy = d.join("a.json.bak");
        let new = d.join("a.json.bak.new");
        let mut s = Saved::open(p.clone(), parse).0;
        assert!(s.save(b"whole:1;".to_vec(), true).unwrap().is_none());
        fs::create_dir(&new).unwrap();
        let error = s.save(b"whole:2;".to_vec(), true).unwrap().unwrap();
        assert!(error.to_string().contains("a.json.bak"));
        assert_eq!(fs::read(&p).unwrap(), b"whole:2;");
        assert_eq!(fs::read(&copy).unwrap(), b"whole:1;");
        idle(&mut s);
        fs::remove_dir(new).unwrap();
        fs::create_dir(d.join("a.json.new")).unwrap(); // can't rewrite the primary
        s.copy_at = Instant::now();
        idle(&mut s);
        assert_eq!(fs::read(&copy).unwrap(), b"whole:2;");
        assert!(!s.copy_pending);
        fs::remove_dir_all(d).unwrap();
    }

    #[cfg(unix)]
    #[test]
    fn a_stale_temporary_link_cannot_truncate_another_file() {
        let d = folder("link");
        let other = d.join("other.json");
        fs::write(&other, "whole:other;").unwrap();
        fs::hard_link(&other, d.join("a.json.new")).unwrap();
        let mut s = Saved::open(d.join("a.json"), parse).0;
        assert!(s.save(b"whole:1;".to_vec(), true).unwrap().is_none());
        assert_eq!(fs::read(other).unwrap(), b"whole:other;");
        fs::remove_dir_all(d).unwrap();
    }
}
