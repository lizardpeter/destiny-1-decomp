// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//! Running `d1-oracle` without paying its start-up on every call.
//!
//! Each `d1-oracle` process reads, hashes and loads the client executable before it does anything,
//! about 1.3-2 s; an equip made several calls and waited seconds. [`Command`] has the shape of
//! [`std::process::Command`] for the calls the responder makes, but sends each one to a long-lived
//! `d1-oracle serve` process (which keeps the executable loaded) and reads its answer back. The
//! oracle stays a separate program, as before: this crate still does not link it.
//!
//! A caller that finds every serving process busy starts another; idle ones are kept for the next
//! call. If serving fails at all (an older oracle without `serve`, a broken pipe), the call runs as
//! a one-shot process instead, so the answer is the same either way. `D1_ORACLE_SERVE=0` turns
//! serving off.
//!
//! No call waits forever: a serving process that does not answer within the deadline is killed and
//! the call falls back to a one-shot process, which has the same deadline (`D1_ORACLE_TIMEOUT_S`,
//! default 30, `0` = wait without limit). At most [`MAX_IDLE`] idle servers are kept; a burst of
//! callers leaves no more than that resident afterwards.

use std::ffi::{OsStr, OsString};
use std::io::{BufRead, BufReader, Read, Write};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Output, Stdio};
use std::sync::{mpsc, Mutex};
use std::time::{Duration, Instant};

/// The line that ends each command's output (`d1-oracle`'s `SERVE_END`).
const END: &str = "\u{1}D1-ORACLE-END";

struct Server {
    /// The program and its leading arguments, the pool's key.
    oracle: String,
    child: Child,
    stdin: ChildStdin,
    /// The serving process's stdout, one line at a time, read on a thread so a call can time out
    /// (the thread ends when the child is killed and its pipe closes).
    lines: mpsc::Receiver<std::io::Result<String>>,
}

impl Drop for Server {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

static IDLE: Mutex<Vec<Server>> = Mutex::new(Vec::new());

/// Idle serving processes kept for the next call; a surplus one is dropped (killed). Each holds the
/// loaded client executable, so this bounds the memory a burst of concurrent callers leaves behind.
const MAX_IDLE: usize = 4;

/// How long one oracle call may take (`D1_ORACLE_TIMEOUT_S`; default 30 s, a start-up is 1.3-2 s;
/// `0` disables the limit).
fn deadline() -> Option<Duration> {
    let secs = std::env::var("D1_ORACLE_TIMEOUT_S").ok().and_then(|v| v.trim().parse::<u64>().ok()).unwrap_or(30);
    (secs > 0).then(|| Duration::from_secs(secs))
}

/// Keep `server` for the next call, or drop it (killing the process) when the pool is full.
fn park(server: Server) {
    if let Ok(mut idle) = IDLE.lock() {
        if idle.len() < MAX_IDLE {
            idle.push(server);
        }
    }
}

fn serving() -> bool {
    std::env::var("D1_ORACLE_SERVE").map(|v| v != "0").unwrap_or(true)
}

fn start(program: &str, prefix: &[OsString], key: &str) -> std::io::Result<Server> {
    let mut cmd = std::process::Command::new(program);
    cmd.args(prefix).arg("serve");
    spawn_server(cmd, key)
}

fn spawn_server(mut cmd: std::process::Command, key: &str) -> std::io::Result<Server> {
    cmd.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
    }
    let mut child = cmd.spawn()?;
    let stdin = child.stdin.take().ok_or_else(|| std::io::Error::other("no stdin"))?;
    let mut stdout: BufReader<ChildStdout> =
        BufReader::new(child.stdout.take().ok_or_else(|| std::io::Error::other("no stdout"))?);
    let (tx, lines) = mpsc::channel();
    std::thread::spawn(move || loop {
        let mut line = String::new();
        match stdout.read_line(&mut line) {
            Ok(0) => break,
            Ok(_) => {
                if tx.send(Ok(line)).is_err() {
                    break;
                }
            }
            Err(e) => {
                let _ = tx.send(Err(e));
                break;
            }
        }
    });
    Ok(Server { oracle: key.to_owned(), child, stdin, lines })
}

