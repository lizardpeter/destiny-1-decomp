//! Mission scripts (research, `D1B_SCRIPTS=1`, P0033): runs a mission's BullShcript sources on the
//! activity host.
//!
//! The sources are D1 Reimagined's own scripts for build 56578 (third_party/p3n1cillin__d1reimagined-
//! source/ps4/scripts/56578/<world>/es/<world>/, GPL-2.0-or-later, read in place at run time and not
//! copied): their authors wrote them from the content's row names and one live capture, not from
//! Bungie's scripts (their README says what each part rests on). This is our own interpreter for the
//! subset of the language they use; D1 Reimagined ran them on Blam Network's BullShcript VM, which
//! is not available.
//!
//! The language, as those files use it: indentation blocks; `@name(args)` decorators;
//! declarations `<type> <name> [bind(<name>)]`; `def` / `script` functions with parameters;
//! `if` / `elif` / `else`, `for x in list`, `while`, `return`, `pass`; `and`, `or`, `not`,
//! comparisons and arithmetic; calls, attributes and list literals; `sleep(s)`,
//! `sleep_until(cond)` and `sleep_until_timeout(cond, s)` re-evaluate their condition every tick.
//!
//! Files of a mission: the root `<world>.es` (`@activity_bundle("<name>")` names the activity's
//! bundle, whose group is the FNV-1 of that name; its declarations `<mission file> <phase>` list the
//! phases in order; `@startup` scripts run first), one `.esp` per phase (its `init`, `main` and
//! `complete` run in turn), `.esu` classes (declarations are fields, functions are methods) and the
//! encounter files (`@activity_bundle(0x<group>)`). A declaration binds to the row whose name
//! (analysis/ps4-0133/worlds/rows.tsv) is its script path: `<phase>.<name>` in a phase,
//! `<phase>.<instance>.<field>` for a class instance's field, `<name>` in an encounter file.
//!
//! What the natives do is evidence-limited. A command whose effect is not known is logged and does
//! nothing; a predicate or count that is not known answers `unknown`, and a script that needs it
//! (a condition, an `if`) holds there. A guess never makes a script succeed.

use crate::sensor::RowKey;
use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tracing::{info, warn};

// ---- the language --------------------------------------------------------------------------

#[derive(Clone, Debug, PartialEq)]
enum Tok {
    Name(String),
    Num(f64),
    Str(String),
    Op(&'static str),
}

fn lex(s: &str) -> Result<Vec<Tok>, String> {
    let b = s.as_bytes();
    let mut i = 0;
    let mut out = Vec::new();
    const OPS: [&str; 19] = ["==", "!=", "<=", ">=", "<", ">", "+", "-", "*", "/", "(", ")", "[", "]", ",", ".", ":", "=", "%"];
    while i < b.len() {
        let c = b[i] as char;
        if c.is_whitespace() {
            i += 1;
        } else if c == '#' {
            break;
        } else if c == '"' || c == '\'' {
            let q = c;
            let mut j = i + 1;
            let mut v = String::new();
            while j < b.len() && b[j] as char != q {
                v.push(b[j] as char);
                j += 1;
            }
            out.push(Tok::Str(v));
            i = j + 1;
        } else if c.is_ascii_digit() {
            let mut j = i;
            if s[i..].starts_with("0x") || s[i..].starts_with("0X") {
                j += 2;
                while j < b.len() && (b[j] as char).is_ascii_hexdigit() {
                    j += 1;
                }
                out.push(Tok::Num(u64::from_str_radix(&s[i + 2..j], 16).map_err(|e| e.to_string())? as f64));
            } else {
                while j < b.len() && ((b[j] as char).is_ascii_digit() || b[j] == b'.') {
                    j += 1;
                }
                out.push(Tok::Num(s[i..j].parse().map_err(|e: std::num::ParseFloatError| e.to_string())?));
            }
            i = j;
        } else if c.is_alphabetic() || c == '_' {
            let mut j = i;
            while j < b.len() && ((b[j] as char).is_alphanumeric() || b[j] == b'_') {
                j += 1;
            }
            out.push(Tok::Name(s[i..j].to_string()));
            i = j;
        } else if let Some(op) = OPS.iter().find(|o| s[i..].starts_with(**o)) {
            out.push(Tok::Op(op));
            i += op.len();
        } else {
            return Err(format!("unexpected character {c:?}"));
        }
    }
    Ok(out)
}

#[derive(Clone, Debug)]
enum Expr {
    Num(f64),
    Str(String),
    Name(String),
    Attr(Box<Expr>, String),
    Call(Box<Expr>, Vec<Expr>),
    Index(Box<Expr>, Box<Expr>),
    List(Vec<Expr>),
    Not(Box<Expr>),
    Neg(Box<Expr>),
    Bin(&'static str, Box<Expr>, Box<Expr>),
}

struct P<'a> {
    t: &'a [Tok],
    i: usize,
}

impl P<'_> {
    fn peek(&self) -> Option<&Tok> {
        self.t.get(self.i)
    }
    fn is_op(&self, o: &str) -> bool {
        matches!(self.peek(), Some(Tok::Op(x)) if *x == o)
    }
    fn is_name(&self, n: &str) -> bool {
        matches!(self.peek(), Some(Tok::Name(x)) if x == n)
    }
    fn eat_op(&mut self, o: &str) -> Result<(), String> {
        if self.is_op(o) {
            self.i += 1;
            Ok(())
        } else {
            Err(format!("expected {o:?}, found {:?}", self.peek()))
        }
    }
    fn name(&mut self) -> Result<String, String> {
        match self.peek().cloned() {
            Some(Tok::Name(n)) => {
                self.i += 1;
                Ok(n)
            }
            t => Err(format!("expected a name, found {t:?}")),
        }
    }
    fn expr(&mut self) -> Result<Expr, String> {
        self.or()
    }
    fn or(&mut self) -> Result<Expr, String> {
        let mut l = self.and()?;
        while self.is_name("or") {
            self.i += 1;
            l = Expr::Bin("or", Box::new(l), Box::new(self.and()?));
        }
        Ok(l)
    }
    fn and(&mut self) -> Result<Expr, String> {
        let mut l = self.not()?;
        while self.is_name("and") {
            self.i += 1;
            l = Expr::Bin("and", Box::new(l), Box::new(self.not()?));
        }
        Ok(l)
    }
    fn not(&mut self) -> Result<Expr, String> {
        if self.is_name("not") {
            self.i += 1;
            return Ok(Expr::Not(Box::new(self.not()?)));
        }
        self.cmp()
    }
    fn cmp(&mut self) -> Result<Expr, String> {
        let l = self.add()?;
        for o in ["==", "!=", "<=", ">=", "<", ">"] {
            if self.is_op(o) {
                self.i += 1;
                return Ok(Expr::Bin(o, Box::new(l), Box::new(self.add()?)));
            }
        }
        Ok(l)
    }
    fn add(&mut self) -> Result<Expr, String> {
        let mut l = self.mul()?;
        loop {
            let o = if self.is_op("+") { "+" } else if self.is_op("-") { "-" } else { break };
            self.i += 1;
            l = Expr::Bin(o, Box::new(l), Box::new(self.mul()?));
        }
        Ok(l)
    }
    fn mul(&mut self) -> Result<Expr, String> {
        let mut l = self.unary()?;
        loop {
            let o = if self.is_op("*") { "*" } else if self.is_op("/") { "/" } else if self.is_op("%") { "%" } else { break };
            self.i += 1;
            l = Expr::Bin(o, Box::new(l), Box::new(self.unary()?));
        }
        Ok(l)
    }
    fn unary(&mut self) -> Result<Expr, String> {
        if self.is_op("-") {
            self.i += 1;
            return Ok(Expr::Neg(Box::new(self.unary()?)));
        }
        self.postfix()
    }
    fn postfix(&mut self) -> Result<Expr, String> {
        let mut e = self.atom()?;
        loop {
            if self.is_op(".") {
                self.i += 1;
                e = Expr::Attr(Box::new(e), self.name()?);
            } else if self.is_op("(") {
                self.i += 1;
                let args = self.list(")")?;
                e = Expr::Call(Box::new(e), args);
            } else if self.is_op("[") {
                self.i += 1;
                let ix = self.expr()?;
                self.eat_op("]")?;
                e = Expr::Index(Box::new(e), Box::new(ix));
            } else {
                return Ok(e);
            }
        }
    }
    fn list(&mut self, close: &str) -> Result<Vec<Expr>, String> {
        let mut v = Vec::new();
        while !self.is_op(close) {
            v.push(self.expr()?);
            if self.is_op(",") {
                self.i += 1;
            } else {
                break;
            }
        }
        self.eat_op(close)?;
        Ok(v)
    }
    fn atom(&mut self) -> Result<Expr, String> {
        match self.peek().cloned() {
            Some(Tok::Num(n)) => {
                self.i += 1;
                Ok(Expr::Num(n))
            }
            Some(Tok::Str(s)) => {
                self.i += 1;
                Ok(Expr::Str(s))
            }
            Some(Tok::Name(n)) => {
                self.i += 1;
                Ok(Expr::Name(n))
            }
            Some(Tok::Op("(")) => {
                self.i += 1;
                let e = self.expr()?;
                self.eat_op(")")?;
                Ok(e)
            }
            Some(Tok::Op("[")) => {
                self.i += 1;
                Ok(Expr::List(self.list("]")?))
            }
            t => Err(format!("unexpected {t:?}")),
        }
    }
}

