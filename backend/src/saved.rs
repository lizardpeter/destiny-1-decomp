//! A file the player's progress is kept in, written so that it is never lost or half there.
//!
//! The game ends its backend with itself, at any moment; Windows can stop with the power; a virus scanner or a
//! cloud folder can hold a file for a moment. So a file is written beside its place and then takes it, a second
//! copy that has reached the disk is kept (at most a minute old), and a file that is there but can't be read is
//! never taken for an empty one and written over.
//! (Only the standard library: `rustc --test --edition 2021 saved.rs` runs its tests.)

use std::{
    fs, io,
    io::Write,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

const COPY_EVERY: Duration = Duration::from_secs(60);

pub struct Saved {
    path: PathBuf,
    /// what the file holds (None: not known to hold anything)
    held: Option<Vec<u8>>,
    /// false: it couldn't be read, and is left as it is
    ours: bool,
    copied: Option<Instant>,
    /// after a failure, when to try again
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
        let mut f = fs::File::create(&new)?;
        f.write_all(bytes)?;
        if to_disk {
            f.sync_all()?;
        }
        Ok(())
    })?;
    patiently(|| fs::rename(&new, path))
}

impl Saved {
    /// The file's contents as `parse` reads them (None: there is no such file, or nothing of it is left), and what
    /// went wrong, for the log.
    pub fn open<T>(path: PathBuf, parse: impl Fn(&[u8]) -> Option<T>) -> (Saved, Option<T>, Option<String>) {
        let mut s = Saved { path, held: None, ours: true, copied: None, wait: None };
        let name = s.path.display().to_string();
        let copy = beside(&s.path, ".bak");
        let from_copy = || read(&copy).ok().flatten().and_then(|b| parse(&b));
        match read(&s.path) {
            Ok(None) => (s, None, None),
            Ok(Some(b)) => {
                if let Some(v) = parse(&b) {
                    s.held = Some(b);
                    return (s, Some(v), None);
                }
                // Kept for whoever may still get something out of it.
                let kept = (1..).map(|n| beside(&s.path, &format!(".damaged{n}"))).find(|p| !p.exists()).unwrap();
                s.ours = patiently(|| fs::rename(&s.path, &kept)).is_ok();
                let v = from_copy();
                let then = if v.is_some() { "its copy is used" } else { "and there is no copy of it" };
                (s, v, Some(format!("{name} is damaged (kept as {}); {then}", kept.display())))
            }
            Err(e) => {
                s.ours = false;
                (s, from_copy(), Some(format!("{name} can't be read ({e}): it is left as it is, and NOTHING IS SAVED until the next start")))
            }
        }
    }

    /// `now`: on the disk when this returns, its copy too (for what rarely changes).
    pub fn save(&mut self, bytes: Vec<u8>, now: bool) -> io::Result<()> {
        if !self.ours || self.held.as_ref() == Some(&bytes) || self.wait.is_some_and(|t| Instant::now() < t) {
            return Ok(());
        }
        if let Err(e) = put(&self.path, &bytes, now) {
            self.wait = Some(Instant::now() + Duration::from_secs(2));
            return Err(e);
        }
        self.wait = None;
        if now || self.copied.is_none_or(|t| t.elapsed() >= COPY_EVERY) {
            // (the copy failing takes nothing from the file itself: tried again at the next change)
            if put(&beside(&self.path, ".bak"), &bytes, true).is_ok() {
                self.copied = Some(Instant::now());
            }
        }
        self.held = Some(bytes);
        Ok(())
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

    #[test]
    fn a_new_file_then_its_contents() {
        let d = folder("new");
        let p = d.join("a.json");
        let (mut s, v, why) = Saved::open(p.clone(), parse);
        assert!(v.is_none() && why.is_none());
        s.save(b"whole:1;".to_vec(), false).unwrap();
        s.save(b"whole:2;".to_vec(), false).unwrap();
        assert_eq!(fs::read(&p).unwrap(), b"whole:2;");
        assert_eq!(fs::read(d.join("a.json.bak")).unwrap(), b"whole:1;", "the copy is made at most once a minute");
        assert!(!d.join("a.json.new").exists());
        assert_eq!(Saved::open(p, parse).1.unwrap(), "2");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn nothing_changed_writes_nothing() {
        let d = folder("same");
        let p = d.join("a.json");
        fs::write(&p, "whole:1;").unwrap();
        let (mut s, _, _) = Saved::open(p.clone(), parse);
        fs::remove_file(&p).unwrap();
        s.save(b"whole:1;".to_vec(), false).unwrap();
        assert!(!p.exists());
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_damaged_file_is_kept_and_its_copy_used() {
        let d = folder("damaged");
        let p = d.join("a.json");
        let mut s = Saved::open(p.clone(), parse).0;
        s.save(b"whole:1;".to_vec(), true).unwrap();
        for damage in [&b""[..], b"whole:1", &[0; 8]] {
            fs::write(&p, damage).unwrap();
            let (mut s, v, why) = Saved::open(p.clone(), parse);
            assert_eq!(v.unwrap(), "1");
            assert!(why.unwrap().contains("damaged"));
            s.save(b"whole:3;".to_vec(), false).unwrap();
            assert_eq!(fs::read(&p).unwrap(), b"whole:3;");
            s.save(b"whole:1;".to_vec(), true).unwrap();
        }
        assert_eq!(fs::read(d.join("a.json.damaged2")).unwrap(), b"whole:1");
        fs::remove_file(d.join("a.json.bak")).unwrap();
        fs::write(&p, "?").unwrap();
        assert!(Saved::open(p, parse).1.is_none());
        assert_eq!(fs::read(d.join("a.json.damaged4")).unwrap(), b"?");
        fs::remove_dir_all(d).unwrap();
    }

    #[test]
    fn a_file_that_cannot_be_read_is_not_written_over() {
        let d = folder("unreadable");
        let p = d.join("a.json");
        fs::create_dir(&p).unwrap(); // (a folder can't be read as a file on any system)
        let (mut s, v, why) = Saved::open(p.clone(), parse);
        assert!(v.is_none() && why.unwrap().contains("NOTHING IS SAVED"));
        s.save(b"whole:1;".to_vec(), false).unwrap();
        assert!(p.is_dir() && !d.join("a.json.new").exists());
        fs::remove_dir_all(d).unwrap();
    }
}