/// One command's answer from a serving process: its stdout, exit code and error text.
fn ask(server: &mut Server, args: &[String], cwd: &Path, limit: Option<Duration>) -> std::io::Result<(Vec<u8>, i32, String)> {
    let started = Instant::now();
    let req = serde_json::json!({ "args": args, "cwd": cwd.to_string_lossy() });
    writeln!(server.stdin, "{req}")?;
    server.stdin.flush()?;
    let mut out = Vec::new();
    loop {
        let received = match limit {
            Some(limit) => server.lines.recv_timeout(limit.saturating_sub(started.elapsed())).map_err(|e| match e {
                mpsc::RecvTimeoutError::Timeout => {
                    std::io::Error::new(std::io::ErrorKind::TimedOut, "the oracle did not answer in time")
                }
                mpsc::RecvTimeoutError::Disconnected => std::io::Error::other("the oracle stopped"),
            })?,
            None => server.lines.recv().map_err(|_| std::io::Error::other("the oracle stopped"))?,
        };
        let line = received?;
        if let Some(at) = line.find(END) {
            out.extend_from_slice(line[..at].as_bytes());
            let rest = line[at + END.len()..].trim();
            let (code, error) = rest.split_once(' ').unwrap_or((rest, ""));
            return Ok((out, code.parse().unwrap_or(1), error.to_owned()));
        }
        out.extend_from_slice(line.as_bytes());
    }
}

/// [`std::process::Command::output`] with a deadline: the child is killed and `TimedOut` returned
/// if it has not exited in `limit` (`None` waits without limit). Stdin is closed, as `output` does.
fn output_within(mut cmd: std::process::Command, limit: Option<Duration>) -> std::io::Result<Output> {
    let Some(limit) = limit else { return cmd.output() };
    cmd.stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::piped());
    let mut child = cmd.spawn()?;
    fn drain<R: Read + Send + 'static>(r: Option<R>) -> std::thread::JoinHandle<Vec<u8>> {
        std::thread::spawn(move || {
            let mut buf = Vec::new();
            if let Some(mut r) = r {
                let _ = r.read_to_end(&mut buf);
            }
            buf
        })
    }
    let out = drain(child.stdout.take());
    let err = drain(child.stderr.take());
    let started = Instant::now();
    let status = loop {
        if let Some(status) = child.try_wait()? {
            break status;
        }
        if started.elapsed() >= limit {
            let _ = child.kill();
            let _ = child.wait();
            return Err(std::io::Error::new(std::io::ErrorKind::TimedOut, "the oracle did not finish in time"));
        }
        std::thread::sleep(Duration::from_millis(10));
    };
    Ok(Output { status, stdout: out.join().unwrap_or_default(), stderr: err.join().unwrap_or_default() })
}

fn exit_status(code: i32) -> std::process::ExitStatus {
    #[cfg(windows)]
    {
        use std::os::windows::process::ExitStatusExt;
        std::process::ExitStatus::from_raw(code as u32)
    }
    #[cfg(unix)]
    {
        use std::os::unix::process::ExitStatusExt;
        std::process::ExitStatus::from_raw((code & 0xFF) << 8)
    }
}

/// A `d1-oracle` call: build it like a [`std::process::Command`], then [`Command::output`].
pub struct Command {
    oracle: String,
    /// Leading arguments before the command's own (`-I script.py` for a Python tool that serves
    /// the same protocol, e.g. the talent node tool).
    prefix: Vec<OsString>,
    args: Vec<OsString>,
    cwd: Option<PathBuf>,
}

impl Command {
    pub fn new(oracle: impl AsRef<OsStr>) -> Self {
        Self { oracle: oracle.as_ref().to_string_lossy().into_owned(), prefix: Vec::new(), args: Vec::new(), cwd: None }
    }

    /// A program run with leading arguments, served the same way (`program prefix.. serve`).
    pub fn with_prefix<I, S>(program: impl AsRef<OsStr>, prefix: I) -> Self
    where
        I: IntoIterator<Item = S>,
        S: AsRef<OsStr>,
    {
        let mut c = Self::new(program);
        c.prefix = prefix.into_iter().map(|a| a.as_ref().to_owned()).collect();
        c
    }

    fn key(&self) -> String {
        std::iter::once(self.oracle.clone())
            .chain(self.prefix.iter().map(|a| a.to_string_lossy().into_owned()))
            .collect::<Vec<_>>()
            .join("\u{1f}")
    }
    pub fn arg(&mut self, a: impl AsRef<OsStr>) -> &mut Self {
        self.args.push(a.as_ref().to_owned());
        self
    }
    pub fn args<I, S>(&mut self, args: I) -> &mut Self
    where
        I: IntoIterator<Item = S>,
        S: AsRef<OsStr>,
    {
        self.args.extend(args.into_iter().map(|a| a.as_ref().to_owned()));
        self
    }
    pub fn current_dir(&mut self, dir: impl AsRef<Path>) -> &mut Self {
        self.cwd = Some(dir.as_ref().to_owned());
        self
    }

    /// Run it: through a serving process when possible, else as a one-shot process.
    pub fn output(&mut self) -> std::io::Result<Output> {
        let utf8: Option<Vec<String>> = self.args.iter().map(|a| a.to_str().map(str::to_owned)).collect();
        if let (true, Some(args)) = (serving(), utf8) {
            let cwd = match &self.cwd {
                Some(d) => d.clone(),
                None => std::env::current_dir()?,
            };
            if let Some(o) = self.served(&args, &cwd) {
                return Ok(o);
            }
        }
        let mut cmd = std::process::Command::new(&self.oracle);
        cmd.args(&self.prefix).args(&self.args);
        if let Some(d) = &self.cwd {
            cmd.current_dir(d);
        }
        output_within(cmd, deadline())
    }