fn parse_expr(toks: &[Tok]) -> Result<Expr, String> {
    let mut p = P { t: toks, i: 0 };
    let e = p.expr()?;
    if p.i != toks.len() {
        return Err(format!("trailing {:?}", &toks[p.i..]));
    }
    Ok(e)
}

#[derive(Clone, Debug)]
enum Stmt {
    Expr(Expr),
    Assign(String, Expr),
    Return(Option<Expr>),
    Pass,
    If(Vec<(Expr, Vec<Stmt>)>, Vec<Stmt>),
    For(String, Expr, Vec<Stmt>),
    While(Expr, Vec<Stmt>),
}

#[derive(Clone, Debug)]
pub struct Func {
    pub name: String,
    params: Vec<String>,
    body: Vec<Stmt>,
    pub decorators: Vec<String>,
    /// declared with `script` (can be woken) rather than `def`
    pub is_script: bool,
}

#[derive(Clone, Debug)]
pub struct Decl {
    pub ty: String,
    pub name: String,
    pub bind: Option<String>,
    /// `static_array<type, n> name`: n elements, rows `name[i]`
    pub count: Option<usize>,
    /// `bool name = false`: a variable and its first value
    init: Option<Expr>,
}

#[derive(Clone, Debug, Default)]
pub struct File {
    pub stem: String,
    /// file-level decorators: (name, first argument as text)
    pub decorators: Vec<(String, Vec<String>)>,
    pub decls: Vec<Decl>,
    pub funcs: Vec<Func>,
}

struct Line {
    indent: usize,
    toks: Vec<Tok>,
    no: usize,
}

pub fn parse_file(stem: &str, text: &str) -> Result<File, String> {
    let mut lines = Vec::new();
    for (no, raw) in text.lines().enumerate() {
        let indent = raw.len() - raw.trim_start().len();
        let toks = lex(raw).map_err(|e| format!("{stem}:{}: {e}", no + 1))?;
        if !toks.is_empty() {
            lines.push(Line { indent, toks, no: no + 1 });
        }
    }
    let mut f = File { stem: stem.to_string(), ..Default::default() };
    let mut i = 0;
    while i < lines.len() {
        let l = &lines[i];
        let err = |e: String| format!("{stem}:{}: {e}", l.no);
        if let [Tok::Name(kw), Tok::Name(name), Tok::Op("("), ..] = &l.toks[..] {
            if kw == "def" || kw == "script" {
                let colon = l.toks.iter().rposition(|t| *t == Tok::Op(":")).ok_or_else(|| err("no ':'".into()))?;
                let mut p = P { t: &l.toks[3..colon], i: 0 };
                let mut params = Vec::new();
                while p.i < p.t.len() && !p.is_op(")") {
                    params.push(p.name().map_err(err)?);
                    if p.is_op(",") {
                        p.i += 1;
                    }
                }
                let inline = &l.toks[colon + 1..];
                let (body, next) = if inline.is_empty() {
                    block(&lines, i + 1, l.indent, stem)?
                } else {
                    (vec![simple(inline).map_err(err)?], i + 1)
                };
                f.funcs.push(Func { name: name.clone(), params, body, decorators: Vec::new(), is_script: kw == "script" });
                i = next;
                continue;
            }
        }
        if let [Tok::Name(sa), Tok::Op("<"), Tok::Name(ty), Tok::Op(","), Tok::Num(n), Tok::Op(">"), Tok::Name(name)] = &l.toks[..] {
            if sa == "static_array" {
                f.decls.push(Decl { ty: ty.clone(), name: name.clone(), bind: None, count: Some(*n as usize), init: None });
                i += 1;
                continue;
            }
        }
        if let [Tok::Name(ty), Tok::Name(name), rest @ ..] = &l.toks[..] {
            let (bind, init) = match rest {
                [] => (None, None),
                [Tok::Name(b), Tok::Op("("), Tok::Name(x), Tok::Op(")")] if b == "bind" => (Some(x.clone()), None),
                [Tok::Op("="), e @ ..] => (None, Some(parse_expr(e).map_err(err)?)),
                _ => return Err(err(format!("unknown line {:?}", l.toks))),
            };
            f.decls.push(Decl { ty: ty.clone(), name: name.clone(), bind, count: None, init });
            i += 1;
            continue;
        }
        return Err(err(format!("unknown line {:?}", l.toks)));
    }
    Ok(f)
}

/// Decorator lines start with '@', which the lexer does not know: split them off first.
pub fn parse_source(stem: &str, text: &str) -> Result<File, String> {
    let mut body = String::new();
    let mut decorators: Vec<(usize, String, Vec<String>)> = Vec::new();
    for (no, raw) in text.lines().enumerate() {
        let t = raw.trim();
        if let Some(d) = t.strip_prefix('@') {
            let (name, args) = match d.find('(') {
                Some(p) => (d[..p].to_string(), d[p + 1..d.rfind(')').unwrap_or(d.len())].to_string()),
                None => (d.to_string(), String::new()),
            };
            let args = args.split(',').map(|a| a.trim().trim_matches('"').to_string()).filter(|a| !a.is_empty()).collect();
            decorators.push((no, name, args));
            body.push('\n');
        } else {
            body.push_str(raw);
            body.push('\n');
        }
    }
    let mut f = parse_file(stem, &body)?;
    // a decorator directly above a function belongs to it; the rest to the file
    let func_lines: Vec<usize> = body
        .lines()
        .enumerate()
        .filter(|(_, l)| {
            let t = l.trim_start();
            (t.starts_with("def ") || t.starts_with("script ")) && l.len() == t.len()
        })
        .map(|(n, _)| n)
        .collect();
    for (no, name, args) in decorators {
        let next_func = func_lines.iter().position(|&n| n > no);
        let attached = next_func.filter(|&k| {
            // only blank or decorator lines between
            body.lines().skip(no + 1).take(func_lines[k] - no - 1).all(|l| l.trim().is_empty() || l.trim_start().starts_with('#'))
        });
        match attached {
            Some(k) => f.funcs[k].decorators.push(name),
            None => f.decorators.push((name, args)),
        }
    }
    Ok(f)
}

fn simple(toks: &[Tok]) -> Result<Stmt, String> {
    match toks {
        [Tok::Name(k)] if k == "pass" => Ok(Stmt::Pass),
        [Tok::Name(k)] if k == "return" => Ok(Stmt::Return(None)),
        [Tok::Name(k), rest @ ..] if k == "return" => Ok(Stmt::Return(Some(parse_expr(rest)?))),
        [Tok::Name(n), Tok::Op("="), rest @ ..] => Ok(Stmt::Assign(n.clone(), parse_expr(rest)?)),
        _ => Ok(Stmt::Expr(parse_expr(toks)?)),
    }
}

/// The statements indented under the line at `parent` (lines from `start`): (statements, next line).
fn block(lines: &[Line], start: usize, parent: usize, stem: &str) -> Result<(Vec<Stmt>, usize), String> {
    let mut out = Vec::new();
    let mut i = start;
    let Some(first) = lines.get(i) else { return Ok((out, i)) };
    let indent = first.indent;
    if indent <= parent {
        return Err(format!("{stem}:{}: expected an indented block", first.no));
    }
    while i < lines.len() && lines[i].indent == indent {
        let l = &lines[i];
        let err = |e: String| format!("{stem}:{}: {e}", l.no);
        let head = |toks: &[Tok]| -> Result<(Expr, usize), String> {
            let colon = toks.iter().rposition(|t| *t == Tok::Op(":")).ok_or("no ':'")?;
            Ok((parse_expr(&toks[1..colon])?, colon))
        };
        match &l.toks[..] {
            [Tok::Name(k), ..] if k == "if" => {
                let (c, _) = head(&l.toks).map_err(err)?;
                let (b, mut next) = block(lines, i + 1, indent, stem)?;
                let mut arms = vec![(c, b)];
                let mut otherwise = Vec::new();
                while next < lines.len() && lines[next].indent == indent {
                    match &lines[next].toks[..] {
                        [Tok::Name(k), ..] if k == "elif" => {
                            let (c, _) = head(&lines[next].toks).map_err(err)?;
                            let (b, n) = block(lines, next + 1, indent, stem)?;
                            arms.push((c, b));
                            next = n;
                        }
                        [Tok::Name(k), Tok::Op(":")] if k == "else" => {
                            let (b, n) = block(lines, next + 1, indent, stem)?;
                            otherwise = b;
                            next = n;
                        }
                        _ => break,
                    }
                }
                out.push(Stmt::If(arms, otherwise));
                i = next;
            }
            [Tok::Name(k), Tok::Name(v), Tok::Name(inn), ..] if k == "for" && inn == "in" => {
                let colon = l.toks.iter().rposition(|t| *t == Tok::Op(":")).ok_or_else(|| err("no ':'".into()))?;
                let it = parse_expr(&l.toks[3..colon]).map_err(err)?;
                let (b, next) = block(lines, i + 1, indent, stem)?;
                out.push(Stmt::For(v.clone(), it, b));
                i = next;
            }
            [Tok::Name(k), ..] if k == "while" => {
                let (c, _) = head(&l.toks).map_err(err)?;
                let (b, next) = block(lines, i + 1, indent, stem)?;
                out.push(Stmt::While(c, b));
                i = next;
            }
            toks => {
                out.push(simple(toks).map_err(err)?);
                i += 1;
            }
        }
    }
    Ok((out, i))
}

// ---- the mission ---------------------------------------------------------------------------

pub struct Mission {
    pub world: String,
    /// the activity bundle's group (FNV-1 of its name)
    pub group: u32,
    root: File,
    /// (phase name, its file)
    phases: Vec<(String, File)>,
    classes: HashMap<String, File>,
    encounters: HashMap<String, (u32, File)>,
}

pub fn fnv1(s: &str) -> u32 {
    let mut h: u32 = 0x811c_9dc5;
    for b in s.bytes() {
        h = h.wrapping_mul(0x0100_0193) ^ b as u32;
    }
    h
}

/// D1 Reimagined's script folder for `world`, if there is one: in `D1B_SCRIPTS_DIR` if set, else
/// data/scripts beside the executable (the packaged build), else the repository's copy.
pub fn mission_dir(world: &str) -> Option<PathBuf> {
    let beside = || std::env::current_exe().ok().and_then(|e| e.parent().map(|d| d.join("data").join("scripts"))).filter(|p| p.is_dir());
    let base = std::env::var_os("D1B_SCRIPTS_DIR").map(PathBuf::from).or_else(beside).unwrap_or_else(|| {
        PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../third_party/p3n1cillin__d1reimagined-source/ps4/scripts/56578"))
    });
    let d = base.join(world).join("es").join(world);
    d.join(format!("{world}.es")).is_file().then_some(d)
}

/// Our own script files for `world`, where there are any: data/missions/<world> beside the
/// executable, else backend/missions/56578/<world> in the repository.
pub fn overlay_dir(world: &str) -> Option<PathBuf> {
    let beside = std::env::current_exe().ok().and_then(|e| e.parent().map(|d| d.join("data").join("missions").join(world)));
    let repo = PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/missions/56578")).join(world);
    beside.filter(|p| p.is_dir()).or_else(|| repo.is_dir().then_some(repo))
}

fn read(path: &Path) -> Result<File, String> {
    let stem = path.file_stem().and_then(|s| s.to_str()).unwrap_or_default().to_string();
    let text = std::fs::read_to_string(path).map_err(|e| format!("{}: {e}", path.display()))?;
    parse_source(&stem, &text)
}

impl Mission {
    pub fn load(world: &str, dir: &Path) -> Result<Mission, String> {
        let root = read(&dir.join(format!("{world}.es")))?;
        let name = root.decorators.iter().find(|(d, _)| d == "activity_bundle").and_then(|(_, a)| a.first().cloned()).unwrap_or(world.to_string());
        let mut classes = HashMap::new();
        let mut encounters = HashMap::new();
        let mut files: HashMap<String, File> = HashMap::new();
        // D1 Reimagined's folders, then ours (backend/missions/56578/<world>): our files add
        // encounters and phases theirs leave out, and replace theirs of the same name.
        let ours = overlay_dir(world);
        for d in [dir.to_path_buf(), dir.join(world)].into_iter().chain(ours) {
            let Ok(rd) = std::fs::read_dir(&d) else { continue };
            for e in rd.flatten() {
                let p = e.path();
                match p.extension().and_then(|x| x.to_str()) {
                    Some("esu") => {
                        let f = read(&p)?;
                        classes.insert(f.stem.clone(), f);
                    }
                    Some("esp") => {
                        let f = read(&p)?;
                        files.insert(f.stem.clone(), f);
                    }
                    Some("es") if p != dir.join(format!("{world}.es")) => {
                        let f = read(&p)?;
                        let group = f
                            .decorators
                            .iter()
                            .find(|(d, _)| d == "activity_bundle")
                            .and_then(|(_, a)| a.first())
                            .map(|a| match a.strip_prefix("0x") {
                                Some(h) => u32::from_str_radix(h, 16).unwrap_or(0),
                                None => fnv1(a),
                            })
                            .ok_or_else(|| format!("{}: no @activity_bundle", p.display()))?;
                        encounters.insert(f.stem.clone(), (group, f));
                    }
                    _ => {}
                }
            }
        }
        let mut phases = Vec::new();
        for d in &root.decls {
            let f = files.remove(&d.ty).ok_or_else(|| format!("phase {}: no {}.esp", d.name, d.ty))?;
            phases.push((d.name.clone(), f));
        }
        Ok(Mission { world: world.to_string(), group: fnv1(&name), root, phases, classes, encounters })
    }

    pub fn encounter_groups(&self) -> impl Iterator<Item = u32> + '_ {
        self.encounters.values().map(|(g, _)| *g)
    }

    pub fn phase_names(&self) -> Vec<&str> {
        self.phases.iter().map(|(n, _)| n.as_str()).collect()
    }
}

// ---- rows by name --------------------------------------------------------------------------

/// (group, name) -> (kind, index), from rows.tsv, for the given groups.
pub struct RowNames(HashMap<(u32, String), (u8, u16)>);

impl RowNames {
    pub fn load(path: &Path, groups: &HashSet<u32>) -> std::io::Result<RowNames> {
        let mut m = HashMap::new();
        for l in std::fs::read_to_string(path)?.lines() {
            let f: Vec<&str> = l.split('\t').collect();
            if f.len() < 5 || !f[0].starts_with("0x") {
                continue;
            }
            let Ok(g) = u32::from_str_radix(f[1].trim_start_matches("0x"), 16) else { continue };
            if !groups.contains(&g) {
                continue;
            }
            if let (Ok(i), Ok(k)) = (f[2].parse::<u16>(), f[3].parse::<u8>()) {
                m.entry((g, f[4].to_string())).or_insert((k, i));
            }
        }
        Ok(RowNames(m))
    }
    fn find(&self, group: u32, name: &str) -> Option<RowKey> {
        self.0.get(&(group, name.to_string())).map(|&(kind, index)| RowKey { group, kind, index })
    }
}