    fn served(&self, args: &[String], cwd: &Path) -> Option<Output> {
        let key = self.key();
        let taken = {
            let mut idle = IDLE.lock().ok()?;
            idle.iter().position(|s| s.oracle == key).map(|i| idle.swap_remove(i))
        };
        let mut server = match taken {
            Some(s) => s,
            None => start(&self.oracle, &self.prefix, &key).ok()?,
        };
        // A server that errors or times out is dropped here (killed); the caller runs the call one-shot.
        let (stdout, code, error) = ask(&mut server, args, cwd, deadline()).ok()?;
        // An oracle without `serve` fails the request itself; serving it again would fail again.
        if code != 0 && error.contains("unrecognized subcommand 'serve'") {
            return None;
        }
        park(server);
        Some(Output { status: exit_status(code), stdout, stderr: error.into_bytes() })
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn a_command_keeps_its_arguments_in_order() {
        let mut c = super::Command::new("d1-oracle");
        c.args(["object", "--tag"]).arg("0x80801743").current_dir(".");
        assert_eq!(c.args, ["object", "--tag", "0x80801743"]);
        assert_eq!(c.cwd.as_deref(), Some(std::path::Path::new(".")));
    }

    /// A stand-in for a hung oracle: this test binary re-run on this one test with
    /// `D1_FAKE_ORACLE=hang`, which reads nothing, prints nothing and never exits. Without the
    /// variable it does nothing, so a normal run passes it.
    #[test]
    fn fake_oracle_for_the_timeout_tests() {
        if std::env::var("D1_FAKE_ORACLE").is_ok_and(|v| v == "hang") {
            std::thread::sleep(std::time::Duration::from_secs(120));
        }
    }

    fn fake_hung_oracle() -> std::process::Command {
        let mut cmd = std::process::Command::new(std::env::current_exe().unwrap());
        cmd.args(["--exact", "oracle_proc::tests::fake_oracle_for_the_timeout_tests", "--test-threads=1"])
            .env("D1_FAKE_ORACLE", "hang");
        cmd
    }

    #[test]
    fn a_serving_process_that_never_answers_times_out() {
        let mut server = super::spawn_server(fake_hung_oracle(), "fake").expect("spawn the stand-in");
        let started = std::time::Instant::now();
        let r = super::ask(&mut server, &["object".into()], std::path::Path::new("."), Some(std::time::Duration::from_millis(500)));
        let e = r.expect_err("no answer must be an error");
        assert_eq!(e.kind(), std::io::ErrorKind::TimedOut);
        assert!(started.elapsed() < std::time::Duration::from_secs(20), "returned within the deadline, not after the child's sleep");
    }

    #[test]
    fn a_one_shot_process_that_never_exits_times_out_and_is_killed() {
        let started = std::time::Instant::now();
        let e = super::output_within(fake_hung_oracle(), Some(std::time::Duration::from_millis(500))).expect_err("times out");
        assert_eq!(e.kind(), std::io::ErrorKind::TimedOut);
        assert!(started.elapsed() < std::time::Duration::from_secs(20));
    }

    #[test]
    fn a_one_shot_process_that_finishes_returns_its_output() {
        // The stand-in without the variable runs its one test and exits at once.
        let mut cmd = std::process::Command::new(std::env::current_exe().unwrap());
        cmd.args(["--exact", "oracle_proc::tests::fake_oracle_for_the_timeout_tests", "--test-threads=1"]);
        let o = super::output_within(cmd, Some(std::time::Duration::from_secs(60))).expect("finishes");
        assert!(o.status.success());
        assert!(String::from_utf8_lossy(&o.stdout).contains("1 passed"), "{}", String::from_utf8_lossy(&o.stdout));
    }

    #[test]
    fn the_idle_pool_is_capped() {
        // Park more servers than the cap, then check no more than the cap stays.
        for n in 0..super::MAX_IDLE + 3 {
            super::park(super::spawn_server(fake_hung_oracle(), &format!("pool-test-{n}")).unwrap());
        }
        let kept = super::IDLE.lock().unwrap().iter().filter(|s| s.oracle.starts_with("pool-test-")).count();
        assert!(kept <= super::MAX_IDLE);
        super::IDLE.lock().unwrap().retain(|s| !s.oracle.starts_with("pool-test-"));
    }

    #[test]
    fn an_exit_code_round_trips() {
        assert!(super::exit_status(0).success());
        assert_eq!(super::exit_status(2).code(), Some(2));
    }
}