pub fn rows_file() -> PathBuf {
    let beside = std::env::current_exe().ok().and_then(|e| e.parent().map(|d| d.join("data").join("worlds").join("rows.tsv")));
    beside.filter(|p| p.is_file()).unwrap_or_else(|| PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../analysis/ps4-0133/worlds/rows.tsv")))
}

// ---- the shared state with the activity host --------------------------------------------------

/// What a script asks of the host.
#[derive(Debug, Clone, PartialEq)]
pub enum Command {
    Lifetime(i64),
    /// a player objective's stage: 0 cleared, 1 incoming, 2 active, 3 complete
    Objective(RowKey, u8),
    Cinematic(RowKey),
    /// an object created, destroyed or its device moved (create / destroy / set_device_position)
    Object(RowKey, ObjectOp),
    /// a squad placed; a placed squad brought back to its full number
    Place(RowKey),
    Respawn(RowKey),
    /// a squad's AI objective, its task by name, and its own bodies per cell
    SquadObjective(RowKey, RowKey),
    SquadTask(RowKey, String),
    SquadCounts(RowKey, Vec<i16>),
    /// a sequence started
    Sequence(RowKey),
    /// the phase now running and the slice region the root gives it
    Phase(String, Option<String>),
    EndGame,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum ObjectOp {
    Create,
    Destroy,
    DevicePosition(f32),
}

#[derive(Default)]
pub struct World {
    pub commands: Vec<Command>,
    /// the client is in the world (its sense with entries)
    pub ready: bool,
    pub cinematics_done: HashSet<RowKey>,
    /// player trigger rows a client incident named (the player entered the volume)
    pub triggered: HashSet<RowKey>,
    /// woken scripts still running: (object, function)
    pub running: HashSet<(usize, String)>,
    /// squads' live-member counts, as the client senses them
    pub squad_alive: HashMap<RowKey, i64>,
    pub stop: bool,
    pub finished: bool,
}

pub type Shared = Arc<Mutex<World>>;

// ---- the interpreter -----------------------------------------------------------------------

#[derive(Clone, Debug)]
enum V {
    Nil,
    Unknown,
    Bool(bool),
    Num(f64),
    Str(String),
    List(Vec<V>),
    /// a declared row: its type and, when found, its row
    Row(String, String, Option<RowKey>),
    /// a script object: a phase, a class instance or an encounter (index into Run::objs)
    Obj(usize),
    /// a native object by name
    Native(&'static str),
    /// a `script` function of an object, used as a value (`sc_x.wake()`)
    Script(usize, String),
    Enum(&'static str, String),
}

struct Obj {
    /// the file whose functions it has: "phase:<i>", "class:<name>", "enc:<name>"
    file: (u8, String),
    fields: HashMap<String, V>,
}

enum Flow {
    Next,
    Return(V),
    Stop,
}

pub struct Run {
    mission: Arc<Mission>,
    names: Arc<RowNames>,
    world: Shared,
    /// every script object, shared by the mission's threads (a woken script runs on its own)
    objs: Arc<Mutex<Vec<Obj>>>,
    holding: HashSet<String>,
}

const TICK: Duration = Duration::from_millis(100);

impl Run {
    fn file(&self, o: usize) -> &File {
        let (k, n) = self.objs.lock().unwrap()[o].file.clone();
        let n = &n;
        match k {
            0 => &self.mission.phases[n.parse::<usize>().unwrap()].1,
            1 => &self.mission.classes[n],
            2 => &self.mission.encounters[n].1,
            _ => &self.mission.root,
        }
    }

    /// An object for a file, with its declarations bound under `prefix` in `group`.
    fn instantiate(&mut self, file: (u8, String), group: u32, prefix: &str) -> usize {
        let decls = {
            let f = match file.0 {
                0 => &self.mission.phases[file.1.parse::<usize>().unwrap()].1,
                1 => &self.mission.classes[&file.1],
                2 => &self.mission.encounters[&file.1].1,
                _ => &self.mission.root,
            };
            f.decls.clone()
        };
        let id = {
            let mut objs = self.objs.lock().unwrap();
            objs.push(Obj { file, fields: HashMap::new() });
            objs.len() - 1
        };
        for d in decls {
            let path = if prefix.is_empty() { d.name.clone() } else { format!("{prefix}.{}", d.name) };
            if let Some(e) = &d.init {
                let mut l = HashMap::new();
                let v = self.eval(id, &mut l, e).unwrap_or(V::Unknown);
                self.set_field(id, d.name, v);
                continue;
            }
            if let Some(n) = d.count {
                let items = (0..n).map(|i| self.bind_one(&d.ty, &format!("{path}[{i}]"), group)).collect();
                self.set_field(id, d.name, V::List(items));
                continue;
            }
            let v = self.bind_one(&d.ty, &path, group);
            self.set_field(id, d.name, v);
        }
        id
    }

    fn bind_one(&mut self, ty: &str, path: &str, group: u32) -> V {
        {
            let d = Decl { ty: ty.to_string(), name: path.rsplit('.').next().unwrap_or(path).to_string(), bind: None, count: None, init: None };
            let v = if self.mission.classes.contains_key(&d.ty) {
                V::Obj(self.instantiate((1, d.ty.clone()), group, path))
            } else if d.ty == "encounter_handle" {
                match self.mission.encounters.get(&d.name).map(|(g, _)| *g) {
                    Some(g) => V::Obj(self.instantiate((2, d.name.clone()), g, "")),
                    None => {
                        warn!("script: {path}: no encounter file {}", d.name);
                        V::Nil
                    }
                }
            } else {
                let key = self.names.find(group, path);
                if key.is_none() && !matches!(d.ty.as_str(), "trigger_volume") {
                    info!("script: {path} ({}) has no row", d.ty);
                }
                V::Row(d.ty.clone(), path.to_string(), key)
            };
            v
        }
    }

    fn field(&self, o: usize, n: &str) -> Option<V> {
        self.objs.lock().unwrap()[o].fields.get(n).cloned()
    }

    fn set_field(&self, o: usize, n: String, v: V) {
        self.objs.lock().unwrap()[o].fields.insert(n, v);
    }

    /// The same mission's runner for another thread: shared objects, its own notes.
    fn fork(&self) -> Run {
        Run { mission: self.mission.clone(), names: self.names.clone(), world: self.world.clone(), objs: self.objs.clone(), holding: HashSet::new() }
    }

    /// `script` functions of an object's file, by name.
    fn is_script(&self, o: usize, n: &str) -> bool {
        self.file(o).funcs.iter().any(|f| f.name == n && f.is_script)
    }

    fn stopped(&self) -> bool {
        self.world.lock().unwrap().stop
    }

    fn command(&self, c: Command) {
        self.world.lock().unwrap().commands.push(c);
    }

    fn call_func(&mut self, obj: usize, name: &str, args: Vec<V>) -> Result<Option<V>, String> {
        let Some(f) = self.file(obj).funcs.iter().find(|f| f.name == name).cloned() else { return Ok(None) };
        let mut locals: HashMap<String, V> = f.params.iter().cloned().zip(args).collect();
        match self.exec(obj, &mut locals, &f.body)? {
            Flow::Return(v) => Ok(Some(v)),
            _ => Ok(Some(V::Nil)),
        }
    }

    fn exec(&mut self, obj: usize, locals: &mut HashMap<String, V>, body: &[Stmt]) -> Result<Flow, String> {
        for s in body {
            if self.stopped() {
                return Ok(Flow::Stop);
            }
            match s {
                Stmt::Pass => {}
                Stmt::Expr(e) => {
                    self.eval(obj, locals, e)?;
                }
                Stmt::Assign(n, e) => {
                    let v = self.eval(obj, locals, e)?;
                    if !locals.contains_key(n) && self.field(obj, n).is_some() {
                        self.set_field(obj, n.clone(), v);
                    } else {
                        locals.insert(n.clone(), v);
                    }
                }
                Stmt::Return(e) => {
                    let v = match e {
                        Some(e) => self.eval(obj, locals, e)?,
                        None => V::Nil,
                    };
                    return Ok(Flow::Return(v));
                }
                Stmt::If(arms, otherwise) => {
                    let mut taken = None;
                    'arms: for (c, b) in arms {
                        loop {
                            match self.truth(obj, locals, c)? {
                                Some(true) => {
                                    taken = Some(b);
                                    break 'arms;
                                }
                                Some(false) => break,
                                None => {
                                    if !self.hold(&format!("if {c:?}")) {
                                        return Ok(Flow::Stop);
                                    }
                                }
                            }
                        }
                    }
                    let b = taken.unwrap_or(otherwise);
                    match self.exec(obj, locals, b)? {
                        Flow::Next => {}
                        f => return Ok(f),
                    }
                }
                Stmt::For(v, it, b) => {
                    let items = match self.eval(obj, locals, it)? {
                        V::List(l) => l,
                        other => return Err(format!("for over {other:?}")),
                    };
                    for x in items {
                        locals.insert(v.clone(), x);
                        match self.exec(obj, locals, b)? {
                            Flow::Next => {}
                            f => return Ok(f),
                        }
                    }
                }
                Stmt::While(c, b) => loop {
                    match self.truth(obj, locals, c)? {
                        Some(true) => match self.exec(obj, locals, b)? {
                            Flow::Next => {}
                            f => return Ok(f),
                        },
                        Some(false) => break,
                        None => {
                            if !self.hold(&format!("while {c:?}")) {
                                return Ok(Flow::Stop);
                            }
                        }
                    }
                },
            }
        }
        Ok(Flow::Next)
    }

    /// Wait a tick because `what` is not known yet; false when the run is stopping.
    fn hold(&mut self, what: &str) -> bool {
        if self.holding.insert(what.to_string()) {
            info!("script: holds on {what} (not known)");
        }
        std::thread::sleep(TICK);
        !self.stopped()
    }

    fn truth(&mut self, obj: usize, locals: &mut HashMap<String, V>, e: &Expr) -> Result<Option<bool>, String> {
        Ok(truthy(&self.eval(obj, locals, e)?))
    }

    fn lookup(&self, obj: usize, locals: &HashMap<String, V>, n: &str) -> Option<V> {
        if let Some(v) = locals.get(n) {
            return Some(v.clone());
        }
        if let Some(v) = self.field(obj, n) {
            return Some(v);
        }
        if self.is_script(obj, n) {
            return Some(V::Script(obj, n.to_string()));
        }
        match n {
            "true" => Some(V::Bool(true)),
            "false" => Some(V::Bool(false)),
            "none" | "None" => Some(V::Nil),
            "c_lifetime_script_utilities" => Some(V::Native("lifetime_utils")),
            "c_player_script_utilities" => Some(V::Native("player_utils")),
            "e_activity_lifetime_state" => Some(V::Native("e_activity_lifetime_state")),
            _ => None,
        }
    }

    fn eval(&mut self, obj: usize, locals: &mut HashMap<String, V>, e: &Expr) -> Result<V, String> {
        Ok(match e {
            Expr::Num(n) => V::Num(*n),
            Expr::Str(s) => V::Str(s.clone()),
            Expr::Name(n) => self.lookup(obj, locals, n).ok_or_else(|| format!("unknown name {n}"))?,
            Expr::List(l) => V::List(l.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?),
            Expr::Index(t, ix) => {
                let t = self.eval(obj, locals, t)?;
                match (t, self.eval(obj, locals, ix)?) {
                    (V::List(l), V::Num(n)) => l.get(n as usize).cloned().ok_or_else(|| format!("index {n} of {} items", l.len()))?,
                    (_, V::Unknown) => V::Unknown,
                    (t, i) => return Err(format!("index {i:?} of {t:?}")),
                }
            }
            Expr::Not(x) => match truthy(&self.eval(obj, locals, x)?) {
                Some(b) => V::Bool(!b),
                None => V::Unknown,
            },
            Expr::Neg(x) => match self.eval(obj, locals, x)? {
                V::Num(n) => V::Num(-n),
                _ => V::Unknown,
            },
            Expr::Bin(o, a, b) => {
                let x = self.eval(obj, locals, a)?;
                if *o == "and" {
                    return Ok(match truthy(&x) {
                        Some(false) => V::Bool(false),
                        Some(true) => self.eval(obj, locals, b)?,
                        None => match truthy(&self.eval(obj, locals, b)?) {
                            Some(false) => V::Bool(false),
                            _ => V::Unknown,
                        },
                    });
                }
                if *o == "or" {
                    return Ok(match truthy(&x) {
                        Some(true) => V::Bool(true),
                        Some(false) => self.eval(obj, locals, b)?,
                        None => match truthy(&self.eval(obj, locals, b)?) {
                            Some(true) => V::Bool(true),
                            _ => V::Unknown,
                        },
                    });
                }
                let y = self.eval(obj, locals, b)?;
                binary(o, &x, &y)
            }
            Expr::Attr(t, name) => {
                let t = self.eval(obj, locals, t)?;
                match t {
                    V::Native("e_activity_lifetime_state") => V::Enum("e_activity_lifetime_state", name.clone()),
                    V::Obj(o) => match self.field(o, name) {
                        Some(v) => v,
                        None if self.is_script(o, name) => V::Script(o, name.clone()),
                        None => return Err(format!("no field {name}")),
                    },
                    other => return Err(format!("attribute {name} of {other:?}")),
                }
            }
            Expr::Call(f, args) => {
                // the sleeps re-evaluate their condition
                if let Expr::Name(n) = &**f {
                    match n.as_str() {
                        "sleep_until" | "sleep_until_timeout" => {
                            let limit = if n == "sleep_until_timeout" {
                                match args.get(1).map(|a| self.eval(obj, locals, a)).transpose()? {
                                    Some(V::Num(s)) => Some(Instant::now() + Duration::from_secs_f64(s)),
                                    _ => None,
                                }
                            } else {
                                None
                            };
                            let c = args.first().ok_or("sleep_until without a condition")?;
                            loop {
                                if self.stopped() {
                                    return Ok(V::Nil);
                                }
                                match self.truth(obj, locals, c)? {
                                    Some(true) => return Ok(V::Bool(true)),
                                    v => {
                                        if limit.is_some_and(|t| Instant::now() >= t) {
                                            return Ok(V::Bool(false));
                                        }
                                        if v.is_none() && limit.is_none() {
                                            self.hold(&format!("sleep_until {c:?}"));
                                        } else {
                                            std::thread::sleep(TICK);
                                        }
                                    }
                                }
                            }
                        }
                        "sleep" => {
                            if let Some(V::Num(s)) = args.first().map(|a| self.eval(obj, locals, a)).transpose()? {
                                let until = Instant::now() + Duration::from_secs_f64(s);
                                while Instant::now() < until && !self.stopped() {
                                    std::thread::sleep(TICK);
                                }
                            }
                            return Ok(V::Nil);
                        }
                        "print" => {
                            let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                            info!("script: print {}", a.iter().map(show).collect::<Vec<_>>().join(" "));
                            return Ok(V::Nil);
                        }
                        _ => {}
                    }
                    // a function of this object's file
                    if !locals.contains_key(n) && self.field(obj, n).is_none() {
                        let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                        return self.call_func(obj, n, a)?.ok_or_else(|| format!("unknown function {n}"));
                    }
                }
                let Expr::Attr(target, method) = &**f else { return Err(format!("call of {f:?}")) };
                let t = self.eval(obj, locals, target)?;
                let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                match t {
                    V::Obj(o) => self.call_func(o, method, a)?.ok_or_else(|| format!("no method {method}"))?,
                    V::Row(ty, path, key) => self.row_method(&ty, &path, key, method, &a),
                    V::Native(n) => self.native(n, method, &a),
                    V::Script(o, name) => self.script_method(o, &name, method),
                    other => return Err(format!("method {method} of {other:?}")),
                }
            }
        })
    }

    fn native(&mut self, n: &str, method: &str, a: &[V]) -> V {
        match (n, method) {
            ("lifetime_utils", "get_lifetime_sensor") => V::Native("lifetime_sensor"),
            ("lifetime_sensor", "set_state") => {
                let state = match a.first() {
                    Some(V::Enum(_, s)) => crate::sensor::lifetime::by_name(s),
                    _ => None,
                };
                match state {
                    Some(s) => self.command(Command::Lifetime(s)),
                    None => warn!("script: set_state({:?}): unknown state", a.first()),
                }
                V::Nil
            }
            ("lifetime_sensor", "end_game") => {
                self.command(Command::EndGame);
                V::Nil
            }
            ("player_utils", "all_players_are_ready") => V::Bool(self.world.lock().unwrap().ready),
            _ => {
                self.note(&format!("{n}.{method}"));
                V::Unknown
            }
        }
    }

    /// A `script` function used as an object: `wake` starts it on its own thread (once while it
    /// runs), `is_running` asks whether it still does.
    fn script_method(&mut self, o: usize, name: &str, method: &str) -> V {
        let id = (o, name.to_string());
        match method {
            "wake" | "start" => {
                if !self.world.lock().unwrap().running.insert(id.clone()) {
                    return V::Nil;
                }
                info!("script: {name} wakes");
                let mut run = self.fork();
                let name = name.to_string();
                std::thread::Builder::new()
                    .name(format!("script {name}"))
                    .spawn(move || {
                        if let Err(e) = run.call_func(o, &name, Vec::new()) {
                            warn!("script: {name} stopped: {e}");
                        } else {
                            info!("script: {name} finished");
                        }
                        run.world.lock().unwrap().running.remove(&(o, name));
                    })
                    .expect("script thread");
                V::Nil
            }
            "is_running" => V::Bool(self.world.lock().unwrap().running.contains(&id)),
            m => {
                self.note(&format!("script.{m}"));
                V::Unknown
            }
        }
    }

    fn note(&mut self, what: &str) {
        if self.holding.insert(format!("native {what}")) {
            info!("script: {what}: no known effect; does nothing (predicates answer unknown)");
        }
    }

    fn row_method(&mut self, ty: &str, path: &str, key: Option<RowKey>, method: &str, a: &[V]) -> V {
        match (ty, method, key) {
            ("player_objective", m, Some(k)) => {
                let stage = match m {
                    "set_incoming" => 1,
                    "set_active" => 2,
                    "set_complete" => 3,
                    "clear" => 0,
                    _ => {
                        self.note(&format!("{ty}.{m}"));
                        return V::Unknown;
                    }
                };
                info!("script: {path}.{m}");
                self.command(Command::Objective(k, stage));
                V::Nil
            }
            ("object", m @ ("create" | "destroy" | "set_device_position"), Some(k)) => {
                let op = match m {
                    "create" => ObjectOp::Create,
                    "destroy" => ObjectOp::Destroy,
                    _ => match a.first() {
                        Some(V::Num(p)) => ObjectOp::DevicePosition(*p as f32),
                        other => {
                            warn!("script: {path}.set_device_position({other:?}): not a number");
                            return V::Nil;
                        }
                    },
                };
                info!("script: {path}.{m}");
                self.command(Command::Object(k, op));
                V::Nil
            }
            ("cinematic", "start" | "play", Some(k)) => {
                info!("script: {path}.start");
                self.command(Command::Cinematic(k));
                V::Nil
            }
            ("sequence", "start" | "play", Some(k)) => {
                info!("script: {path}.start");
                self.command(Command::Sequence(k));
                V::Nil
            }
            ("squad", m @ ("place" | "respawn"), Some(k)) => {
                info!("script: {path}.{m}");
                let mut w = self.world.lock().unwrap();
                // what was sensed of it before no longer says how many are alive
                w.squad_alive.remove(&k);
                w.commands.push(if m == "place" { Command::Place(k) } else { Command::Respawn(k) });
                V::Nil
            }
            ("squad", "set_objective", Some(k)) => {
                match a.first() {
                    Some(V::Row(_, _, Some(o))) if o.kind == crate::sensor::kind::OBJECTIVE => self.command(Command::SquadObjective(k, *o)),
                    other => warn!("script: {path}.set_objective({other:?}): not an objective row"),
                }
                V::Nil
            }
            ("squad", "set_task", Some(k)) => {
                match a.first() {
                    Some(V::Str(t)) => self.command(Command::SquadTask(k, t.clone())),
                    other => warn!("script: {path}.set_task({other:?}): not a name"),
                }
                V::Nil
            }
            ("squad", "set_member_counts", Some(k)) => {
                let counts = match a.first() {
                    Some(V::List(l)) => l.iter().map(|v| if let V::Num(n) = v { Some(*n as i16) } else { None }).collect::<Option<Vec<_>>>(),
                    _ => None,
                };
                match counts {
                    Some(c) => self.command(Command::SquadCounts(k, c)),
                    None => warn!("script: {path}.set_member_counts({:?}): not a list of numbers", a.first()),
                }
                V::Nil
            }
            ("squad", "alive_count" | "is_alive" | "is_dead", Some(k)) => {
                // known once the client has sensed the squad; until then a predicate holds
                match self.world.lock().unwrap().squad_alive.get(&k) {
                    Some(&n) if method == "alive_count" => V::Num(n as f64),
                    Some(&n) => V::Bool((n > 0) == (method == "is_alive")),
                    None => V::Unknown,
                }
            }
            ("player_trigger", "is_triggered", Some(k)) => V::Bool(self.world.lock().unwrap().triggered.contains(&k)),
            ("cinematic", "is_done", Some(k)) => V::Bool(self.world.lock().unwrap().cinematics_done.contains(&k)),
            (_, m, _) => {
                self.note(&format!("{ty}.{m}"));
                // commands answer nil; anything asked of it is unknown
                if matches!(m, "start" | "create" | "place" | "wake" | "set_state" | "kill" | "destroy") {
                    V::Nil
                } else {
                    V::Unknown
                }
            }
        }
    }
}

fn truthy(v: &V) -> Option<bool> {
    match v {
        V::Unknown => None,
        V::Nil => Some(false),
        V::Bool(b) => Some(*b),
        V::Num(n) => Some(*n != 0.0),
        V::Str(s) => Some(!s.is_empty()),
        V::List(l) => Some(!l.is_empty()),
        _ => Some(true),
    }
}

fn binary(o: &str, x: &V, y: &V) -> V {
    match (x, y) {
        (V::Num(a), V::Num(b)) => match o {
            "==" => V::Bool(a == b),
            "!=" => V::Bool(a != b),
            "<" => V::Bool(a < b),
            "<=" => V::Bool(a <= b),
            ">" => V::Bool(a > b),
            ">=" => V::Bool(a >= b),
            "+" => V::Num(a + b),
            "-" => V::Num(a - b),
            "*" => V::Num(a * b),
            "/" => V::Num(a / b),
            "%" => V::Num(a % b),
            _ => V::Unknown,
        },
        (V::Unknown, _) | (_, V::Unknown) => V::Unknown,
        (V::Bool(a), V::Bool(b)) if o == "==" => V::Bool(a == b),
        (V::Bool(a), V::Bool(b)) if o == "!=" => V::Bool(a != b),
        _ => V::Unknown,
    }
}

fn show(v: &V) -> String {
    match v {
        V::Str(s) => s.clone(),
        V::Num(n) => n.to_string(),
        other => format!("{other:?}"),
    }
}

/// Start a mission's scripts on their own thread: the root's startup scripts, then each phase's
/// init, main and complete in order. `from` (research, D1B_START_SLICE): after the first phase, go on
/// with the first one of the region with that name hash.
pub fn start(mission: Arc<Mission>, names: Arc<RowNames>, world: Shared, from: Option<u32>) {
    std::thread::Builder::new()
        .name(format!("script {}", mission.world))
        .spawn(move || {
            let mut run = Run { mission: mission.clone(), names, world: world.clone(), objs: Default::default(), holding: HashSet::new() };
            let group = mission.group;
            let root = run.instantiate((3, String::new()), group, "");
            let startup: Vec<String> = mission.root.funcs.iter().filter(|f| f.decorators.iter().any(|d| d == "startup")).map(|f| f.name.clone()).collect();
            let regions: HashMap<String, String> = mission
                .root
                .decorators
                .iter()
                .filter(|(d, a)| d == "phase" && a.len() >= 2)
                .map(|(_, a)| (a[0].clone(), a[1].clone()))
                .collect();
            let result = (|| -> Result<(), String> {
                for s in &startup {
                    run.call_func(root, s, Vec::new())?;
                }
                // encounters' own @startup scripts, each on its own thread, on the encounter's
                // object (the one the root bound, else a new one)
                let mut names: Vec<&String> = mission.encounters.keys().collect();
                names.sort();
                for name in names {
                    let (g, f) = &mission.encounters[name];
                    let starts: Vec<String> = f.funcs.iter().filter(|x| x.is_script && x.decorators.iter().any(|d| d == "startup")).map(|x| x.name.clone()).collect();
                    if starts.is_empty() {
                        continue;
                    }
                    let found = run.objs.lock().unwrap().iter().position(|o| o.file == (2, name.clone()));
                    let o = found.unwrap_or_else(|| run.instantiate((2, name.clone()), *g, ""));
                    for s in starts {
                        run.script_method(o, &s, "wake");
                    }
                }
                let skipped = from.and_then(|h| mission.phases.iter().skip(1).position(|(p, _)| regions.get(p).is_some_and(|r| fnv1(r) == h))).unwrap_or(0);
                for (i, (phase, _)) in mission.phases.iter().enumerate() {
                    if run.stopped() {
                        return Ok(());
                    }
                    if (1..=skipped).contains(&i) {
                        info!("script: phase {phase} skipped (D1B_START_SLICE)");
                        continue;
                    }
                    info!("script: phase {phase} begins");
                    run.command(Command::Phase(phase.clone(), regions.get(phase).cloned()));
                    let o = run.instantiate((0, i.to_string()), group, phase);
                    for f in ["init", "main", "complete"] {
                        run.call_func(o, f, Vec::new())?;
                        if run.stopped() {
                            return Ok(());
                        }
                    }
                    info!("script: phase {phase} ends");
                }
                Ok(())
            })();
            match result {
                Ok(()) => info!("script: {} finished", mission.world),
                Err(e) => warn!("script: {} stopped: {e}", mission.world),
            }
            world.lock().unwrap().finished = true;
        })
        .expect("script thread");
}

#[cfg(test)]
mod tests {
    use super::*;

    const GOTO: &str = "player_objective _player_objective\nsequence _incoming_sequence\ntrigger_volume _trigger_volume\nplayer_trigger _player_trigger bind(_trigger_volume)\n\ndef announce():\n    _incoming_sequence.start()\n    _player_objective.set_incoming()\n    sleep_until_timeout(_incoming_sequence.is_done(), 0.2)  # comment\n    _player_objective.set_active()\n\ndef reached():\n    return _player_trigger.is_triggered()\n";

    #[test]
    fn parses_the_scripts_subset() {
        let f = parse_source("goto", GOTO).unwrap();
        assert_eq!(f.decls.len(), 4);
        assert_eq!(f.decls[3].bind.as_deref(), Some("_trigger_volume"));
        assert_eq!(f.funcs.iter().map(|f| f.name.as_str()).collect::<Vec<_>>(), ["announce", "reached"]);
        let e = parse_source("e", "@activity_bundle(0xecf574b5)\nobject a\nsquad s\n\ndef dead(squads):\n    for sq in squads:\n        if sq.alive_count() > 0:\n            return false\n    return true\n\n@startup()\nscript go(): pass\n").unwrap();
        assert_eq!(e.decorators[0], ("activity_bundle".to_string(), vec!["0xecf574b5".to_string()]));
        assert_eq!(e.funcs[1].decorators, ["startup"]);
    }

    fn mission(dir: &Path) -> Mission {
        std::fs::create_dir_all(dir.join("m")).unwrap();
        std::fs::write(dir.join("m.es"), "@activity_bundle(\"m\")\n@phase(\"p1\", \"r\")\nm_mission1 p1\n\n@startup()\nscript ss():\n    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)\n").unwrap();
        std::fs::write(dir.join("goto.esu"), GOTO).unwrap();
        std::fs::write(
            dir.join("m").join("m_mission1.esp"),
            "goto obj\nencounter_handle bundle_e\n\nscript main():\n    sleep_until(c_player_script_utilities.all_players_are_ready())\n    obj.announce()\n    bundle_e.fight([bundle_e.sq])\n    sleep_until(obj.reached())\n",
        )
        .unwrap();
        std::fs::write(dir.join("m").join("bundle_e.es"), "@activity_bundle(0x1234)\nsquad sq\n\ndef fight(squads):\n    for s in squads:\n        s.place()\n").unwrap();
        Mission::load("m", dir).unwrap()
    }

    #[test]
    fn every_mission_folder_loads() {
        let base = PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../third_party/p3n1cillin__d1reimagined-source/ps4/scripts/56578"));
        let mut loaded = 0;
        let mut failed = Vec::new();
        for e in std::fs::read_dir(&base).unwrap().flatten() {
            let world = e.file_name().to_string_lossy().to_string();
            if let Some(dir) = mission_dir(&world) {
                match Mission::load(&world, &dir) {
                    Ok(m) => {
                        assert!(!m.phases.is_empty(), "{world}: no phases");
                        loaded += 1;
                    }
                    Err(err) => failed.push(format!("{world}: {err}")),
                }
            }
        }
        assert!(failed.is_empty(), "{loaded} loaded; failed: {failed:#?}");
        assert!(loaded > 20, "{loaded}");
    }

    #[test]
    fn runs_until_what_is_not_known() {
        let dir = std::env::temp_dir().join(format!("d1b-script-{}", std::process::id()));
        let m = Arc::new(mission(&dir));
        assert_eq!(m.group, fnv1("m"));
        let mut names = HashMap::new();
        names.insert((m.group, "p1.obj._player_objective".to_string()), (32u8, 3u16));
        let world: Shared = Default::default();
        start(m.clone(), Arc::new(RowNames(names)), world.clone(), None);
        std::thread::sleep(Duration::from_millis(300));
        assert_eq!(world.lock().unwrap().commands, vec![Command::Lifetime(crate::sensor::lifetime::PREGAME), Command::Phase("p1".into(), Some("r".into()))]);
        world.lock().unwrap().ready = true;
        std::thread::sleep(Duration::from_millis(700));
        let obj = RowKey { group: m.group, kind: 32, index: 3 };
        let c = world.lock().unwrap().commands.clone();
        // incoming, then (the sequence's end unknown: its timeout) active; then it holds on the trigger
        assert_eq!(c[2..], [Command::Objective(obj, 1), Command::Objective(obj, 2)]);
        assert!(!world.lock().unwrap().finished);
        world.lock().unwrap().stop = true;
        std::thread::sleep(Duration::from_millis(300));
        assert!(world.lock().unwrap().finished);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn woken_scripts_run_beside_the_phases() {
        // an encounter's @startup script waits on a trigger, then creates and moves an object,
        // while the phase holds on something unknown
        let dir = std::env::temp_dir().join(format!("d1b-wake-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("m.es"), "@activity_bundle(\"m\")\n@phase(\"p1\", \"r\")\nm_mission1 p1\n").unwrap();
        std::fs::write(dir.join("m_mission1.esp"), "def main():\n    sleep_until(c_player_script_utilities.all_players_are_ready())\n").unwrap();
        std::fs::write(dir.join("e.es"), "@activity_bundle(0x10)\nobject o\nplayer_trigger t\n\n@startup()\nscript go():\n    sleep_until(t.is_triggered())\n    o.create()\n    o.set_device_position(1)\n").unwrap();
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let mut names = HashMap::new();
        names.insert((0x10, "o".to_string()), (4u8, 0u16));
        names.insert((0x10, "t".to_string()), (29u8, 120u16));
        let world: Shared = Default::default();
        start(m, Arc::new(RowNames(names)), world.clone(), None);
        std::thread::sleep(Duration::from_millis(400));
        let o = RowKey { group: 0x10, kind: 4, index: 0 };
        let objects = |w: &Shared| w.lock().unwrap().commands.iter().filter(|c| matches!(c, Command::Object(..))).count();
        assert_eq!(objects(&world), 0);
        world.lock().unwrap().triggered.insert(RowKey { group: 0x10, kind: 29, index: 120 });
        std::thread::sleep(Duration::from_millis(400));
        let c = world.lock().unwrap().commands.clone();
        assert!(c.ends_with(&[Command::Object(o, ObjectOp::Create), Command::Object(o, ObjectOp::DevicePosition(1.0))]), "{c:?}");
        assert!(!world.lock().unwrap().finished);
        world.lock().unwrap().stop = true;
        std::thread::sleep(Duration::from_millis(300));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn a_start_further_on_skips_the_phases_before_it() {
        let Some(dir) = mission_dir("act_cosmo_m0_highway") else { return };
        let m = Arc::new(Mission::load("act_cosmo_m0_highway", &dir).unwrap());
        let world: Shared = Default::default();
        world.lock().unwrap().ready = true;
        start(m, Arc::new(RowNames(HashMap::new())), world.clone(), Some(fnv1("graveyard")));
        std::thread::sleep(Duration::from_millis(1000));
        let mut w = world.lock().unwrap();
        w.stop = true;
        let phases: Vec<_> = w.commands.iter().filter_map(|c| if let Command::Phase(p, _) = c { Some(p.as_str()) } else { None }).collect();
        assert_eq!(phases, ["cosmo_m0_phase00_highway_intro", "cosmo_m0_phase02_graveyard"]);
    }

    #[test]
    fn our_squad_orders_name_rows_and_tasks_that_exist() {
        // run the prologue's scripts as far as they go: the @startup ones give the orders
        let Some(dir) = mission_dir("act_cosmo_m0_highway") else { return };
        let m = Arc::new(Mission::load("act_cosmo_m0_highway", &dir).unwrap());
        let mut groups: HashSet<u32> = m.encounter_groups().collect();
        groups.insert(m.group);
        let world: Shared = Default::default();
        start(m, Arc::new(RowNames::load(&rows_file(), &groups).unwrap()), world.clone(), None);
        std::thread::sleep(Duration::from_millis(1500));
        let commands = {
            let mut w = world.lock().unwrap();
            w.stop = true;
            w.commands.clone()
        };
        let mut tasks = 0;
        for c in &commands {
            match c {
                Command::SquadTask(k, name) => {
                    let o = crate::squads::only_objective(k.group).expect("one objective");
                    assert!(crate::squads::task(o, name).is_some(), "{k:?}: {name}");
                    tasks += 1;
                }
                Command::SquadCounts(k, n) => assert_eq!(Some(n.len()), crate::squads::cells(*k), "{k:?}"),
                _ => {}
            }
        }
        // every squad the three files declare: 22 in the Breach, 5 in the graveyard, 5 in the hangar
        assert_eq!(tasks, 32);
        let fallen_2 = RowKey { group: 0x062D_D95D, kind: 1, index: 12 };
        assert!(commands.contains(&Command::SquadCounts(fallen_2, vec![1, 2])));
    }

    #[test]
    fn the_prologue_has_our_breach_lights() {
        let Some(dir) = mission_dir("act_cosmo_m0_highway") else { return };
        let m = Mission::load("act_cosmo_m0_highway", &dir).unwrap();
        let (g, f) = &m.encounters["breach_lights"];
        assert_eq!(*g, 0xfc0e_45a3);
        assert!(f.funcs.iter().any(|x| x.is_script && x.decorators.iter().any(|d| d == "startup")));
    }

    const BREACH: u32 = 0xfc0e_45a3;

    /// The prologue's scripts running beside a pretended client: triggers are reported and squads
    /// counted by hand. The mission itself holds in its first phase (nobody is ready), so what is
    /// placed in the Breach is the Breach script's own doing. `edit` changes that script's text.
    struct Breach(Shared, Arc<Mission>);

    impl Breach {
        fn start(edit: impl Fn(String) -> String) -> Breach {
            let world = "act_cosmo_m0_highway";
            let mut m = Mission::load(world, &mission_dir(world).unwrap()).unwrap();
            let stem = "bundle_fc0e45a3";
            assert!(m.encounters[stem].1.funcs.iter().any(|f| f.name == "sc_garage"), "ours stands in for theirs");
            let text = std::fs::read_to_string(overlay_dir(world).unwrap().join(format!("{stem}.es"))).unwrap();
            m.encounters.insert(stem.to_string(), (BREACH, parse_source(stem, &edit(text)).unwrap()));
            let m = Arc::new(m);
            let shared: Shared = Default::default();
            start(m.clone(), Breach::names(), shared.clone(), None);
            Breach(shared, m)
        }
        fn names() -> Arc<RowNames> {
            static N: std::sync::OnceLock<Arc<RowNames>> = std::sync::OnceLock::new();
            N.get_or_init(|| Arc::new(RowNames::load(&rows_file(), &HashSet::from([BREACH])).unwrap())).clone()
        }
        fn row(name: &str) -> RowKey {
            Breach::names().find(BREACH, name).unwrap_or_else(|| panic!("no row {name}"))
        }
        fn trigger(&self, name: &str) {
            self.0.lock().unwrap().triggered.insert(Breach::row(name));
        }
        fn alive(&self, squad: &str, n: i64) {
            self.0.lock().unwrap().squad_alive.insert(Breach::row(squad), n);
        }
        /// The squads placed and the objects moved since the last call, once the scripts have had
        /// time for several ticks; sorted, since each wave is a script of its own.
        fn news(&self) -> Vec<String> {
            std::thread::sleep(TICK * 5);
            let names = Breach::names();
            let name = |k: &RowKey| names.0.iter().find(|(_, r)| **r == (k.kind, k.index)).unwrap().0 .1.clone();
            let commands = std::mem::take(&mut self.0.lock().unwrap().commands);
            let mut out: Vec<String> = commands
                .iter()
                .filter_map(|c| match c {
                    Command::Place(k) if k.group == BREACH => Some(name(k).trim_start_matches("sq_fallen_").to_string()),
                    Command::Object(k, op) if k.group == BREACH => Some(format!("{} {op:?}", name(k))),
                    _ => None,
                })
                .collect();
            out.sort();
            out
        }
    }

    impl Drop for Breach {
        fn drop(&mut self) {
            self.0.lock().unwrap().stop = true;
        }
    }

    const EXIT: [&str; 5] = [
        "garage_exit",
        "o_breach_cables Create",
        "o_breach_cables DevicePosition(1.0)",
        "o_breach_doors_exit Create",
        "o_breach_doors_exit DevicePosition(1.0)",
    ];
    const GARAGE: [&str; 3] = ["garage_melee", "garage_vandals_2", "garage_vandals_3"];

    #[test]
    fn the_breach_comes_in_waves() {
        if mission_dir("act_cosmo_m0_highway").is_none() {
            return;
        }
        let b = Breach::start(|t| t);
        assert_eq!(b.news(), [""; 0], "nothing before the first trigger");
        // the phase's own call no longer places anything
        let mut run = Run { mission: b.1.clone(), names: Breach::names(), world: b.0.clone(), objs: Default::default(), holding: HashSet::new() };
        let o = run.instantiate((2, "bundle_fc0e45a3".to_string()), BREACH, "");
        assert!(run.call_func(o, "begin_breach", Vec::new()).unwrap().is_some());
        assert_eq!(b.news(), [""; 0]);
        // the triggers in the order their volumes lie on the way
        let way: [(&str, &[&str]); 13] = [
            ("pt_fallen_1b_spawn", &["first_vandal"]),
            ("pt_fallen_b_spawn", &[]),
            ("pt_fallen_c_spawn", &["bouncedown_c", "wall_l_c"]),
            ("pt_fallen_vandal_fallback", &[]),
            ("pt_fallen_melee", &["dropdown_e"]),
            ("pt_fallen_arena_spawn", &["1c", "2"]),
            ("pt_bridge", &[]),
            ("pt_tripmines", &[]),
            ("pt_corr_spawn_b", &["dropdown_f"]),
            ("pt_corr_spawn_b_melee", &["floor_f", "wall_r_f"]),
            ("pt_corr_spawn_b_rear", &["dropdown_g", "h", "wall_l_g"]),
            ("pt_garage_fallback", &[]),
            ("pt_fallen_vandal_spawn", &GARAGE),
        ];
        for (trigger, squads) in way {
            b.trigger(trigger);
            assert_eq!(b.news(), squads, "{trigger}");
        }
        b.trigger("pt_fallen_3_spawn");
        assert_eq!(b.news(), [""; 0], "the garage squads are not sensed yet");
        for (squad, n) in [("sq_fallen_garage_vandals_2", 1), ("sq_fallen_garage_vandals_3", 1), ("sq_fallen_garage_melee", 3)] {
            b.alive(squad, n);
        }
        assert_eq!(b.news(), [""; 0], "five are alive");
        b.alive("sq_fallen_garage_vandals_2", 0);
        b.alive("sq_fallen_garage_melee", 1);
        assert_eq!(b.news(), [""; 0], "two are left");
        b.alive("sq_fallen_garage_vandals_3", 0);
        assert_eq!(b.news(), EXIT, "one is left");
    }

    #[test]
    fn a_missed_breach_trigger_holds_up_nothing() {
        if mission_dir("act_cosmo_m0_highway").is_none() {
            return;
        }
        // straight to the mines, then into the garage past its first trigger, and out without a kill
        let b = Breach::start(|t| t);
        b.trigger("pt_corr_spawn_b_rear");
        assert_eq!(b.news(), ["dropdown_g", "h", "wall_l_g"]);
        b.trigger("pt_fallen_3_spawn");
        assert_eq!(b.news(), GARAGE);
        b.trigger("pt_exit");
        assert_eq!(b.news(), EXIT);
        // a wave passed over still comes when the player is there
        b.trigger("pt_fallen_c_spawn");
        assert_eq!(b.news(), ["bouncedown_c", "wall_l_c"]);

        // the fight won without the second garage trigger, and one that is never counted: the door
        // opens after a time (300 s and 30 s, shortened here)
        let quick = |t: String| {
            let q = t.replace(", 300)", ", 3)").replace(", 30)", ", 3)");
            assert_eq!(q.matches(", 3)").count(), 2);
            q
        };
        for won in [true, false] {
            let b = Breach::start(quick);
            b.trigger("pt_fallen_vandal_spawn");
            assert_eq!(b.news(), GARAGE);
            if won {
                for squad in GARAGE {
                    b.alive(&format!("sq_fallen_{squad}"), 0);
                }
            }
            assert_eq!(b.news(), [""; 0], "won: {won}");
            std::thread::sleep(Duration::from_millis(6500));
            assert_eq!(b.news(), EXIT, "won: {won}");
        }
    }
}
