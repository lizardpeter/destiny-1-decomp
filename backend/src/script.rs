//! Mission scripts (P0033): runs a mission's BullShcript sources on the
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

use crate::members::Order;
use crate::objectives::{Objective, Progress, Waypoint};
use crate::sensor::RowKey;
use std::collections::{BTreeSet, HashMap, HashSet};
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
    const OPS: [&str; 20] = ["==", "!=", "<=", ">=", "//", "<", ">", "+", "-", "*", "/", "(", ")", "[", "]", ",", ".", ":", "=", "%"];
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
            let o = if self.is_op("*") { "*" } else if self.is_op("//") { "//" } else if self.is_op("/") { "/" } else if self.is_op("%") { "%" } else { break };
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
    /// `int n = 0` in a function: a variable of its own, whatever the object has by that name
    Local(String, Expr),
    /// `phase.field = value`: a field of another script object
    AssignField(Expr, String, Expr),
    /// `list[i] = value`
    AssignItem(String, Expr, Expr),
    Return(Option<Expr>),
    Pass,
    Break,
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
    /// declared with `command_script`: orders for a squad member (`execute`)
    is_orders: bool,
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

/// Brackets opened less brackets closed.
fn brackets(toks: &[Tok]) -> i32 {
    toks.iter()
        .map(|t| match t {
            Tok::Op("(" | "[") => 1,
            Tok::Op(")" | "]") => -1,
            _ => 0,
        })
        .sum()
}

struct Line {
    indent: usize,
    /// brackets still open at its end
    open: i32,
    toks: Vec<Tok>,
    no: usize,
}

pub fn parse_file(stem: &str, text: &str) -> Result<File, String> {
    let mut lines: Vec<Line> = Vec::new();
    for (no, raw) in text.lines().enumerate() {
        let indent = raw.len() - raw.trim_start().len();
        let toks = lex(raw).map_err(|e| format!("{stem}:{}: {e}", no + 1))?;
        // a line goes on while a bracket is open
        if let Some(last) = lines.last_mut().filter(|l| l.open > 0) {
            last.open += brackets(&toks);
            last.toks.extend(toks);
        } else if !toks.is_empty() {
            lines.push(Line { indent, open: brackets(&toks), toks, no: no + 1 });
        }
    }
    let mut f = File { stem: stem.to_string(), ..Default::default() };
    let mut i = 0;
    while i < lines.len() {
        let l = &lines[i];
        let err = |e: String| format!("{stem}:{}: {e}", l.no);
        if let [Tok::Name(kw), Tok::Name(name), Tok::Op("("), ..] = &l.toks[..] {
            if matches!(kw.as_str(), "def" | "script" | "command_script") {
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
                f.funcs.push(Func { name: name.clone(), params, body, decorators: Vec::new(), is_script: kw == "script", is_orders: kw == "command_script" });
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
            ["def ", "script ", "command_script "].iter().any(|k| t.starts_with(k)) && l.len() == t.len()
        })
        .map(|(n, _)| n)
        .collect();
    for (no, name, args) in decorators {
        let next_func = func_lines.iter().position(|&n| n > no);
        let attached = next_func.filter(|&k| {
            // only blank or decorator lines between
            body.lines().skip(no + 1).take(func_lines[k] - no - 1).all(|l| l.trim().is_empty() || l.trim_start().starts_with('#'))
        });
        // these say something of the file, whatever comes next
        let of_file = matches!(name.as_str(), "activity_bundle" | "activity" | "start_slice" | "phase" | "hard_wipe");
        match attached.filter(|_| !of_file) {
            Some(k) => f.funcs[k].decorators.push(name),
            None => f.decorators.push((name, args)),
        }
    }
    Ok(f)
}

fn simple(toks: &[Tok]) -> Result<Stmt, String> {
    match toks {
        [Tok::Name(k)] if k == "pass" => Ok(Stmt::Pass),
        [Tok::Name(k)] if k == "break" => Ok(Stmt::Break),
        [Tok::Name(k)] if k == "return" => Ok(Stmt::Return(None)),
        [Tok::Name(k), rest @ ..] if k == "return" => Ok(Stmt::Return(Some(parse_expr(rest)?))),
        [Tok::Name(n), Tok::Op("="), rest @ ..] => Ok(Stmt::Assign(n.clone(), parse_expr(rest)?)),
        [Tok::Name(_), Tok::Name(n), Tok::Op("="), rest @ ..] => Ok(Stmt::Local(n.clone(), parse_expr(rest)?)),
        _ => {
            // an '=' outside brackets
            let mut depth = 0;
            let at = toks.iter().position(|t| {
                match t {
                    Tok::Op("(" | "[") => depth += 1,
                    Tok::Op(")" | "]") => depth -= 1,
                    _ => {}
                }
                depth == 0 && *t == Tok::Op("=")
            });
            let Some(at) = at else { return Ok(Stmt::Expr(parse_expr(toks)?)) };
            match parse_expr(&toks[..at])? {
                Expr::Attr(o, field) => Ok(Stmt::AssignField(*o, field, parse_expr(&toks[at + 1..])?)),
                Expr::Index(l, i) => match *l {
                    Expr::Name(list) => Ok(Stmt::AssignItem(list, *i, parse_expr(&toks[at + 1..])?)),
                    l => Err(format!("assignment to an item of {l:?}")),
                },
                e => Err(format!("assignment to {e:?}")),
            }
        }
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
    /// the named squad members that are placed by their own rows (`own_members`)
    own_members: HashSet<String>,
}

pub fn fnv1(s: &str) -> u32 {
    let mut h: u32 = 0x811c_9dc5;
    for b in s.bytes() {
        h = h.wrapping_mul(0x0100_0193) ^ b as u32;
    }
    h
}

/// A bundle or region as the scripts write it: by name (its FNV-1) or, where no name is known, by the
/// hash itself (`0xc07cc82c`).
pub fn hash_of(s: &str) -> u32 {
    s.strip_prefix("0x").and_then(|h| u32::from_str_radix(h, 16).ok()).unwrap_or_else(|| fnv1(s))
}

/// D1 Reimagined's script folder for `world`, if there is one: in `D1B_SCRIPTS_DIR` if set, else
/// data/scripts beside the executable (the packaged build), else the repository's copy. The three raids are from an
/// older copy: ours for Crota's End and King's Fall (backend/missions) go with those files, and theirs were written anew
/// since. (The packaged build has them in the one folder.)
pub fn mission_dir(world: &str) -> Option<PathBuf> {
    let of = |b: &PathBuf| b.join(world).join("es").join(world);
    script_dirs().iter().map(of).find(|d| d.join(format!("{world}.es")).is_file())
}

/// The rows of an activity's world that belong to its public areas: those the areas' own scripts name and the mission's do not. The area's
/// host (a public instance) has them and the mission's host has the others: a row from both, one of them idle, puts away
/// whom the other placed.
pub fn area_rows(world: &str) -> Arc<HashSet<RowKey>> {
    static OF: std::sync::OnceLock<std::sync::Mutex<HashMap<String, Arc<HashSet<RowKey>>>>> = std::sync::OnceLock::new();
    static AREAS: std::sync::OnceLock<HashSet<RowKey>> = std::sync::OnceLock::new();
    let rows = |missions: &[Mission]| -> HashSet<RowKey> {
        let groups: HashSet<u32> = missions.iter().flat_map(|m| m.encounter_groups()).collect();
        let Ok(names) = RowNames::load(&rows_file(), &groups) else { return HashSet::new() };
        missions.iter().flat_map(|m| m.named(&names)).collect()
    };
    let load = |world: &str, dir: PathBuf| Mission::load(world, &dir).map_err(|e| warn!("script: {world}: {e}")).ok();
    let mut of = OF.get_or_init(Default::default).lock().unwrap();
    of.entry(world.to_string()).or_insert_with(|| {
        let areas = AREAS.get_or_init(|| {
            let dirs: std::collections::BTreeSet<(String, PathBuf)> = ambient_dirs().values().cloned().collect();
            rows(&dirs.into_iter().filter_map(|(w, d)| load(&w, d)).collect::<Vec<_>>())
        });
        let own = mission_dir(world).and_then(|d| load(world, d)).map_or(HashSet::new(), |m| rows(&[m]));
        Arc::new(areas.difference(&own).copied().collect())
    }).clone()
}

fn script_dirs() -> Vec<PathBuf> {
    let beside = || std::env::current_exe().ok().and_then(|e| e.parent().map(|d| d.join("data").join("scripts"))).filter(|p| p.is_dir());
    match std::env::var_os("D1B_SCRIPTS_DIR").map(PathBuf::from).or_else(beside) {
        Some(b) => vec![b],
        None => ["p3n1cillin__d1reimagined-source__4c6d3229", "p3n1cillin__d1reimagined-source"]
            .map(|c| PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../third_party")).join(c).join("ps4/scripts/56578"))
            .to_vec(),
    }
}

/// The scripts of a public area: the world's name and folder for the first of `groups` that has some.
pub fn ambient_dir(groups: &HashSet<u32>) -> Option<(String, PathBuf)> {
    let of = ambient_dirs();
    let mut found: Vec<_> = groups.iter().filter(|g| of.contains_key(g)).collect();
    found.sort();
    found.first().map(|g| of[g].clone())
}

/// D1 Reimagined's `ambient_<world>` folders: who lives in the public areas, a file for each bundle, by its group.
fn ambient_dirs() -> &'static HashMap<u32, (String, PathBuf)> {
    static OF: std::sync::OnceLock<HashMap<u32, (String, PathBuf)>> = std::sync::OnceLock::new();
    OF.get_or_init(|| {
        let mut of = HashMap::new();
        for e in script_dirs().iter().filter_map(|b| std::fs::read_dir(b).ok()).flatten().flatten() {
            let world = e.file_name().to_string_lossy().into_owned();
            let dir = e.path().join("es").join(&world);
            let Some(files) = world.starts_with("ambient_").then(|| std::fs::read_dir(dir.join(&world)).ok()).flatten() else { continue };
            for f in files.flatten() {
                let group = f.path().file_stem().and_then(|s| s.to_str()?.strip_prefix("bundle_")).and_then(|h| u32::from_str_radix(h, 16).ok());
                if let Some(group) = group {
                    of.entry(group).or_insert_with(|| (world.clone(), dir.clone()));
                }
            }
        }
        of
    })
}

/// The region (its name hash) in which `world`'s scripts begin.
pub fn start_region(world: &str) -> Option<u32> {
    let root = read(&mission_dir(world)?.join(format!("{world}.es"))).ok()?;
    let (_, args) = root.decorators.iter().find(|(d, _)| d == "start_slice")?;
    Some(hash_of(args.first()?))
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
                            .map(|a| hash_of(a))
                            .ok_or_else(|| format!("{}: no @activity_bundle", p.display()))?;
                        encounters.insert(f.stem.clone(), (group, f));
                    }
                    _ => {}
                }
            }
        }
        let mut phases = Vec::new();
        for d in &root.decls {
            // the root also declares rows and encounters of its own
            // (a patrol's one phase is written as a class of its root)
            let phase = root.decorators.iter().any(|(n, a)| n == "phase" && a.first() == Some(&d.name));
            if let Some(f) = files.remove(&d.ty).or_else(|| phase.then(|| classes.remove(&d.ty)).flatten()) {
                phases.push((d.name.clone(), f));
            }
        }
        if phases.is_empty() && !world.starts_with("ambient_") {
            return Err("no phases".to_string());
        }
        let files = || phases.iter().map(|(_, f)| f).chain(classes.values()).chain(encounters.values().map(|(_, f)| f)).chain([&root]);
        let own_members = own_members(files().collect());
        Ok(Mission { world: world.to_string(), group: hash_of(&name), root, phases, classes, encounters, own_members })
    }

    /// Only the bundles of these groups: a public area's host runs its own.
    pub fn keep(&mut self, groups: &HashSet<u32>) {
        self.encounters.retain(|_, (g, _)| groups.contains(g));
    }

    /// The rows its bundles' files name: `amb_x` is `amb_x._squad[0]`, `amb_x._objective`, ...
    fn named(&self, names: &RowNames) -> HashSet<RowKey> {
        let mut of: HashMap<u32, HashSet<&str>> = HashMap::new();
        for (g, f) in self.encounters.values() {
            of.entry(*g).or_default().extend(f.decls.iter().map(|d| d.name.as_str()));
        }
        let base = |n: &str| n.split(['.', '[']).next().unwrap_or(n).to_string();
        names.0.iter().filter(|((g, n), _)| of.get(g).is_some_and(|d| d.contains(base(n).as_str())))
            .map(|((g, _), &(kind, index))| RowKey { group: *g, kind, index }).collect()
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
    /// A row's name.
    pub fn name(&self, k: RowKey) -> Option<&str> {
        self.0.iter().find(|((g, _), v)| *g == k.group && **v == (k.kind, k.index)).map(|((_, n), _)| n.as_str())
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
    /// a player objective: its stage, its waypoint and its count
    Objective(RowKey, Objective),
    Cinematic(RowKey),
    /// an object created, destroyed or its device moved (create / destroy / set_device_position)
    Object(RowKey, ObjectOp),
    /// a squad placed; a placed squad brought back to its full number
    Place(RowKey),
    Respawn(RowKey),
    /// a squad's AI objective, its task by name, and its own bodies per cell
    SquadObjective(RowKey, RowKey),
    SquadTask(RowKey, String),
    /// set_task by the task's index in the squad's objective
    SquadTaskAt(RowKey, usize),
    SquadCounts(RowKey, Vec<i16>),
    Sequence(RowKey, SequenceOp),
    /// a trigger group's volume turned on or off
    TriggerGroup(RowKey, RowKey, bool),
    /// a squad put away: gone without a death, or killed
    SquadAway(RowKey, bool),
    /// a named squad member with a row of its own
    Member(RowKey, MemberOp),
    /// a script's change to a row taken back, after a wipe: as if nobody had touched it
    Reset(RowKey),
    /// a player trigger armed again: it reports the next time somebody is in it; or off, until it is armed again
    Rearm(RowKey),
    Disarm(RowKey),
    /// what enemies drop for a patrol's mission: they do, or no longer
    Loot(RowKey, bool),
    /// an incident of the game's own said by the host, by its name's hash (announce_incident)
    Announce(u32),
    /// a patrol's mission is done (pay_patrol_mission): what it pays, and the hash of its incident's name
    PatrolMission { reputation: i32, glimmer: i32, xp: i32, incident: Option<u32> },
    /// the phase now running: its place among the mission's, its name, the slice region the root gives it, and whether
    /// it is a darkness zone (`@hard_wipe`): nobody comes back by themselves, and all dead is a wipe
    Phase { index: usize, name: String, region: Option<String>, hard_wipe: bool },
    /// the named spawn points players come back at, in this slice set (set_respawn_point); None: the game's own choice
    RespawnPoint(Option<(i32, u32)>),
    /// the party goes to this slice set together, where no way in the world leads there (move_party)
    MoveParty(i32),
    /// the running phase begins again after a wipe; what it had made is taken back by the commands before this one
    Restarted,
    /// the activity is complete (set_activity_complete): its rewards
    Complete,
    /// the results now, the end of the activity after this many seconds (end_game)
    EndGame(f64),
}

impl Command {
    /// The row a command changes.
    fn row(&self) -> Option<RowKey> {
        match self {
            Command::Objective(k, _)
            | Command::Cinematic(k)
            | Command::Object(k, _)
            | Command::Place(k)
            | Command::Respawn(k)
            | Command::SquadObjective(k, _)
            | Command::SquadTask(k, _)
            | Command::SquadTaskAt(k, _)
            | Command::SquadCounts(k, _)
            | Command::Sequence(k, _)
            | Command::TriggerGroup(k, ..)
            | Command::SquadAway(k, _)
            | Command::Member(k, _)
            | Command::Reset(k)
            | Command::Loot(k, _)
            | Command::Disarm(k)
            | Command::Rearm(k) => Some(*k),
            _ => None,
        }
    }
}

thread_local! {
    /// The encounter or the phase whose script this thread runs (`Obj::home`); none outside the scripts.
    static WRITER: std::cell::Cell<Option<usize>> = const { std::cell::Cell::new(None) };
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum ObjectOp {
    Create,
    Destroy,
    DevicePosition(f32),
    /// make_carryable: players may pick it up
    Carryable,
    /// snap_device_position: there at once
    SnapDevice(f32),
    /// set_device_power: the device's first channel, by which a light bridge's piece is seen or not
    DevicePower(f32),
    /// everyone may use it (enable_all_players); nobody may
    Enable,
    Disable,
    /// the marker over it (set_icon, show_marker): its kind and its number; whether it is on the screen
    Icon(i64, i64),
    Marker(bool),
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum SequenceOp {
    Start,
    Stop,
    /// the mask of its switch: the highest bit is the state it takes
    Switch(u32),
}

#[derive(Debug, Clone, PartialEq)]
pub enum MemberOp {
    Place,
    /// gone without a death, or killed
    Away(bool),
    Execute(Vec<Order>),
    /// let this squad go
    Drop(RowKey),
}

/// A script's timer: it runs down from its length on the scripts' clock. At a rate below 0 it runs back up, no further
/// than its length (the Vault of Glass' spire comes apart while a plate is lost); once at 0 it stays there.
#[derive(Clone, Copy, Debug)]
pub struct Timer {
    length: f64,
    rate: f64,
    /// what was left at `at`, and whether it has run since
    then: f64,
    at: Duration,
    running: bool,
}

impl Timer {
    fn new(seconds: f64) -> Timer {
        let length = seconds.max(0.0);
        Timer { length, rate: 1.0, then: length, at: Duration::ZERO, running: false }
    }
    pub fn left(&self, now: Duration) -> f64 {
        match self.running && self.then > 0.0 {
            true => (self.then - now.saturating_sub(self.at).as_secs_f64() * self.rate).clamp(0.0, self.length),
            false => self.then,
        }
    }
    fn go(&mut self, now: Duration, running: bool) {
        (self.then, self.at) = (self.left(now), now);
        self.running = running;
    }
    fn set_rate(&mut self, now: Duration, rate: f64) {
        (self.then, self.at) = (self.left(now), now);
        self.rate = rate;
    }
}

#[derive(Default)]
pub struct World {
    pub commands: Vec<Command>,
    /// the client is in the world (its sense with entries)
    pub ready: bool,
    pub cinematics_done: HashSet<RowKey>,
    /// player trigger rows a client incident named (the player entered the volume)
    pub triggered: HashSet<RowKey>,
    /// woken scripts, (object, function): the number of its last start, and whether that run still goes on
    pub scripts: HashMap<(usize, String), (u64, bool)>,
    /// squads' live-member counts, as the client senses them
    pub squad_alive: HashMap<RowKey, i64>,
    /// squads the client has reported alive (or their dead) since they were last placed, and since when a
    /// squad's living have been 0 (on the scripts' clock)
    pub seen_alive: HashSet<RowKey>,
    pub down_since: HashMap<RowKey, Duration>,
    /// how many of a squad stand in its present firing area, as the client senses it
    pub squad_in_area: HashMap<RowKey, i64>,
    /// player monitors that ever had someone inside
    pub entered: HashSet<RowKey>,
    /// player triggers a script has armed (`reset`)
    pub armed: HashSet<RowKey>,
    /// those it has turned off since (`disable`)
    off: HashSet<RowKey>,
    /// by script path: the activity flag an object filter takes its players from, and the objects whose
    /// use goes by that flag
    pub filter_flags: HashMap<String, String>,
    pub flag_objects: HashMap<String, Vec<RowKey>>,
    pub flags_up: HashSet<String>,
    /// where the scripts sent each object's device
    pub device_positions: HashMap<RowKey, f32>,
    /// named squad members (actor rows): alive, or counted among their squad's dead
    pub members_alive: HashMap<RowKey, bool>,
    /// the members the scripts drive by their own rows, those of them that are placed, and what the client senses of
    /// their health and of whether their last orders are still being carried out
    pub own: HashSet<RowKey>,
    pub standing: HashSet<RowKey>,
    pub member_health: HashMap<RowKey, f64>,
    pub member_busy: HashMap<RowKey, bool>,
    /// members letting a squad go
    pub dropping: HashSet<RowKey>,
    /// what the scripts have made of each objective
    pub objectives: HashMap<RowKey, Objective>,
    /// squads the scripts have placed
    pub placed: HashSet<RowKey>,
    /// a squad's own bodies per cell, where a script gave them
    pub counts: HashMap<RowKey, Vec<i16>>,
    /// the objectives scripts gave each squad, in order, and the squads they gave a task
    pub given: HashMap<RowKey, Vec<RowKey>>,
    pub tasked: HashSet<RowKey>,
    /// player monitors, as the client senses them: anyone inside, and how many
    pub monitors: HashMap<RowKey, (bool, i64)>,
    /// the objects somebody carries
    pub held: HashSet<RowKey>,
    /// how often the client has reported each incident, by the hash of its name
    pub incidents: HashMap<u32, u64>,
    /// the combatants that players have killed
    pub kills: u64,
    /// the class of who last used something: 0 Titan, 1 Hunter, 2 Warlock
    pub user_class: Option<i64>,
    /// the loot rows whose enemies drop now, and how many of each were picked up since
    pub loot: HashMap<RowKey, u64>,
    /// the scripts' incident listeners, by script path: the incident, and how often it had come before
    listeners: HashMap<String, (u32, u64)>,
    /// the scripts' timers, by script path
    pub timers: HashMap<String, Timer>,
    /// when each sequence was last started, and each objective last announced (on the scripts' clock)
    pub sequences: HashMap<RowKey, Duration>,
    /// sequences a script stopped and has not started again
    pub stopped_sequences: HashSet<RowKey>,
    /// the trigger volume each trigger group turns on and off
    pub volumes: HashMap<RowKey, RowKey>,
    pub incoming: HashMap<RowKey, Duration>,
    /// objects, as the client senses them: there and not destroyed
    pub objects_alive: HashMap<RowKey, bool>,
    /// objects the scripts have made and not taken away
    pub objects_made: HashSet<RowKey>,
    /// interactable objects a player has used
    pub used: HashSet<RowKey>,
    /// the scripts' random numbers; 0 at first in the tests, so that they are the same each time
    seed: u64,
    /// when the scripts started, on real time (`start`)
    pub started: Option<Instant>,
    /// how often the party has been wiped out (the host's word): the running phase begins again at each
    pub wipes: u64,
    /// scripts started so far: each start has a number of its own
    starts: u64,
    /// since the running phase began: the rows changed, and by which scripts (an encounter's or a phase's object,
    /// `Obj::home`), and the scripts woken
    written: HashMap<RowKey, HashSet<usize>>,
    woken: HashSet<usize>,
    /// the groups of the slice sets that players are in, those of every one that some player has been in, and those that
    /// every player is in or beyond (`areas_change`)
    pub areas_now: HashSet<u32>,
    pub areas: HashSet<u32>,
    pub areas_passed: HashSet<u32>,
    /// somebody of the party is dead and not back yet
    pub somebody_down: bool,
    /// a script has ended the activity (`end_game`)
    pub over: bool,
    /// what the cues have done, each once: (sequence, verb, its mask)
    cued: HashSet<(RowKey, String, i64)>,
    pub stop: bool,
    pub finished: bool,
}

impl World {
    /// The time on the scripts' clock, where that is real time.
    pub fn now(&self) -> Duration {
        self.started.map_or(Duration::ZERO, |t| t.elapsed())
    }

    /// Ask the host for something, on behalf of the script this thread runs.
    fn push(&mut self, c: Command) {
        if let (Some(k), Some(by)) = (c.row(), WRITER.get()) {
            self.written.entry(k).or_default().insert(by);
        }
        self.commands.push(c);
    }

    /// Nothing the scripts did to a row, nor what the client said of it, holds any longer (the row itself is put back
    /// by `Command::Reset`).
    fn forget_row(&mut self, k: RowKey) {
        self.forget_squad(k);
        self.placed.remove(&k);
        self.counts.remove(&k);
        self.given.remove(&k);
        self.tasked.remove(&k);
        self.standing.remove(&k);
        self.members_alive.remove(&k);
        self.member_health.remove(&k);
        self.member_busy.remove(&k);
        self.dropping.remove(&k);
        self.sequences.remove(&k);
        self.stopped_sequences.remove(&k);
        self.objects_made.remove(&k);
        self.objects_alive.remove(&k);
        self.device_positions.remove(&k);
        self.held.remove(&k);
        self.used.remove(&k);
        self.cinematics_done.remove(&k);
    }

    /// A number below `n` (SplitMix64).
    fn random(&mut self, n: u64) -> u64 {
        self.seed = self.seed.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let z = (self.seed ^ self.seed >> 30).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        let z = (z ^ z >> 27).wrapping_mul(0x94D0_49BB_1331_11EB);
        (z ^ z >> 31) % n
    }

    /// A combatant killed by a player.
    pub fn killed(&mut self) {
        self.kills += 1;
    }

    /// The client reports a pickup, and `has` whether that names this identifier: it counts for the loot rows that drop now.
    pub fn picked_up(&mut self, has: impl Fn(u32) -> bool) -> Vec<RowKey> {
        let of: Vec<RowKey> = self.loot.keys().filter(|k| crate::sensor::loot_identifier(**k).is_some_and(&has)).copied().collect();
        for k in &of {
            *self.loot.entry(*k).or_default() += 1;
        }
        of
    }

    /// How many bodies the squad's placement and its members' own ask for.
    pub fn asked_for(&self, k: RowKey) -> i64 {
        let members = crate::squads::members(k);
        let own = members.iter().filter(|(m, _)| self.own.contains(m)).fold(0, |o, (_, cell)| o | 1u8 << cell);
        let squad = crate::squads::Squad { counts: self.counts.get(&k).cloned(), generation: 1, own, ..Default::default() };
        let bodies = crate::squads::cells(k).filter(|_| self.placed.contains(&k)).map_or(0, |c| squad.wanted(c).iter().map(|n| *n as i64).sum());
        bodies + members.iter().filter(|(m, _)| self.standing.contains(m)).count() as i64
    }

    /// The players are in other slice sets: `now` the groups that these load, `passed` those that each player is in or
    /// beyond (it shrinks when somebody goes back).
    pub fn areas_change(&mut self, now: HashSet<u32>, passed: HashSet<u32>) {
        self.areas.extend(&now);
        (self.areas_now, self.areas_passed) = (now, passed);
    }

    /// What was sensed of the squad before no longer says how many are alive.
    fn forget_squad(&mut self, k: RowKey) {
        self.squad_alive.remove(&k);
        self.seen_alive.remove(&k);
        self.down_since.remove(&k);
        self.squad_in_area.remove(&k);
    }

    /// Place a member by its own row. One that stands stays as it is, unless its squad is brought back (`again`).
    fn place_member(&mut self, m: RowKey, again: bool) {
        if self.standing.contains(&m) && self.members_alive.get(&m) != Some(&false) && !again {
            return;
        }
        self.standing.insert(m);
        self.members_alive.remove(&m);
        self.member_health.remove(&m);
        self.member_busy.remove(&m);
        self.dropping.remove(&m);
        if let Some((squad, _)) = crate::squads::member(m) {
            self.forget_squad(squad);
        }
        self.push(Command::Member(m, MemberOp::Place));
    }

    /// A member's body is put away.
    fn member_gone(&mut self, m: RowKey) {
        self.standing.remove(&m);
        self.members_alive.insert(m, false);
        self.member_health.insert(m, 0.0);
        self.member_busy.insert(m, false);
        self.dropping.remove(&m);
    }

    /// The members of a squad that have rows of their own.
    fn own_of(&self, squad: RowKey) -> Vec<RowKey> {
        let mut m: Vec<RowKey> = crate::squads::members(squad).into_iter().map(|(m, _)| m).filter(|m| self.own.contains(m)).collect();
        m.sort();
        m
    }

    /// The client's report of a squad: how many live (None: not known), at `now` on the scripts' clock.
    pub fn report_squad(&mut self, k: RowKey, alive: Option<i64>, now: Duration) {
        match alive {
            Some(n) => {
                self.squad_alive.insert(k, n);
                // the count is the wanted less the dead, so 0 says that somebody was there and died
                self.seen_alive.insert(k);
                if n > 0 {
                    self.down_since.remove(&k);
                } else {
                    self.down_since.entry(k).or_insert(now);
                }
            }
            None => {
                self.squad_alive.remove(&k);
                self.down_since.remove(&k);
            }
        }
    }
}

pub type Shared = Arc<Mutex<World>>;

/// Where scripts run: their clock, and what they ask as they go. The host's is `Live`; the audit of
/// every mission (audit.rs) has its own, whose time runs as fast as the scripts allow.
pub trait Stage: Send + Sync {
    /// The time since the scripts started.
    fn now(&self) -> Duration;
    /// A script thread waits for the next tick.
    fn tick(&self);
    /// A script thread waits until `until`.
    fn sleep(&self, until: Duration, stopped: &dyn Fn() -> bool) {
        while self.now() < until && !stopped() {
            self.tick();
        }
    }
    /// A script thread starts (called by the thread that starts it) and ends.
    fn enter(&self) {}
    fn leave(&self) {}
    /// A script asked whether this row (a trigger, a used object, ...) has happened.
    fn asked(&self, _row: RowKey) {}
    /// A script asked whether players have been in the area of this group.
    fn asked_for_area(&self, _group: u32) {}
    /// A script waits on something not known, for these reasons. True lets it go on as if the
    /// answer were yes: only an audit does that, to see what comes after.
    fn holds(&self, _on: &str, _why: &BTreeSet<String>) -> bool {
        false
    }
    /// A command with no known effect, a declared row that does not exist, a script that stopped.
    fn noted(&self, _what: &str) {}
}

/// What the scripts knew when a phase began, to begin it again with.
struct Before {
    triggered: HashSet<RowKey>,
    armed: HashSet<RowKey>,
    entered: HashSet<RowKey>,
    timers: HashMap<String, Timer>,
    listeners: HashMap<String, (u32, u64)>,
    flags_up: HashSet<String>,
}

impl Before {
    /// The phase begins now: what is changed from here on is its own.
    fn of(w: &mut World) -> Before {
        w.written.clear();
        w.woken.clear();
        Before {
            triggered: w.triggered.clone(),
            armed: w.armed.clone(),
            entered: w.entered.clone(),
            timers: w.timers.clone(),
            listeners: w.listeners.clone(),
            flags_up: w.flags_up.clone(),
        }
    }
}

/// Real time.
struct Live(Instant);

impl Stage for Live {
    fn now(&self) -> Duration {
        self.0.elapsed()
    }
    fn tick(&self) {
        std::thread::sleep(TICK);
    }
}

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
    /// what a `command_script` function gives a member to do
    Orders(Vec<Order>),
}

struct Obj {
    /// the file whose functions it has: "phase:<i>", "class:<name>", "enc:<name>"
    file: (u8, String),
    fields: HashMap<String, V>,
    /// the encounter or the phase it belongs to: itself, or what declares it
    home: usize,
}

/// What a script held on something unknown does next.
enum Hold {
    Again,
    GoOn,
    Stop,
}

enum Flow {
    Next,
    /// out of the loop
    Break,
    Return(V),
    /// the condition being evaluated depends on something unknown
    Unknown,
    Stop,
}

pub struct Run {
    mission: Arc<Mission>,
    names: Arc<RowNames>,
    world: Shared,
    /// every script object, shared by the mission's threads (a woken script runs on its own)
    objs: Arc<Mutex<Vec<Obj>>>,
    holding: HashSet<String>,
    stage: Arc<dyn Stage>,
    /// what made the condition now being evaluated unknown
    why: BTreeSet<String>,
    /// evaluating a wait's condition: an `if` on something unknown then makes the condition unknown
    /// (the wait asks again, and its timeout runs) instead of holding inside it
    asking: bool,
    /// the woken script this thread runs, and which start of it: a later start or a kill ends it
    me: Option<((usize, String), u64)>,
    /// the wipes when the mission's own thread began the phase it runs: one more ends it
    wipes: u64,
    /// the encounter or the phase whose objects are being made
    building: Option<usize>,
    /// the orders in this thread's `c_command_script` objects, by script path, and those of the `command_script`
    /// function now running
    orders: HashMap<String, Vec<Order>>,
    writing: Option<Vec<Order>>,
}

pub const TICK: Duration = Duration::from_millis(100);
/// A trigger volume row's kind.
const TRIGGER_VOLUME: u8 = 58;

/// How long an objective stays announced before it can go active. Bungie's own objective classes (alpha,
/// `kill_squad_objective` and its siblings, `objective_begin`) set it incoming, sleep 2.0 s, then play its
/// incoming sequence and wait for that. D1 Reimagined's classes leave the sleep out, and nearly every incoming
/// sequence has nothing to play: without this the banner would be replaced in the tick it is sent.
const INCOMING: Duration = Duration::from_secs(2);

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
            let id = objs.len();
            objs.push(Obj { file, fields: HashMap::new(), home: self.building.unwrap_or(id) });
            id
        };
        let outer = self.building.replace(self.building.unwrap_or(id));
        for d in decls {
            let path = if prefix.is_empty() { d.name.clone() } else { format!("{prefix}.{}", d.name) };
            if let Some(e) = &d.init {
                let mut l = HashMap::new();
                let v = self.eval(id, &mut l, e).unwrap_or(V::Unknown);
                self.set_field(id, d.name, v);
                continue;
            }
            if let Some(n) = d.count {
                let zero = match d.ty.as_str() {
                    "bool" => Some(V::Bool(false)),
                    "int" | "float" => Some(V::Num(0.0)),
                    _ => None,
                };
                if let Some(z) = zero {
                    self.set_field(id, d.name, V::List(vec![z; n]));
                    continue;
                }
                let items = (0..n).map(|i| self.bind_one(&d.ty, &format!("{path}[{i}]"), group)).collect();
                self.set_field(id, d.name, V::List(items));
                continue;
            }
            let v = self.bind_one(&d.ty, &path, group);
            // The volume a trigger group turns on: the one it is declared with, or (an inference: the packages name
            // none) the one of its own name, as `tg_moon_m5_climax_so` has a `sv_moon_m5_climax_so` beside it.
            if let V::Row(ty, _, Some(key)) = &v {
                let volume = d.bind.clone().or_else(|| d.name.strip_prefix("tg_").map(|n| format!("sv_{n}"))).filter(|_| ty == "trigger_group");
                let volume = volume.and_then(|n| self.names.find(group, &format!("{}{n}", path.strip_suffix(d.name.as_str())?)));
                if let Some(volume) = volume.filter(|k| k.kind == TRIGGER_VOLUME) {
                    self.world.lock().unwrap().volumes.insert(*key, volume);
                }
            }
            self.set_field(id, d.name, v);
        }
        // the engine calls a file's user_import when it binds it
        if let Err(e) = self.call_func(id, "user_import", Vec::new()) {
            warn!("script: {prefix}: user_import: {e}");
            self.stage.noted(&format!("stopped: {prefix}: user_import: {e}"));
        }
        self.building = outer;
        id
    }

    /// Make an encounter's or a phase's object anew, in its own place: others hold it by that.
    fn rebuild(&mut self, o: usize, group: u32, prefix: &str) {
        let file = self.objs.lock().unwrap()[o].file.clone();
        let outer = self.building.replace(o);
        let new = self.instantiate(file, group, prefix);
        self.building = outer;
        let mut objs = self.objs.lock().unwrap();
        objs[o].fields = std::mem::take(&mut objs[new].fields);
    }

    /// The party was wiped out: the running phase, and every encounter whose scripts were woken or changed anything since
    /// it began, begin again from nothing. What those made since is taken back. The root and the encounters that only
    /// answered (their functions called by others) keep what they know, by which scripts count their tries: so D1
    /// Reimagined's scripts expect it (`enc_raid_bridge.es`, `arena_champion_l35_sequences.es`).
    fn begin_again(&mut self, root: usize, phase: usize, name: &str, before: &Before) {
        let homes: Vec<usize> = self.objs.lock().unwrap().iter().map(|o| o.home).collect();
        let used: BTreeSet<usize> = {
            let mut w = self.world.lock().unwrap();
            let used = w.written.values().flatten().chain(&w.woken).copied().chain([phase]).filter(|h| *h != root).collect::<BTreeSet<_>>();
            w.scripts.retain(|(o, _), _| !used.contains(&homes[*o]));
            used
        };
        // (a script notices that it is over at its next line)
        self.stage.tick();
        self.stage.tick();
        {
            let mut w = self.world.lock().unwrap();
            let mut rows: Vec<RowKey> = w.written.iter().filter(|(_, by)| by.iter().any(|b| used.contains(b))).map(|(k, _)| *k).collect();
            rows.sort();
            for k in rows {
                w.forget_row(k);
                w.commands.push(Command::Reset(k));
            }
            let mut fired: Vec<RowKey> = w.triggered.difference(&before.triggered).copied().collect();
            fired.sort();
            for k in fired {
                w.commands.push(Command::Rearm(k));
            }
            w.triggered.clone_from(&before.triggered);
            w.armed.clone_from(&before.armed);
            w.entered.clone_from(&before.entered);
            w.timers.clone_from(&before.timers);
            w.listeners.clone_from(&before.listeners);
            w.flags_up.clone_from(&before.flags_up);
            w.written.clear();
            w.woken.clear();
        }
        info!("script: phase {name} begins again after a wipe, with {} encounters", used.len() - 1);
        let mission = self.mission.clone();
        for &o in &used {
            let file = self.objs.lock().unwrap()[o].file.clone();
            if file.0 != 2 {
                self.rebuild(o, mission.group, name);
                continue;
            }
            self.rebuild(o, mission.encounters[&file.1].0, "");
            let inside: Vec<usize> = self.objs.lock().unwrap().iter().enumerate().skip(homes.len()).filter(|(_, x)| x.home == o && x.file.0 == 1).map(|(i, _)| i).collect();
            for i in [o].into_iter().chain(inside) {
                self.wake_startup(i);
            }
        }
    }

    /// `x.import_only_bind(row)`: an interactable is the object it is bound to (its script calls act on
    /// that object's row). An activity flag and a use listener go by the identifier of an object's definition
    /// (`0x0AA54CC0`), so that a button and its objective share one flag; a flag bound to a plain name stays its
    /// own (all the buttons of a mission are given the same name). Other types' rows have their own definition,
    /// which names what they bind.
    fn import_only_bind(&mut self, obj: usize, locals: &mut HashMap<String, V>, target: &Expr, to: V) -> Result<(), String> {
        let object = if let V::Row(_, _, key) = to { Some(key) } else { None };
        let id = if let V::Str(s) = &to { Some(s.clone()) } else { None };
        let bound = |v: V| match (v, object) {
            (V::Row(ty, path, _), _) if ty == "activity_flag" => {
                let shared = id.as_ref().filter(|s| s.starts_with("0x")).map(|s| s.to_lowercase());
                V::Row(ty, shared.unwrap_or(path), None)
            }
            (V::Row(ty, path, _), _) if ty == "interactable_incident_listener" => {
                V::Row(ty, id.as_ref().map_or(path, |s| format!("0x{:08x}", hash_of(s))), None)
            }
            (V::Row(ty, path, _), Some(key)) if ty == "interactable" => V::Row(ty, path, key),
            (v, _) => v,
        };
        match target {
            Expr::Name(n) => {
                let v = self.field(obj, n).ok_or_else(|| format!("unknown name {n}"))?;
                self.set_field(obj, n.clone(), bound(v));
            }
            Expr::Index(l, i) => {
                let Expr::Name(n) = &**l else { return Err(format!("import_only_bind on {target:?}")) };
                let i = match self.eval(obj, locals, i)? {
                    V::Num(i) => i as usize,
                    i => return Err(format!("index {i:?}")),
                };
                let Some(V::List(mut items)) = self.field(obj, n) else { return Err(format!("{n} is no list")) };
                let v = items.get(i).cloned().ok_or_else(|| format!("index {i} of {} items", items.len()))?;
                items[i] = bound(v);
                self.set_field(obj, n.clone(), V::List(items));
            }
            t => return Err(format!("import_only_bind on {t:?}")),
        }
        Ok(())
    }

    fn bind_one(&mut self, ty: &str, path: &str, group: u32) -> V {
        {
            let d = Decl { ty: ty.to_string(), name: path.rsplit('.').next().unwrap_or(path).to_string(), bind: None, count: None, init: None };
            let v = if let Some(i) = self.mission.phases.iter().position(|(n, f)| n == path && f.stem == d.ty) {
                V::Obj(self.instantiate((0, i.to_string()), group, path))
            } else if self.mission.classes.contains_key(&d.ty) {
                V::Obj(self.instantiate((1, d.ty.clone()), group, path))
            } else if d.ty == "encounter_handle" {
                match self.mission.encounters.get(&d.name).map(|(g, _)| *g) {
                    // one encounter, whichever phases hold it: what one phase starts another waits for
                    Some(g) => V::Obj(self.encounter(&d.name, g)),
                    // the world's own file, which is the root
                    None if d.name == self.mission.world => self.objs.lock().unwrap().iter().position(|o| o.file.0 == 3).map_or(V::Nil, V::Obj),
                    None => {
                        warn!("script: {path}: no encounter file {}", d.name);
                        V::Nil
                    }
                }
            } else {
                // some worlds' phase objectives are rows without the phase's name in front
                let key = self
                    .names
                    .find(group, path)
                    .or_else(|| self.names.find(group, path.split_once('.')?.1))
                    // an element of a row array (`sq_far_mid_aco[0]`), written as a name of its own
                    .or_else(|| {
                        let (array, n) = path.rsplit_once('_').filter(|(_, n)| n.parse::<u8>().is_ok())?;
                        self.names.find(group, &format!("{array}[{n}]"))
                    });
                // an interactable is bound to its object by the script (user_import); an activity flag is
                // the script's own (players_with_flag)
                if key.is_none() && !matches!(d.ty.as_str(), "trigger_volume" | "interactable" | "activity_flag" | "interactable_incident_listener" | "kill_incident_listener" | "string_hash" | "int" | "objective_timer" | "c_command_script" | "incident_listener") {
                    info!("script: {path} ({}) has no row", d.ty);
                    self.stage.noted(&format!("no row: {} {path}", d.ty));
                }
                if let Some(k) = key.filter(|k| k.kind == crate::sensor::kind::ACTOR && self.mission.own_members.contains(&d.name)) {
                    self.world.lock().unwrap().own.insert(k);
                }
                V::Row(d.ty.clone(), path.to_string(), key)
            };
            v
        }
    }

    /// The mission's one object for an encounter file.
    fn encounter(&mut self, name: &str, group: u32) -> usize {
        let file = (2, name.to_string());
        let found = self.objs.lock().unwrap().iter().position(|o| o.file == file);
        found.unwrap_or_else(|| {
            let outer = self.building.take();
            let o = self.instantiate(file, group, "");
            self.building = outer;
            o
        })
    }

    /// Start the @startup scripts of an object's file.
    fn wake_startup(&mut self, o: usize) {
        let starts: Vec<String> = self.file(o).funcs.iter().filter(|x| x.is_script && x.decorators.iter().any(|d| d == "startup")).map(|x| x.name.clone()).collect();
        for s in starts {
            self.script_method(o, &s, "wake");
        }
    }

    fn field(&self, o: usize, n: &str) -> Option<V> {
        self.objs.lock().unwrap()[o].fields.get(n).cloned()
    }

    fn set_field(&self, o: usize, n: String, v: V) {
        self.objs.lock().unwrap()[o].fields.insert(n, v);
    }

    /// Statements typed while the mission runs (research, D1B_SCRIPT_CONSOLE=<file>): each line that is added to the file,
    /// `<encounter or phase>: <statement>`, runs as one of that file's own, and what it gives is logged. So a test can
    /// place, kill or move what it cannot get to, and nothing else in the scripts has to change for it.
    fn console(mut self, path: PathBuf, root: usize) {
        let mut read = std::fs::read_to_string(&path).map_or(0, |t| t.len());
        loop {
            std::thread::sleep(Duration::from_millis(300));
            if self.world.lock().unwrap().stop {
                return;
            }
            let Ok(text) = std::fs::read_to_string(&path) else { continue };
            // (up to the last whole line)
            let end = text.rfind('\n').map_or(0, |i| i + 1);
            let new = text.get(read..end).unwrap_or("").to_string();
            read = end;
            for line in new.lines() {
                let Some((name, statement)) = line.split_once(':') else { continue };
                let object = match self.mission.encounters.get(name).map(|(g, _)| *g) {
                    Some(g) => Some(self.encounter(name, g)),
                    None => match self.field(root, name) {
                        Some(V::Obj(o)) => Some(o),
                        _ => (name == "root").then_some(root),
                    },
                };
                let Some(o) = object else {
                    warn!("script console: no encounter or phase {name}");
                    continue;
                };
                self.wipes = self.world.lock().unwrap().wipes;
                WRITER.set(Some(self.objs.lock().unwrap()[o].home));
                let said = lex(statement.trim()).and_then(|t| match simple(&t)? {
                    Stmt::Expr(e) => self.eval(o, &mut HashMap::new(), &e).map(|v| show(&v)),
                    st => self.exec(o, &mut HashMap::new(), &[st]).map(|_| "done".into()),
                });
                info!("script console: {line} -> {said:?}");
            }
        }
    }

    /// The same mission's runner for another thread: shared objects, its own notes.
    fn fork(&self) -> Run {
        Run { mission: self.mission.clone(), names: self.names.clone(), world: self.world.clone(), objs: self.objs.clone(), holding: HashSet::new(), stage: self.stage.clone(), why: BTreeSet::new(), asking: false, me: None, wipes: 0, building: None, orders: HashMap::new(), writing: None }
    }

    /// `script` functions of an object's file, by name.
    fn is_script(&self, o: usize, n: &str) -> bool {
        self.file(o).funcs.iter().any(|f| f.name == n && f.is_script)
    }

    fn stopped(&self) -> bool {
        let w = self.world.lock().unwrap();
        w.stop
            || match &self.me {
                Some((id, run)) => w.scripts.get(id) != Some(&(*run, true)),
                None => w.wipes != self.wipes,
            }
    }

    fn command(&self, c: Command) {
        self.world.lock().unwrap().push(c);
    }

    fn call_func(&mut self, obj: usize, name: &str, args: Vec<V>) -> Result<Option<V>, String> {
        let Some(f) = self.file(obj).funcs.iter().find(|f| f.name == name).cloned() else { return Ok(None) };
        let mut locals: HashMap<String, V> = f.params.iter().cloned().zip(args).collect();
        if f.is_orders {
            let outer = self.writing.replace(Vec::new());
            let run = self.exec(obj, &mut locals, &f.body);
            let orders = std::mem::replace(&mut self.writing, outer).unwrap_or_default();
            run?;
            return Ok(Some(V::Orders(orders)));
        }
        match self.exec(obj, &mut locals, &f.body)? {
            Flow::Return(v) => Ok(Some(v)),
            Flow::Unknown => Ok(Some(V::Unknown)),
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
                Stmt::Break => return Ok(Flow::Break),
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
                Stmt::Local(n, e) => {
                    let v = self.eval(obj, locals, e)?;
                    locals.insert(n.clone(), v);
                }
                Stmt::AssignField(o, field, e) => {
                    let V::Obj(o) = self.eval(obj, locals, o)? else { return Err(format!("{field} of something that is no script object")) };
                    let v = self.eval(obj, locals, e)?;
                    self.set_field(o, field.clone(), v);
                }
                Stmt::AssignItem(list, i, e) => {
                    let Some(V::List(mut items)) = self.lookup(obj, locals, list) else { return Err(format!("{list} is no list")) };
                    let V::Num(i) = self.eval(obj, locals, i)? else { return Err(format!("item of {list}: not a number")) };
                    let v = self.eval(obj, locals, e)?;
                    let n = items.len();
                    // one past the end adds an item (`sent = []`, then sent[0] = 0, sent[1] = 0, ...)
                    match items.get_mut(i as usize) {
                        Some(item) => *item = v,
                        None if i as usize == n => items.push(v),
                        None => return Err(format!("item {i} of {list}, which has {n}")),
                    }
                    if locals.contains_key(list) {
                        locals.insert(list.clone(), V::List(items));
                    } else {
                        self.set_field(obj, list.clone(), V::List(items));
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
                                None if self.asking => return Ok(Flow::Unknown),
                                None => match self.hold(&format!("if {c:?}")) {
                                    Hold::Again => {}
                                    Hold::Stop => return Ok(Flow::Stop),
                                    Hold::GoOn => {
                                        taken = Some(b);
                                        break 'arms;
                                    }
                                },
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
                            Flow::Break => break,
                            f => return Ok(f),
                        }
                    }
                }
                Stmt::While(c, b) => loop {
                    match self.truth(obj, locals, c)? {
                        Some(true) => match self.exec(obj, locals, b)? {
                            Flow::Next => {}
                            Flow::Break => break,
                            f => return Ok(f),
                        },
                        Some(false) => break,
                        None if self.asking => return Ok(Flow::Unknown),
                        None => match self.hold(&format!("while {c:?}")) {
                            Hold::Again => {}
                            Hold::Stop => return Ok(Flow::Stop),
                            Hold::GoOn => break,
                        },
                    }
                },
            }
        }
        Ok(Flow::Next)
    }

    /// Wait a tick because `what` is not known yet.
    fn hold(&mut self, what: &str) -> Hold {
        if self.holding.insert(what.to_string()) {
            info!("script: holds on {what} (not known: {:?})", self.why);
        }
        if self.stage.holds(what, &self.why) {
            return Hold::GoOn;
        }
        self.stage.tick();
        if self.stopped() {
            Hold::Stop
        } else {
            Hold::Again
        }
    }

    fn truth(&mut self, obj: usize, locals: &mut HashMap<String, V>, e: &Expr) -> Result<Option<bool>, String> {
        if !self.asking {
            self.why.clear();
        }
        Ok(truthy(&self.eval(obj, locals, e)?))
    }

    /// A wait's condition, now.
    fn ask(&mut self, obj: usize, locals: &mut HashMap<String, V>, e: &Expr) -> Result<Option<bool>, String> {
        self.why.clear();
        let outer = std::mem::replace(&mut self.asking, true);
        let v = self.truth(obj, locals, e);
        self.asking = outer;
        v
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
            // an encounter by its file's name, from a file that does not declare it
            n if self.mission.encounters.contains_key(n) => {
                let file = (2, n.to_string());
                self.objs.lock().unwrap().iter().position(|o| o.file == file).map(V::Obj)
            }
            "c_lifetime_script_utilities" => Some(V::Native("lifetime_utils")),
            "c_player_script_utilities" => Some(V::Native("player_utils")),
            "mathlib" => Some(V::Native("mathlib")),
            "e_activity_lifetime_state" => Some(V::Native("e_activity_lifetime_state")),
            "e_command_script_state" => Some(V::Native("e_command_script_state")),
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
                    V::Native("e_command_script_state") => V::Enum("e_command_script_state", name.clone()),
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
                    if self.writing.is_some() && ORDERS.contains(&n.as_str()) {
                        let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                        if let Some(o) = self.order(n, &a) {
                            self.writing.get_or_insert_default().push(o);
                        }
                        return Ok(V::Nil);
                    }
                    match n.as_str() {
                        "sleep_until" | "sleep_until_timeout" => {
                            let limit = if n == "sleep_until_timeout" {
                                match args.get(1).map(|a| self.eval(obj, locals, a)).transpose()? {
                                    Some(V::Num(s)) => Some(self.stage.now() + Duration::from_secs_f64(s)),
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
                                match self.ask(obj, locals, c)? {
                                    Some(true) => return Ok(V::Bool(true)),
                                    v => {
                                        if limit.is_some_and(|t| self.stage.now() >= t) {
                                            return Ok(V::Bool(false));
                                        }
                                        if v.is_none() && limit.is_none() {
                                            if let Hold::GoOn = self.hold(&format!("sleep_until {c:?}")) {
                                                return Ok(V::Bool(true));
                                            }
                                        } else {
                                            self.stage.tick();
                                        }
                                    }
                                }
                            }
                        }
                        "sleep" => {
                            if let Some(V::Num(s)) = args.first().map(|a| self.eval(obj, locals, a)).transpose()? {
                                let until = self.stage.now() + Duration::from_secs_f64(s);
                                self.stage.sleep(until, &|| self.stopped());
                            }
                            return Ok(V::Nil);
                        }
                        "print" => {
                            let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                            info!("script: print {}", a.iter().map(show).collect::<Vec<_>>().join(" "));
                            return Ok(V::Nil);
                        }
                        // range(from, to), as Python's
                        "range" => {
                            let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                            let (from, to) = match a[..] {
                                [V::Num(to)] => (0, to as i64),
                                [V::Num(from), V::Num(to)] => (from as i64, to as i64),
                                _ => return Err(format!("range({a:?})")),
                            };
                            return Ok(V::List((from..to).map(|i| V::Num(i as f64)).collect()));
                        }
                        "len" => {
                            let v = args.first().map(|x| self.eval(obj, locals, x)).transpose()?;
                            let Some(V::List(l)) = v else { return Err("len of what is no list".to_string()) };
                            return Ok(V::Num(l.len() as f64));
                        }
                        // the root, which holds the phases
                        "get_outer" => return Ok(self.objs.lock().unwrap().iter().position(|o| o.file.0 == 3).map_or(V::Nil, V::Obj)),
                        // a checkpoint, kept by the original servers; there is none here
                        "insertion_point" => {
                            self.stage.noted("insertion_point");
                            return Ok(V::Nil);
                        }
                        "set_activity_complete" => {
                            info!("script: the activity is complete");
                            self.command(Command::Complete);
                            return Ok(V::Nil);
                        }
                        _ => {}
                    }
                    // a function of this object's file
                    if !locals.contains_key(n) && self.field(obj, n).is_none() {
                        let a: Vec<V> = args.iter().map(|x| self.eval(obj, locals, x)).collect::<Result<_, _>>()?;
                        if !self.file(obj).funcs.iter().any(|f| &f.name == n) {
                            if let Some(v) = self.patrol_function(n, &a) {
                                return Ok(v);
                            }
                        }
                        let done = self.call_func(obj, n, a)?;
                        // an order that is not known leaves the others to be carried out
                        if done.is_none() && self.writing.is_some() {
                            self.note(&format!("order {n}"));
                            return Ok(V::Nil);
                        }
                        return done.ok_or_else(|| format!("unknown function {n}"));
                    }
                }
                let Expr::Attr(target, method) = &**f else { return Err(format!("call of {f:?}")) };
                if method == "import_only_bind" {
                    let to = self.eval(obj, locals, args.first().ok_or("import_only_bind of nothing")?)?;
                    self.import_only_bind(obj, locals, target, to)?;
                    return Ok(V::Nil);
                }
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

    /// What a patrol's scripts ask of the host by plain functions (D1 Reimagined's `patrol_*`). None: no such function.
    fn patrol_function(&mut self, n: &str, a: &[V]) -> Option<V> {
        let num = |i: usize| if let Some(V::Num(n)) = a.get(i) { Some(*n) } else { None };
        let count = |r: &Run, name: &str| V::Num(r.world.lock().unwrap().incidents.get(&hash_of(name)).copied().unwrap_or(0) as f64);
        Some(match n {
            // since the scripts began, the whole fireteam's
            "enemy_kills" => V::Num(self.world.lock().unwrap().kills as f64),
            "emotes" => count(self, "emote"),
            "orbs_made" => count(self, "player_created_orb"),
            // the client's own incident for its Abandon (its name is not known)
            "missions_dropped" => count(self, "0x099bdf0c"),
            "user_class" => V::Num(self.world.lock().unwrap().user_class.unwrap_or(-1) as f64),
            "random_range" => {
                let (from, to) = (num(0)?, num(1)?);
                V::Num(from + self.world.lock().unwrap().random((to - from) as u64 + 1) as f64)
            }
            "announce_incident" => {
                self.command(Command::Announce(num(0)? as u32));
                V::Nil
            }
            "pay_patrol_mission" => {
                let part = |i| num(i).unwrap_or(0.0) as i32;
                info!("script: a patrol mission is done");
                self.command(Command::PatrolMission { reputation: part(0), glimmer: part(1), xp: part(2), incident: num(3).map(|h| h as u32) });
                V::Nil
            }
            _ => return None,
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
            // the slice set, and the name the game's own spawn points there have (or its hash)
            ("lifetime_sensor", "set_respawn_point") => {
                match a {
                    [V::Num(set), V::Str(name)] => self.command(Command::RespawnPoint(Some((*set as i32, hash_of(name))))),
                    _ => self.note(&format!("{n}.{method}({a:?})")),
                }
                V::Nil
            }
            ("lifetime_sensor", "move_party") => {
                match a {
                    [V::Num(set)] => self.command(Command::MoveParty(*set as i32)),
                    _ => self.note(&format!("{n}.{method}({a:?})")),
                }
                V::Nil
            }
            ("lifetime_sensor", "clear_respawn_point") => {
                self.command(Command::RespawnPoint(None));
                V::Nil
            }
            ("lifetime_sensor", "end_game") => {
                let after = if let Some(V::Num(s)) = a.first() { *s } else { 0.0 };
                self.world.lock().unwrap().over = true;
                self.command(Command::EndGame(after));
                V::Nil
            }
            // a script has called end_game()
            ("lifetime_sensor", "is_over") => V::Bool(self.world.lock().unwrap().over),
            // from the first number up to the second, with it or without it
            ("mathlib", "random_int_inclusive" | "random_int_never_highest_value") => match a[..] {
                [V::Num(from), V::Num(to)] => {
                    let n = (to - from) as i64 + (method == "random_int_inclusive") as i64;
                    V::Num(from + self.world.lock().unwrap().random(n.max(1) as u64) as f64)
                }
                _ => {
                    self.note(&format!("{n}.{method}({a:?})"));
                    V::Unknown
                }
            },
            ("player_utils", "all_players_are_ready") => V::Bool(self.world.lock().unwrap().ready),
            _ => {
                self.note(&format!("{n}.{method}"));
                V::Unknown
            }
        }
    }

    /// A `script` function used as an object: `wake` starts it on its own thread (once while it runs), `restart`
    /// from the beginning, `kill` ends it; `is_running` and `is_finished` (started, and over) ask.
    fn script_method(&mut self, o: usize, name: &str, method: &str) -> V {
        let id = (o, name.to_string());
        match method {
            "wake" | "start" | "restart" => {
                let home = self.objs.lock().unwrap()[o].home;
                let start = {
                    let mut w = self.world.lock().unwrap();
                    if method != "restart" && w.scripts.get(&id).is_some_and(|s| s.1) {
                        return V::Nil;
                    }
                    w.starts += 1;
                    let start = w.starts;
                    w.scripts.insert(id.clone(), (start, true));
                    w.woken.insert(home);
                    start
                };
                info!("script: {name} wakes");
                let mut run = self.fork();
                run.me = Some((id, start));
                self.stage.enter();
                let name = name.to_string();
                std::thread::Builder::new()
                    .name(format!("script {name}"))
                    .spawn(move || {
                        WRITER.set(Some(home));
                        if let Err(e) = run.call_func(o, &name, Vec::new()) {
                            warn!("script: {name} stopped: {e}");
                            run.stage.noted(&format!("stopped: {name}: {e}"));
                        } else {
                            info!("script: {name} finished");
                        }
                        if let Some(s) = run.world.lock().unwrap().scripts.get_mut(&(o, name)).filter(|s| s.0 == start) {
                            s.1 = false;
                        }
                        run.stage.leave();
                    })
                    .expect("script thread");
                V::Nil
            }
            "kill" => {
                if let Some(s) = self.world.lock().unwrap().scripts.get_mut(&id) {
                    s.1 = false;
                }
                V::Nil
            }
            "is_running" => V::Bool(self.world.lock().unwrap().scripts.get(&id).is_some_and(|s| s.1)),
            "is_finished" => V::Bool(self.world.lock().unwrap().scripts.get(&id).is_some_and(|s| !s.1)),
            m => {
                self.note(&format!("script.{m}"));
                V::Unknown
            }
        }
    }

    /// A native asked for something this host has no answer to, or no known way to do.
    fn note(&mut self, what: &str) {
        self.why.insert(what.to_string());
        self.stage.noted(what);
        if self.holding.insert(format!("native {what}")) {
            info!("script: {what}: no known effect; does nothing (predicates answer unknown)");
        }
    }

    /// Change an objective and send it: always for a new stage (`resend`), else only what the client would show anew.
    fn set_objective(&mut self, k: RowKey, change: impl FnOnce(&mut Objective), resend: bool) {
        let mut w = self.world.lock().unwrap();
        let o = w.objectives.entry(k).or_default();
        let was = *o;
        change(o);
        let now = *o;
        drop(w);
        if resend || (now != was && now.shown()) {
            self.command(Command::Objective(k, now));
        }
    }

    /// An objective's waypoint and its counter (crate::objectives).
    fn objective_part(&mut self, path: &str, k: RowKey, m: &str, a: &[V]) -> V {
        let row = |v: Option<&V>| if let Some(V::Row(_, _, key)) = v { *key } else { None };
        match m {
            "nav_point_activate" | "nav_point_activate_with_fallback" => {
                // with a fallback the first is the row to follow (a squad, an object, a binding to one)
                let nav = row(a.last()).filter(|n| n.kind == crate::objectives::NAV_POINT);
                let target = if m == "nav_point_activate" { nav } else { row(a.first()).or(nav) };
                let Some(target) = target else {
                    warn!("script: {path}.{m}({a:?}): no such row");
                    return V::Nil;
                };
                info!("script: {path}.{m} {}/{}", target.kind, target.index);
                self.set_objective(k, |o| o.waypoint = Some(Waypoint { target, nav }), false);
                V::Nil
            }
            "nav_point_clear" => {
                self.set_objective(k, |o| o.waypoint = None, false);
                V::Nil
            }
            "progress_activate" => {
                match a {
                    [V::Num(slot), V::Num(total)] if *slot == 0.0 => {
                        let total = *total as i32;
                        self.set_objective(k, |o| o.progress = Some(Progress { current: 0, total }), false);
                    }
                    // the value has one counter; no script asks for another
                    _ => warn!("script: {path}.progress_activate({a:?}): not (0, a number)"),
                }
                V::Nil
            }
            "progress_update" => {
                match a.first() {
                    Some(V::Num(n)) => {
                        let current = *n as i32;
                        self.set_objective(k, |o| o.progress.iter_mut().for_each(|p| p.current = current), false);
                    }
                    // a count nobody knows yet: the last one stays
                    other => self.note(&format!("player_objective.progress_update({other:?})")),
                }
                V::Nil
            }
            "progress_is_complete" => {
                let p = self.world.lock().unwrap().objectives.get(&k).and_then(|o| o.progress);
                V::Bool(p.is_some_and(|p| p.current >= p.total))
            }
            _ => {
                self.note(&format!("player_objective.{m}"));
                V::Unknown
            }
        }
    }

    fn row_method(&mut self, ty: &str, path: &str, key: Option<RowKey>, method: &str, a: &[V]) -> V {
        match (ty, method, key) {
            // Where the players are, by the group that the row is of (D1 Reimagined's verbs, as are the next ones).
            (_, "area_entered", Some(k)) => {
                self.stage.asked_for_area(k.group);
                V::Bool(self.world.lock().unwrap().areas.contains(&k.group))
            }
            (_, "area_passed", Some(k)) => {
                self.stage.asked_for_area(k.group);
                V::Bool(self.world.lock().unwrap().areas_passed.contains(&k.group))
            }
            // Nobody is in the squad's area. (Their scripts stand still then and see it by the pause; ours go on.)
            ("squad", "was_away", Some(k)) => {
                let w = self.world.lock().unwrap();
                V::Bool(!w.areas_now.is_empty() && !w.areas_now.contains(&k.group))
            }
            (_, "everyone_standing", _) => V::Bool(!self.world.lock().unwrap().somebody_down),
            // The cues of the lines and the music, each heard once however often its script runs again (after a wipe).
            ("sequence", m @ ("cue_start" | "cue_stop" | "cue_mask"), Some(k)) => {
                let mask = if let Some(V::Num(n)) = a.first() { *n as i64 } else { 0 };
                let (first, stopped) = {
                    let mut w = self.world.lock().unwrap();
                    (w.cued.insert((k, m.to_string(), mask)), w.cued.contains(&(k, "cue_stop".to_string(), 0)))
                };
                // (one without an end that was stopped before its start would never end)
                let endless = crate::sensor::sequence_length(k) == Some(Some(0.0));
                if !first || m == "cue_start" && stopped && endless {
                    return V::Nil;
                }
                let plain = match m {
                    "cue_start" => "start",
                    "cue_stop" => "stop",
                    _ => "set_switch_mask",
                };
                self.row_method(ty, path, key, plain, a)
            }
            // A device with a row of its own (kind 22): content makes it, the scripts only move it.
            ("device", "create", Some(k)) if k.kind == crate::sensor::kind::DEVICE => V::Nil,
            ("device", "set_device_position" | "snap_device_position" | "get_device_position" | "create" | "destroy", Some(_)) => self.row_method("object", path, key, method, a),
            ("squad_member", "was_reported_alive", Some(k)) => {
                let w = self.world.lock().unwrap();
                V::Bool(w.members_alive.contains_key(&k) || crate::squads::member(k).is_some_and(|(s, _)| w.seen_alive.contains(&s)))
            }
            ("player_objective", "is_active", Some(k)) => V::Bool(self.world.lock().unwrap().objectives.get(&k).is_some_and(|o| o.stage == 2)),
            ("player_objective", m, Some(k)) if m.starts_with("nav_point_") || m.starts_with("progress_") => self.objective_part(path, k, m, a),
            // which kind of patrol mission it is and which of its texts it shows: they go out with what it is told next
            ("player_objective", m @ ("set_patrol" | "set_directive"), Some(k)) => {
                match a.first() {
                    Some(V::Num(n)) => {
                        let mut w = self.world.lock().unwrap();
                        let o = w.objectives.entry(k).or_default();
                        *(if m == "set_patrol" { &mut o.patrol } else { &mut o.directive }) = *n as i32;
                    }
                    other => warn!("script: {path}.{m}({other:?}): not a number"),
                }
                V::Nil
            }
            ("player_objective", m, Some(k)) => {
                let stage = match m {
                    "set_incoming" => 1,
                    "set_active" => 2,
                    "set_complete" => 3,
                    "show_complete" => 4,
                    "clear" => 0,
                    _ => {
                        self.note(&format!("{ty}.{m}"));
                        return V::Unknown;
                    }
                };
                match m {
                    "set_incoming" => {
                        let now = self.stage.now();
                        self.world.lock().unwrap().incoming.insert(k, now);
                    }
                    "set_active" => {
                        let from = self.world.lock().unwrap().incoming.get(&k).copied();
                        while from.is_some_and(|t| self.stage.now() < t + INCOMING) && !self.stopped() {
                            self.stage.tick();
                        }
                    }
                    _ => {}
                }
                info!("script: {path}.{m}");
                // clearing an objective ends its waypoint and its count; a later use of it starts anew
                self.set_objective(k, |o| *o = Objective { stage, ..if m == "clear" { Objective::default() } else { *o } }, true);
                V::Nil
            }
            ("object", m @ ("create" | "destroy" | "delete_object" | "set_device_position" | "snap_device_position"), Some(k)) => {
                let op = match m {
                    "create" => ObjectOp::Create,
                    "destroy" | "delete_object" => ObjectOp::Destroy,
                    _ => match a.first() {
                        Some(V::Num(p)) if m == "snap_device_position" => ObjectOp::SnapDevice(*p as f32),
                        Some(V::Num(p)) => ObjectOp::DevicePosition(*p as f32),
                        other => {
                            warn!("script: {path}.{m}({other:?}): not a number");
                            return V::Nil;
                        }
                    },
                };
                info!("script: {path}.{m}");
                match op {
                    ObjectOp::DevicePosition(p) | ObjectOp::SnapDevice(p) => {
                        self.world.lock().unwrap().device_positions.insert(k, p);
                    }
                    // made anew or taken away: what was sensed is of the object before
                    _ => {
                        let mut w = self.world.lock().unwrap();
                        w.objects_alive.remove(&k);
                        w.held.remove(&k);
                        if op == ObjectOp::Create {
                            w.objects_made.insert(k);
                        } else {
                            w.objects_made.remove(&k);
                        }
                    }
                }
                self.command(Command::Object(k, op));
                V::Nil
            }
            ("object", "make_carryable", Some(k)) => {
                info!("script: {path}.make_carryable");
                self.command(Command::Object(k, ObjectOp::Carryable));
                V::Nil
            }
            ("object", "set_device_power", Some(k)) => {
                match a.first() {
                    Some(V::Num(p)) => self.command(Command::Object(k, ObjectOp::DevicePower(*p as f32))),
                    other => warn!("script: {path}.set_device_power({other:?}): not a number"),
                }
                V::Nil
            }
            // the client's sense of it
            ("object", "is_held", Some(k)) => {
                self.stage.asked(k);
                V::Bool(self.world.lock().unwrap().held.contains(&k))
            }
            // (one that nobody has made is there from then on: a patrol's beacons are never created)
            ("interactable", m @ ("enable_all_players" | "disable_all_players"), Some(k)) => {
                info!("script: {path}.{m}");
                let mut w = self.world.lock().unwrap();
                let open = m == "enable_all_players";
                if open {
                    w.objects_made.insert(k);
                } else {
                    // the next time it is open is another use
                    w.used.remove(&k);
                }
                w.push(Command::Object(k, if open { ObjectOp::Enable } else { ObjectOp::Disable }));
                V::Nil
            }
            ("object", "is_present", Some(k)) => V::Bool(self.world.lock().unwrap().objects_made.contains(&k)),
            ("object", m @ ("set_icon" | "show_marker"), Some(k)) => {
                let op = match a {
                    [V::Num(kind), V::Num(number)] if m == "set_icon" => ObjectOp::Icon(*kind as i64, *number as i64),
                    [V::Bool(shown)] if m == "show_marker" => ObjectOp::Marker(*shown),
                    _ => {
                        warn!("script: {path}.{m}({a:?}): not understood");
                        return V::Nil;
                    }
                };
                self.command(Command::Object(k, op));
                V::Nil
            }
            ("loot", m @ ("enable" | "disable"), Some(k)) => {
                info!("script: {path}.{m}");
                let mut w = self.world.lock().unwrap();
                if m == "enable" {
                    w.loot.insert(k, 0);
                } else {
                    w.loot.remove(&k);
                }
                w.push(Command::Loot(k, m == "enable"));
                V::Nil
            }
            ("loot", "get_count", Some(k)) if crate::sensor::loot_identifier(k).is_some() => {
                self.stage.asked(k);
                V::Num(self.world.lock().unwrap().loot.get(&k).copied().unwrap_or(0) as f64)
            }
            // D1 Reimagined's interactables are for the players of a filter, the filter's are those with an activity
            // flag, and raising the flag arms the object. The host keeps the flag: raised, the object is for
            // everyone (the rows of filters and flags are not sent, and every player of a mission would have it).
            ("object_filter", "add_players_with_activity_flag", _) => {
                if let Some(V::Row(_, flag, _)) = a.first() {
                    self.world.lock().unwrap().filter_flags.insert(path.to_string(), flag.clone());
                }
                V::Nil
            }
            ("interactable", "set_enabled_player_filter", Some(k)) => {
                let mut w = self.world.lock().unwrap();
                let flag = if let Some(V::Row(_, f, _)) = a.first() { w.filter_flags.get(f).cloned() } else { None };
                let Some(flag) = flag else {
                    warn!("script: {path}.set_enabled_player_filter({:?}): no filter by an activity flag", a.first());
                    return V::Nil;
                };
                if w.flags_up.contains(&flag) {
                    w.push(Command::Object(k, ObjectOp::Enable));
                }
                let objects = w.flag_objects.entry(flag).or_default();
                if !objects.contains(&k) {
                    objects.push(k);
                }
                V::Nil
            }
            ("activity_flag", m @ ("activate" | "clear"), _) => {
                let mut w = self.world.lock().unwrap();
                let up = m == "activate";
                let changed = if up { w.flags_up.insert(path.to_string()) } else { w.flags_up.remove(path) };
                if changed {
                    info!("script: {path}.{m}");
                    let op = if up { ObjectOp::Enable } else { ObjectOp::Disable };
                    for k in w.flag_objects.get(path).cloned().unwrap_or_default() {
                        w.push(Command::Object(k, op));
                    }
                }
                V::Nil
            }
            // forget a use before now
            ("interactable", "clear", Some(k)) => {
                self.world.lock().unwrap().used.remove(&k);
                V::Nil
            }
            // the identifier in the object's definition
            ("object", "import_identifier", k) => k.and_then(crate::sensor::identifier_of).map_or(V::Nil, |id| V::Str(format!("0x{id:08x}"))),
            // uses of the objects with the listener's identifier
            ("interactable_incident_listener", m @ ("get_count" | "reset"), _) => {
                let objects = crate::sensor::identified(hash_of(path));
                if objects.is_empty() {
                    self.why.insert(format!("{path}: no object has this identifier"));
                    return V::Unknown;
                }
                for &k in objects {
                    self.stage.asked(k);
                }
                let mut w = self.world.lock().unwrap();
                if m == "reset" {
                    w.used.retain(|k| !objects.contains(k));
                    V::Nil
                } else {
                    V::Num(objects.iter().filter(|k| w.used.contains(k)).count() as f64)
                }
            }
            // The client's sense of the object as the scripts last made it; not known before that.
            ("object", "is_alive", Some(k)) => {
                self.stage.asked(k);
                let w = self.world.lock().unwrap();
                match w.objects_alive.get(&k) {
                    Some(&alive) => V::Bool(alive),
                    None if !w.objects_made.contains(&k) => V::Bool(false),
                    None => {
                        drop(w);
                        self.why.insert(format!("{path} not sensed"));
                        V::Unknown
                    }
                }
            }
            // counts one incident of the client's from here on
            ("incident_listener", "bind_incident_name_hash" | "reset", _) => {
                let mut w = self.world.lock().unwrap();
                let hash = match a.first() {
                    Some(V::Str(h)) if method != "reset" => Some(hash_of(h)),
                    _ => w.listeners.get(path).map(|l| l.0),
                };
                if let Some(h) = hash {
                    let before = w.incidents.get(&h).copied().unwrap_or(0);
                    w.listeners.insert(path.to_string(), (h, before));
                }
                V::Nil
            }
            ("incident_listener", "get_count", _) => {
                let w = self.world.lock().unwrap();
                V::Num(w.listeners.get(path).map_or(0, |(h, before)| w.incidents.get(h).copied().unwrap_or(0) - before) as f64)
            }
            // Kills credited to an identifier of the squads' definitions, which has not been read: none is counted.
            // The one mission that asks (Chamber of Night) also goes on when its squads are dead.
            ("kill_incident_listener", "get_count", _) => {
                self.stage.noted("kill_incident_listener.get_count: counts nothing");
                V::Num(0.0)
            }
            // An option of D1 Reimagined's host, off there by default: a boss captured rather than killed.
            ("squad", "capture_enabled", _) => V::Bool(false),
            // where the scripts last sent it: the client does not sense how far it has come
            ("object", "get_device_position", Some(k)) => {
                let w = self.world.lock().unwrap();
                w.device_positions.get(&k).map_or(V::Num(0.0), |p| V::Num(*p as f64))
            }
            // used since it was enabled: the object's own latch, which the client senses
            ("interactable", "is_active", Some(k)) => {
                self.stage.asked(k);
                V::Bool(self.world.lock().unwrap().used.contains(&k))
            }
            ("player_monitor", "was_entered", Some(k)) => {
                self.stage.asked(k);
                V::Bool(self.world.lock().unwrap().entered.contains(&k))
            }
            ("player_monitor", "test_any_inside" | "get_count", Some(k)) => {
                self.stage.asked(k);
                match self.world.lock().unwrap().monitors.get(&k) {
                    Some(&(any, _)) if method == "test_any_inside" => V::Bool(any),
                    Some(&(_, count)) => V::Num(count as f64),
                    None => {
                        self.why.insert(format!("{path} not sensed"));
                        V::Unknown
                    }
                }
            }
            // Kept by the host alone: what its row would show on the client's screen is not known, so nothing
            // is sent.
            ("timer" | "objective_timer", "reset", _) => {
                let Some(V::Num(s)) = a.first() else {
                    warn!("script: {path}.reset({:?}): not a number", a.first());
                    return V::Nil;
                };
                self.world.lock().unwrap().timers.insert(path.to_string(), Timer::new(*s));
                V::Nil
            }
            // set and started in one
            ("timer" | "objective_timer", "activate", _) => {
                let Some(V::Num(s)) = a.first() else {
                    warn!("script: {path}.activate({:?}): not a number", a.first());
                    return V::Nil;
                };
                let mut t = Timer::new(*s);
                t.go(self.stage.now(), true);
                self.world.lock().unwrap().timers.insert(path.to_string(), t);
                V::Nil
            }
            ("timer" | "objective_timer", "set_rate_multiplier", _) => {
                let Some(V::Num(rate)) = a.first() else {
                    warn!("script: {path}.set_rate_multiplier({:?}): not a number", a.first());
                    return V::Nil;
                };
                let now = self.stage.now();
                if let Some(t) = self.world.lock().unwrap().timers.get_mut(path) {
                    t.set_rate(now, *rate);
                }
                V::Nil
            }
            ("timer" | "objective_timer", "get_remaining_time_in_seconds", _) => {
                let now = self.stage.now();
                V::Num(self.world.lock().unwrap().timers.get(path).map_or(0.0, |t| t.left(now)))
            }
            ("timer" | "objective_timer", "start" | "stop", _) => {
                let now = self.stage.now();
                if let Some(t) = self.world.lock().unwrap().timers.get_mut(path) {
                    t.go(now, method == "start");
                }
                V::Nil
            }
            ("timer" | "objective_timer", "is_expired", _) => {
                let now = self.stage.now();
                V::Bool(self.world.lock().unwrap().timers.get(path).is_some_and(|t| t.left(now) <= 0.0))
            }
            // As its squad: before the client's report, there once the squad is placed.
            ("squad_member", "is_alive" | "is_dead", Some(k)) => {
                let w = self.world.lock().unwrap();
                let alive = w.members_alive.get(&k).copied().unwrap_or_else(|| match w.own.contains(&k) {
                    true => w.standing.contains(&k),
                    false => crate::squads::member(k).is_some_and(|(squad, _)| w.placed.contains(&squad) && w.asked_for(squad) > 0),
                });
                V::Bool(alive == (method == "is_alive"))
            }
            ("cinematic", "start" | "play", Some(k)) => {
                info!("script: {path}.start");
                self.command(Command::Cinematic(k));
                V::Nil
            }
            ("sequence", "start" | "play", Some(k)) => {
                info!("script: {path}.start");
                let now = self.stage.now();
                let mut w = self.world.lock().unwrap();
                w.sequences.insert(k, now);
                w.stopped_sequences.remove(&k);
                drop(w);
                self.command(Command::Sequence(k, SequenceOp::Start));
                V::Nil
            }
            ("sequence", "stop", Some(k)) => {
                info!("script: {path}.stop");
                self.world.lock().unwrap().stopped_sequences.insert(k);
                self.command(Command::Sequence(k, SequenceOp::Stop));
                V::Nil
            }
            ("sequence", "set_switch_mask", Some(k)) => {
                match a.first() {
                    Some(V::Num(mask)) => {
                        info!("script: {path}.set_switch_mask({mask})");
                        self.command(Command::Sequence(k, SequenceOp::Switch(*mask as u32)));
                    }
                    other => warn!("script: {path}.set_switch_mask({other:?}): not a number"),
                }
                V::Nil
            }
            // one that was stopped plays no more, however long it is
            ("sequence", "is_done", Some(k)) if self.world.lock().unwrap().stopped_sequences.contains(&k) => V::Bool(true),
            // (one whose volume is not known goes on to the note below)
            ("trigger_group", m @ ("activate" | "deactivate"), Some(k)) if self.world.lock().unwrap().volumes.contains_key(&k) => {
                let volume = self.world.lock().unwrap().volumes[&k];
                info!("script: {path}.{m}");
                self.command(Command::TriggerGroup(k, volume, m == "activate"));
                V::Nil
            }
            // Over when its content's length has passed, which is the client's own rule for not playing it any
            // more (`0040d000`); at once when it has nothing to play. A length of 0 has no end the host knows.
            ("sequence", "is_done", Some(k)) if crate::sensor::sequence_length(k) != Some(Some(0.0)) => {
                let since = self.world.lock().unwrap().sequences.get(&k).copied();
                match (since, crate::sensor::sequence_length(k)) {
                    (None, _) => V::Bool(false),
                    (Some(_), Some(None)) => V::Bool(true),
                    (Some(t), Some(Some(s))) => V::Bool(self.stage.now() >= t + Duration::from_secs_f32(s)),
                    (Some(_), None) => {
                        self.why.insert(format!("{path} has no definition"));
                        V::Unknown
                    }
                }
            }
            // So many bodies, shared by its cells (D1 Reimagined's `place(n)`: at least one each, but no more than n in all). Placed
            // again it comes again.
            ("squad", "place", Some(k)) if matches!(a.first(), Some(V::Num(n)) if *n > 0.0) => {
                let Some(V::Num(n)) = a.first() else { return V::Nil };
                info!("script: {path}.place({n})");
                let cells = crate::squads::cells(k).unwrap_or(1).max(1);
                let counts: Vec<i16> = (0..cells).map(|i| (*n as usize / cells + usize::from(i < *n as usize % cells)) as i16).collect();
                let mut w = self.world.lock().unwrap();
                let again = w.placed.contains(&k);
                w.counts.insert(k, counts.clone());
                w.push(Command::SquadCounts(k, counts));
                self.place_squad(&mut w, path, k, again);
                V::Nil
            }
            // its area was left behind: what is sensed of it says nothing about a death
            ("squad", "is_away", Some(k)) => {
                let w = self.world.lock().unwrap();
                V::Bool(w.seen_alive.contains(&k) && !w.areas_now.is_empty() && !w.areas_now.contains(&k.group))
            }
            ("squad", m @ ("place" | "respawn"), Some(k)) => {
                info!("script: {path}.{m}");
                self.place_squad(&mut self.world.lock().unwrap(), path, k, m == "respawn");
                V::Nil
            }
            ("squad", "set_objective", Some(k)) => {
                match a.first() {
                    Some(V::Row(_, _, Some(o))) if o.kind == crate::sensor::kind::OBJECTIVE => {
                        let mut w = self.world.lock().unwrap();
                        let was = w.given.entry(k).or_default().last().copied();
                        w.given.entry(k).or_default().push(*o);
                        w.push(Command::SquadObjective(k, *o));
                        // another objective has other tasks (a squad nobody placed gets its task as it is placed)
                        if was != Some(*o) {
                            w.tasked.remove(&k);
                            if w.placed.contains(&k) {
                                self.task_unsaid(&mut w, path, k, *o);
                            }
                        }
                    }
                    other => warn!("script: {path}.set_objective({other:?}): not an objective row"),
                }
                V::Nil
            }
            ("squad", "set_task", Some(k)) => {
                let (of, first) = {
                    let mut w = self.world.lock().unwrap();
                    w.tasked.insert(k);
                    let of = w.given.get(&k).and_then(|o| o.last()).copied().or_else(|| crate::squads::only_objective(k.group));
                    (of, !w.placed.contains(&k))
                };
                match a.first() {
                    // (a hash was their reading of a task's place: what the original was seen to give goes before it)
                    Some(V::Str(t)) => match of.filter(|_| t.starts_with("0x")).and_then(|o| {
                        let seen = crate::squads::recorded(k).filter(|(r, task)| first && *r == o && *task >= 0);
                        seen.or_else(|| crate::squads::task_meant(k, path, o, t, first).map(|t| (o, t.0)))
                    }) {
                        Some((_, i)) => self.command(Command::SquadTaskAt(k, i as usize)),
                        None => self.command(Command::SquadTask(k, t.clone())),
                    },
                    Some(V::Num(n)) if *n >= 0.0 => self.command(Command::SquadTaskAt(k, *n as usize)),
                    other => warn!("script: {path}.set_task({other:?}): neither a name nor a number"),
                }
                V::Nil
            }
            ("squad", "set_member_counts", Some(k)) => {
                let counts = match a.first() {
                    Some(V::List(l)) => l.iter().map(|v| if let V::Num(n) = v { Some(*n as i16) } else { None }).collect::<Option<Vec<_>>>(),
                    _ => None,
                };
                match counts {
                    Some(c) => {
                        let mut w = self.world.lock().unwrap();
                        w.counts.insert(k, c.clone());
                        w.push(Command::SquadCounts(k, c));
                    }
                    None => warn!("script: {path}.set_member_counts({:?}): not a list of numbers", a.first()),
                }
                V::Nil
            }
            // everyone it has when it is all there
            ("squad", "max_count", Some(k)) => {
                let counts = self.world.lock().unwrap().counts.get(&k).map(|c| c.iter().map(|n| *n as i64).sum());
                V::Num(counts.unwrap_or_else(|| crate::squads::cells(k).unwrap_or(0) as i64) as f64)
            }
            ("squad", "alive_count" | "is_alive" | "is_dead", Some(k)) => {
                // The client's report; before it, everyone a placement asked for, and nobody of a squad not placed.
                // (`was_reported_alive` tells the two apart.)
                let w = self.world.lock().unwrap();
                let n = w.squad_alive.get(&k).copied().unwrap_or_else(|| w.asked_for(k));
                match method {
                    "alive_count" => V::Num(n as f64),
                    m => V::Bool((n > 0) == (m == "is_alive")),
                }
            }
            // The client's reports of it: what the host knows of the squad since it was last placed, never unknown.
            ("squad", "was_reported_alive", Some(k)) => V::Bool(self.world.lock().unwrap().seen_alive.contains(&k)),
            ("squad", "has_report", Some(k)) => V::Bool(self.world.lock().unwrap().squad_alive.contains_key(&k)),
            ("squad", "reports_flowing", _) => V::Bool(!self.world.lock().unwrap().seen_alive.is_empty()),
            // Nobody of it has been alive for so many seconds. By the dead, so a squad walking to another area
            // (`count_at_firing_area` 0) is never taken for a dead one.
            ("squad", "held_down", Some(k)) => {
                let s = if let Some(V::Num(s)) = a.first() { *s } else { 0.0 };
                let since = self.world.lock().unwrap().down_since.get(&k).copied();
                V::Bool(since.is_some_and(|t| self.stage.now() >= t + Duration::from_secs_f64(s.max(0.0))))
            }
            ("squad", "count_at_firing_area", Some(k)) => V::Num(self.world.lock().unwrap().squad_in_area.get(&k).copied().unwrap_or(0) as f64),
            ("squad", m @ ("remove" | "clear" | "kill"), Some(k)) => {
                info!("script: {path}.{m}");
                let now = self.stage.now();
                let mut w = self.world.lock().unwrap();
                let own = w.own_of(k);
                if w.placed.remove(&k) || own.iter().any(|o| w.standing.contains(o)) {
                    for (o, _) in crate::squads::members(k) {
                        w.member_gone(o);
                    }
                    w.squad_alive.insert(k, 0);
                    w.squad_in_area.remove(&k);
                    w.down_since.entry(k).or_insert(now);
                    w.push(Command::SquadAway(k, m == "kill"));
                }
                V::Nil
            }
            ("squad_member", _, Some(k)) if self.world.lock().unwrap().own.contains(&k) => self.own_member(path, k, method, a),
            // Nothing but a member's own row has a drop, so a squad let go by any other comes as if placed.
            ("squad_member", "drop_squad", _) => self.drop_squad(path, None, a),
            ("squad_member", "is_dropping", _) => V::Bool(false),
            // orders are put together here and sent by `execute`
            ("c_command_script", "clear", _) => {
                self.orders.remove(path);
                V::Nil
            }
            ("c_command_script", m, _) if ORDERS.contains(&m) => {
                if let Some(o) = self.order(m, a) {
                    self.orders.entry(path.to_string()).or_default().push(o);
                }
                V::Nil
            }
            // Arms the trigger. The client reports a volume when a player enters it, armed or not: the first arming
            // keeps what came before (a player who ran ahead), a later one asks for a new entry.
            ("player_trigger", "reset", Some(k)) => {
                let mut w = self.world.lock().unwrap();
                let entered = !w.armed.insert(k) && w.triggered.remove(&k);
                if w.off.remove(&k) || entered {
                    w.push(Command::Rearm(k));
                }
                V::Nil
            }
            // (the script console's: a tester's stand-in for walking there)
            ("player_trigger", "enter", Some(k)) if std::env::var_os("D1B_SCRIPT_CONSOLE").is_some() => {
                self.world.lock().unwrap().triggered.insert(k);
                V::Nil
            }
            ("player_monitor", "enter", Some(k)) if std::env::var_os("D1B_SCRIPT_CONSOLE").is_some() => {
                self.world.lock().unwrap().entered.insert(k);
                V::Nil
            }
            // who went through before counts no more, not even for the next `reset`
            ("player_trigger", "forget", Some(k)) => {
                let mut w = self.world.lock().unwrap();
                w.triggered.remove(&k);
                w.armed.remove(&k);
                V::Nil
            }
            // off until the next `reset`, which then has to arm it
            ("player_trigger", "disable", Some(k)) => {
                let mut w = self.world.lock().unwrap();
                w.triggered.remove(&k);
                w.armed.insert(k);
                w.off.insert(k);
                w.push(Command::Disarm(k));
                V::Nil
            }
            ("player_trigger", "is_triggered", Some(k)) => {
                self.stage.asked(k);
                V::Bool(self.world.lock().unwrap().triggered.contains(&k))
            }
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

/// The orders a command script is written in: as functions in a `command_script`, as methods of a `c_command_script`.
const ORDERS: [&str; 8] = ["snap_to", "move_to", "face", "sleep", "scripted_sequence", "set_channel_scalar", "ability", "point_targeted_ability"];

/// Named squad members with rows of their own (members.rs).
impl Run {
    fn order(&mut self, name: &str, a: &[V]) -> Option<Order> {
        let row = |i: usize| if let Some(V::Row(_, _, Some(k))) = a.get(i) { Some(*k).filter(|k| crate::members::is_path(*k)) } else { None };
        let num = |i: usize| if let Some(V::Num(n)) = a.get(i) { Some(*n) } else { None };
        let hash = |i: usize| match a.get(i) {
            Some(V::Str(s)) => Some(hash_of(s)),
            _ => None,
        };
        // a point's index: the first where none is named
        let index = |i: usize| if a.len() > i { num(i).map(|n| n as i32) } else { Some(0) };
        let o = match name {
            "snap_to" => row(0).zip(index(1)).map(|(k, i)| Order::SnapTo(k, i)),
            "face" => row(0).zip(index(1)).map(|(k, i)| Order::Face(k, i)),
            "move_to" => row(0).zip(index(1)).map(|(k, i)| Order::MoveTo(k, i, a.get(2).and_then(truthy).unwrap_or(false))),
            "sleep" => num(0).map(|s| Order::Sleep(s as f32)),
            "scripted_sequence" => hash(0).map(Order::Sequence),
            // one number for a channel of four: all four, so that whichever the body reads is it
            "set_channel_scalar" => hash(0).zip(num(1)).map(|(c, v)| Order::Channel(c, [v as f32; 4])),
            "ability" => hash(0).zip(hash(1)).map(|(n, arg)| Order::Ability(n, arg, None)),
            _ => hash(0).zip(hash(1)).zip(row(2).zip(index(3))).map(|((n, arg), at)| Order::Ability(n, arg, Some(at))),
        };
        if o.is_none() {
            self.note(&format!("order {name}({})", a.iter().map(show).collect::<Vec<_>>().join(", ")));
        }
        o
    }

    fn own_member(&mut self, path: &str, k: RowKey, method: &str, a: &[V]) -> V {
        match method {
            "place" => {
                info!("script: {path}.place");
                self.world.lock().unwrap().place_member(k, false);
                V::Nil
            }
            "remove" | "kill" => {
                info!("script: {path}.{method}");
                let mut w = self.world.lock().unwrap();
                if w.standing.contains(&k) {
                    w.member_gone(k);
                    if let Some((squad, _)) = crate::squads::member(k) {
                        w.squad_alive.remove(&squad);
                    }
                    w.push(Command::Member(k, MemberOp::Away(method == "kill")));
                }
                V::Nil
            }
            "execute" => {
                let orders = match a.first() {
                    Some(V::Orders(o)) => o.clone(),
                    Some(V::Row(ty, cs, _)) if ty == "c_command_script" => self.orders.get(cs).cloned().unwrap_or_default(),
                    other => {
                        warn!("script: {path}.execute({other:?}): no orders");
                        return V::Nil;
                    }
                };
                info!("script: {path}.execute: {orders:?}");
                let mut w = self.world.lock().unwrap();
                let busy = w.standing.contains(&k) && !orders.is_empty();
                w.member_busy.insert(k, busy);
                w.push(Command::Member(k, MemberOp::Execute(orders)));
                V::Nil
            }
            // Over once the client says that all of them are done, or its body is gone. The name of the state after
            // `executing` is not known, and the scripts only compare with that one.
            "get_command_script_state" => {
                let w = self.world.lock().unwrap();
                let busy = w.member_busy.get(&k).copied().unwrap_or(false) && w.members_alive.get(&k) != Some(&false);
                V::Enum("e_command_script_state", if busy { "executing" } else { "" }.to_string())
            }
            "drop_squad" => self.drop_squad(path, Some(k), a),
            "is_dropping" => V::Bool(self.world.lock().unwrap().dropping.contains(&k)),
            // the client's report; all of it until there is one, and unknown of a member nobody placed
            "get_health_fraction" => {
                let w = self.world.lock().unwrap();
                match w.member_health.get(&k) {
                    Some(h) => V::Num(*h),
                    None if w.standing.contains(&k) => V::Num(1.0),
                    None => {
                        drop(w);
                        self.why.insert(format!("{path} not placed"));
                        V::Unknown
                    }
                }
            }
            m => {
                self.note(&format!("squad_member.{m}"));
                V::Unknown
            }
        }
    }

    /// A squad with an objective and no task: the one words of its name make, or the nearest.
    fn task_unsaid(&self, w: &mut World, path: &str, k: RowKey, objective: RowKey) {
        use crate::squads::{recorded, task_at, task_by_place, task_in_name};
        let task = match recorded(k).filter(|(o, _)| *o == objective) {
            Some((_, task)) => task,
            // who lives in a public area had the objective's first in 178 of 289 recordings, more often than the nearest
            None if self.mission.world.starts_with("ambient_") => task_in_name(path, objective).or_else(|| task_at(objective, 0)).map_or(-1, |t| t.0),
            None => task_in_name(path, objective).or_else(|| task_by_place(k, objective)).map_or(-1, |t| t.0),
        };
        if task >= 0 {
            w.push(Command::SquadTaskAt(k, task as usize));
        }
    }

    /// Place a squad or bring it back.
    fn place_squad(&self, w: &mut World, path: &str, k: RowKey, again: bool) {
        // What was sensed of it before no longer says how many are alive. Placing a squad that is
        // placed already changes nothing (its generation stays), so the client senses nothing new.
        let first = w.placed.insert(k);
        // orders the scripts leave out: those the original was seen to give, or those its name says, unless a script gave it
        // another objective
        if first && !w.tasked.contains(&k) {
            let given = w.given.get(&k).and_then(|o| o.last()).copied();
            let named = crate::squads::task_by_name(k, path, |o| self.names.name(o).map(String::from));
            if let Some((o, _)) = crate::squads::recorded(k).filter(|(o, _)| given.is_none_or(|g| g == *o)) {
                if given.is_none() {
                    w.push(Command::SquadObjective(k, o));
                }
                self.task_unsaid(w, path, k, o);
            } else if let Some((o, task)) = named.filter(|(o, _)| given.is_none_or(|g| g == *o)) {
                if given.is_none() {
                    w.push(Command::SquadObjective(k, o));
                }
                w.push(Command::SquadTask(k, task));
            } else if let Some(o) = given.or_else(|| crate::squads::only_objective(k.group)) {
                self.task_unsaid(w, path, k, o);
            }
        }
        let own = w.own_of(k);
        if first || again {
            w.forget_squad(k);
            w.members_alive.retain(|m, _| own.contains(m) || crate::squads::member(*m).is_none_or(|(s, _)| s != k));
        }
        for o in own {
            w.place_member(o, again);
        }
        w.push(if again { Command::Respawn(k) } else { Command::Place(k) });
    }

    /// A carrier (a dropship, a storm) lets a squad go. Without one that stands the squad comes as if placed. A squad let
    /// go before comes again.
    fn drop_squad(&mut self, path: &str, carrier: Option<RowKey>, a: &[V]) -> V {
        let Some(V::Row(_, name, Some(squad))) = a.first().filter(|v| matches!(v, V::Row(t, ..) if t == "squad")) else {
            warn!("script: {path}.drop_squad({:?}): not a squad", a.first());
            return V::Nil;
        };
        info!("script: {path}.drop_squad({name})");
        // (in one go, so that the host never sends the squad as placed and its carrier later)
        let mut w = self.world.lock().unwrap();
        let again = w.placed.contains(squad);
        self.place_squad(&mut w, name, *squad, again);
        if let Some(c) = carrier.filter(|c| w.standing.contains(c) && w.members_alive.get(c) != Some(&false)) {
            w.dropping.insert(c);
            w.push(Command::Member(c, MemberOp::Drop(*squad)));
        }
        V::Nil
    }
}

/// The named members that the host places by their own rows, by name: those a script gives orders, lets drop squads, asks
/// for their health, or places or puts away by themselves. The others stay bodies of their squad, which is what was
/// seen to work in the game. Where a script does it to a member it has under another name (a parameter, a list's
/// item), all members its file declares.
fn own_members(files: Vec<&File>) -> HashSet<String> {
    /// natives only a member has, and those a script calls on other things too
    const MEMBER: [&str; 5] = ["execute", "drop_squad", "is_dropping", "get_health_fraction", "get_command_script_state"];
    const ANY: [&str; 3] = ["place", "remove", "kill"];
    fn expr<'a>(e: &'a Expr, seen: &mut dyn FnMut(&'a Expr, &'a str)) {
        match e {
            Expr::Num(_) | Expr::Str(_) | Expr::Name(_) => {}
            Expr::Attr(t, _) | Expr::Not(t) | Expr::Neg(t) => expr(t, seen),
            Expr::Call(f, args) => {
                if let Expr::Attr(target, method) = &**f {
                    seen(target, method);
                }
                expr(f, seen);
                args.iter().for_each(|a| expr(a, seen));
            }
            Expr::List(l) => l.iter().for_each(|a| expr(a, seen)),
            Expr::Index(a, b) | Expr::Bin(_, a, b) => {
                expr(a, seen);
                expr(b, seen);
            }
        }
    }
    fn body<'a>(b: &'a [Stmt], seen: &mut dyn FnMut(&'a Expr, &'a str)) {
        for s in b {
            match s {
                Stmt::Expr(e) | Stmt::Assign(_, e) | Stmt::Local(_, e) | Stmt::Return(Some(e)) => expr(e, seen),
                Stmt::AssignField(a, _, b) | Stmt::AssignItem(_, a, b) => {
                    expr(a, seen);
                    expr(b, seen);
                }
                Stmt::Return(None) | Stmt::Pass | Stmt::Break => {}
                Stmt::If(ifs, other) => {
                    for (e, b) in ifs {
                        expr(e, seen);
                        body(b, seen);
                    }
                    body(other, seen);
                }
                Stmt::For(_, e, b) | Stmt::While(e, b) => {
                    expr(e, seen);
                    body(b, seen);
                }
            }
        }
    }
    let members = |f: &File| -> HashSet<String> { f.decls.iter().filter(|d| d.ty == "squad_member").map(|d| d.name.clone()).collect() };
    let all: HashSet<String> = files.iter().flat_map(|f| members(f)).collect();
    let mut own = HashSet::new();
    for f in files {
        for func in &f.funcs {
            body(&func.body, &mut |target, method| {
                let name = match target {
                    Expr::Name(n) | Expr::Attr(_, n) => Some(n).filter(|n| all.contains(*n)),
                    _ => None,
                };
                match name {
                    Some(n) if MEMBER.contains(&method) || ANY.contains(&method) => {
                        own.insert(n.clone());
                    }
                    None if MEMBER.contains(&method) => own.extend(members(f)),
                    _ => {}
                }
            });
        }
    }
    own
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
            "//" if *b != 0.0 => V::Num((a / b).floor()),
            "/" => V::Num(a / b),
            "%" => V::Num(a % b),
            _ => V::Unknown,
        },
        // words joined to what a script prints
        (V::Str(_), _) | (_, V::Str(_)) if o == "+" => V::Str(show(x) + &show(y)),
        (V::Unknown, _) | (_, V::Unknown) => V::Unknown,
        _ if matches!(o, "==" | "!=") => {
            let same = match (x, y) {
                (V::Bool(a), V::Bool(b)) => a == b,
                (V::Str(a), V::Str(b)) => a == b,
                (V::Obj(a), V::Obj(b)) => a == b,
                (V::Nil, V::Nil) => true,
                // a row is itself, by its place in the scripts where it has no row
                (V::Row(_, p, a), V::Row(_, q, b)) => a == b && (a.is_some() || p == q),
                (V::List(_), _) | (_, V::List(_)) | (V::Enum(..), _) | (_, V::Enum(..)) => return V::Unknown,
                _ => false,
            };
            V::Bool(same == (o == "=="))
        }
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
    let now = Instant::now();
    {
        let mut w = world.lock().unwrap();
        w.started = Some(now);
        w.seed = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(1, |t| t.as_nanos() as u64);
    }
    start_on(mission, names, world, from, Arc::new(Live(now)))
}

/// `start` on a stage of the caller's.
pub fn start_on(mission: Arc<Mission>, names: Arc<RowNames>, world: Shared, from: Option<u32>, stage: Arc<dyn Stage>) {
    stage.enter();
    std::thread::Builder::new()
        .name(format!("script {}", mission.world))
        .spawn(move || {
            let mut run = Run {
                mission: mission.clone(),
                names,
                world: world.clone(),
                objs: Default::default(),
                holding: HashSet::new(),
                stage: stage.clone(),
                why: BTreeSet::new(),
                asking: false,
                me: None,
                wipes: 0,
                building: None,
                orders: HashMap::new(),
                writing: None,
            };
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
                for (name, (g, _)) in mission.encounters.iter().collect::<std::collections::BTreeMap<_, _>>() {
                    run.encounter(name, *g);
                }
                if let Some(path) = std::env::var_os("D1B_SCRIPT_CONSOLE").filter(|_| run.world.lock().unwrap().started.is_some()) {
                    let console = run.fork();
                    std::thread::spawn(move || console.console(path.into(), root));
                }
                // Every file's own @startup scripts, each on its own thread and object: the root's first (they set
                // the lifetime), a phase's when it begins. A script that belongs to no object has run before.
                for s in startup {
                    run.script_method(root, &s, "wake");
                }
                run.stage.tick();
                let files: Vec<(usize, u8)> = run.objs.lock().unwrap().iter().enumerate().map(|(i, o)| (i, o.file.0)).collect();
                for (o, _) in files.into_iter().filter(|(_, k)| matches!(k, 1 | 2)) {
                    run.wake_startup(o);
                }
                // (a region the mission begins in and comes back to is its beginning)
                let at = from.and_then(|h| mission.phases.iter().position(|(p, _)| regions.get(p).is_some_and(|r| hash_of(r) == h)));
                let skipped = at.unwrap_or(0).saturating_sub(1);
                for (i, (phase, file)) in mission.phases.iter().enumerate() {
                    if run.world.lock().unwrap().stop {
                        return Ok(());
                    }
                    if (1..=skipped).contains(&i) {
                        info!("script: phase {phase} skipped (D1B_START_SLICE)");
                        continue;
                    }
                    info!("script: phase {phase} begins");
                    let hard_wipe = file.decorators.iter().any(|(d, _)| d == "hard_wipe");
                    run.command(Command::Phase { index: i, name: phase.clone(), region: regions.get(phase).cloned(), hard_wipe });
                    let Some(V::Obj(o)) = run.field(root, phase) else { return Err(format!("no phase object {phase}")) };
                    let before = Before::of(&mut run.world.lock().unwrap());
                    WRITER.set(Some(o));
                    loop {
                        run.wake_startup(o);
                        for f in ["init", "main", "complete"] {
                            if !run.stopped() {
                                run.call_func(o, f, Vec::new())?;
                            }
                        }
                        if !run.stopped() {
                            break;
                        }
                        let (stop, wipes) = {
                            let w = run.world.lock().unwrap();
                            (w.stop, w.wipes)
                        };
                        if stop {
                            return Ok(());
                        }
                        run.wipes = wipes;
                        run.begin_again(root, o, phase, &before);
                        run.command(Command::Restarted);
                    }
                    info!("script: phase {phase} ends");
                }
                Ok(())
            })();
            match result {
                Ok(()) => info!("script: {} finished", mission.world),
                Err(e) => {
                    warn!("script: {} stopped: {e}", mission.world);
                    stage.noted(&format!("stopped: {}: {e}", mission.world));
                }
            }
            world.lock().unwrap().finished = true;
            stage.leave();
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
            // (the ambient squads of the patrol areas have no phases: they are no missions)
            if let Some(dir) = mission_dir(&world).filter(|_| !world.starts_with("ambient_")) {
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
        // 95 missions, the patrols of four planets
        assert_eq!(loaded, 99);
    }

    #[test]
    fn an_area_and_a_mission_in_it_share_no_rows() {
        let folders: HashSet<_> = ambient_dirs().values().cloned().collect();
        assert_eq!(folders.len(), 6);
        for (world, dir) in &folders {
            let m = Mission::load(world, dir).unwrap();
            assert!(m.phases.is_empty() && !m.named(&RowNames::load(&rows_file(), &m.encounter_groups().collect()).unwrap()).is_empty(), "{world}");
        }
        // the Devils' Lair begins in the Rocketyard, where others live too
        let areas = area_rows("cosmo_portal_1");
        let m = Mission::load("cosmo_portal_1", &mission_dir("cosmo_portal_1").unwrap()).unwrap();
        let own = m.named(&RowNames::load(&rows_file(), &m.encounter_groups().collect()).unwrap());
        assert!(!areas.is_empty() && !own.is_empty() && own.iter().all(|k| !areas.contains(k)));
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
        assert_eq!(world.lock().unwrap().commands, vec![Command::Lifetime(crate::sensor::lifetime::PREGAME), Command::Phase { index: 0, name: "p1".into(), region: Some("r".into()), hard_wipe: false }]);
        world.lock().unwrap().ready = true;
        std::thread::sleep(Duration::from_millis(1000));
        let obj = RowKey { group: m.group, kind: 32, index: 3 };
        let c = world.lock().unwrap().commands.clone();
        // incoming for 2 s, though the sequence's timeout has long run out, then active; then it holds on the trigger
        assert_eq!(c[2..], [Command::Objective(obj, stage(1))]);
        std::thread::sleep(Duration::from_millis(1700));
        let c = world.lock().unwrap().commands.clone();
        assert_eq!(c[2..], [Command::Objective(obj, stage(1)), Command::Objective(obj, stage(2))]);
        assert!(!world.lock().unwrap().finished);
        world.lock().unwrap().stop = true;
        std::thread::sleep(Duration::from_millis(300));
        assert!(world.lock().unwrap().finished);
        let _ = std::fs::remove_dir_all(&dir);
    }

    /// An objective with nothing but its stage.
    fn stage(stage: u8) -> Objective {
        Objective { stage, ..Default::default() }
    }

    #[test]
    fn an_objective_gets_its_waypoint_and_its_count() {
        let dir = std::env::temp_dir().join(format!("d1b-waypoint-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("m.es"), "@activity_bundle(0x10)\n@phase(\"p1\", \"r\")\nm_mission1 p1\n").unwrap();
        // (progress_is_complete is false before the last update, so the script would hold there if it were wrong)
        let body = [
            "po.set_active()",
            "po.nav_point_activate(nav)",
            "po.progress_activate(0, 2)",
            "po.progress_update(0)",
            "sleep_until(po.is_active() and not po.progress_is_complete())",
            "po.progress_update(1)",
            "po.nav_point_activate_with_fallback(sq, nav)",
            "po.progress_update(2)",
            "sleep_until(po.progress_is_complete())",
            "po.nav_point_clear()",
            "po.set_complete()",
            "po.nav_point_activate(nav)",
            "po.clear()",
            "po.set_active()",
        ];
        std::fs::write(dir.join("m_mission1.esp"), format!("player_objective po\nnav_point nav\nsquad sq\n\ndef main():\n    {}\n", body.join("\n    "))).unwrap();
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let (po, nav, sq) = (RowKey { group: 0x10, kind: 32, index: 3 }, RowKey { group: 0x10, kind: 44, index: 7 }, RowKey { group: 0x10, kind: 1, index: 9 });
        let names = [("po", po), ("nav", nav), ("sq", sq)].map(|(n, k)| ((0x10, format!("p1.{n}")), (k.kind, k.index)));
        let world: Shared = Default::default();
        world.lock().unwrap().ready = true;
        start(m, Arc::new(RowNames(names.into())), world.clone(), None);
        std::thread::sleep(Duration::from_millis(1500));
        world.lock().unwrap().stop = true;
        let sent: Vec<Objective> = world.lock().unwrap().commands.iter().filter_map(|c| if let Command::Objective(k, o) = c { (*k == po).then_some(*o) } else { None }).collect();
        let at = |target| Some(Waypoint { target, nav: Some(nav) });
        let of = |current| Some(Progress { current, total: 2 });
        assert_eq!(
            sent,
            [
                stage(2),
                Objective { stage: 2, waypoint: at(nav), progress: None, ..Default::default() },
                Objective { stage: 2, waypoint: at(nav), progress: of(0), ..Default::default() }, // the update to 0 changes nothing
                Objective { stage: 2, waypoint: at(nav), progress: of(1), ..Default::default() },
                Objective { stage: 2, waypoint: at(sq), progress: of(1), ..Default::default() },
                Objective { stage: 2, waypoint: at(sq), progress: of(2), ..Default::default() },
                Objective { stage: 2, waypoint: None, progress: of(2), ..Default::default() },
                Objective { stage: 3, waypoint: None, progress: of(2), ..Default::default() },
                stage(0), // the waypoint asked for while it was complete is not sent, and goes with the rest
                stage(2),
            ]
        );
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn sequences_stop_and_switch_and_trigger_groups_turn_their_volume() {
        let dir = std::env::temp_dir().join(format!("d1b-stop-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("m.es"), "@activity_bundle(0x10)\n@phase(\"p1\", \"r\")\nm_mission1 p1\n").unwrap();
        let body = ["cue.start()", "cue.set_switch_mask(3)", "cue.stop()", "sleep_until(cue.is_done())", "tg.activate()", "other.activate()", "tg.deactivate()", "tg_so.activate()"];
        let decls = "sequence cue\ntrigger_volume tv\ntrigger_group tg bind(tv)\ntrigger_group other\ntrigger_group tg_so\n";
        std::fs::write(dir.join("m_mission1.esp"), format!("{decls}\ndef main():\n    {}\n", body.join("\n    "))).unwrap();
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let row = |kind, index| RowKey { group: 0x10, kind, index };
        let names = [("cue", row(5, 1)), ("tv", row(58, 4)), ("tg", row(30, 2)), ("other", row(30, 3)), ("tg_so", row(30, 6)), ("sv_so", row(58, 7))];
        let world: Shared = Default::default();
        world.lock().unwrap().ready = true;
        start(m, Arc::new(RowNames(names.map(|(n, k)| ((0x10, format!("p1.{n}")), (k.kind, k.index))).into())), world.clone(), None);
        std::thread::sleep(Duration::from_millis(1000));
        world.lock().unwrap().stop = true;
        let sent = world.lock().unwrap().commands.clone();
        let cue = |op| Command::Sequence(row(5, 1), op);
        assert_eq!(
            sent.into_iter().filter(|c| matches!(c, Command::Sequence(..) | Command::TriggerGroup(..))).collect::<Vec<_>>(),
            [
                cue(SequenceOp::Start),
                cue(SequenceOp::Switch(3)),
                cue(SequenceOp::Stop),
                Command::TriggerGroup(row(30, 2), row(58, 4), true),
                Command::TriggerGroup(row(30, 2), row(58, 4), false),
                Command::TriggerGroup(row(30, 6), row(58, 7), true),
            ]
        );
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

    /// What a mission's scripts have asked for after `wait`; `rows` are the rows there are: (name, kind, index).
    fn asked(name: &str, files: &[(&str, &str)], rows: &[(&str, u8, u16)], ready: impl Fn(&mut World), wait: u64) -> (Vec<Command>, Shared) {
        let dir = std::env::temp_dir().join(format!("d1b-{name}-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        for (f, text) in files {
            std::fs::write(dir.join(f), text).unwrap();
        }
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let _ = std::fs::remove_dir_all(&dir);
        let names = rows.iter().map(|(n, k, i)| ((0x10, n.to_string()), (*k, *i))).collect();
        let world: Shared = Default::default();
        ready(&mut world.lock().unwrap());
        start(m, Arc::new(RowNames(names)), world.clone(), None);
        std::thread::sleep(Duration::from_millis(wait));
        let c = world.lock().unwrap().commands.iter().filter(|c| !matches!(c, Command::Phase { .. })).cloned().collect();
        (c, world)
    }

    /// A mission of one phase with these declarations and this body, and its encounter `e` (group 0x10).
    const ROOT: &str = "@activity_bundle(0x10)\n@phase(\"p1\", \"r\")\nm_mission1 p1\n";

    #[test]
    fn the_languages_newer_parts() {
        let c = parse_source("e", "@activity_bundle(0x10)\n\ndef f(): pass\n").unwrap();
        assert_eq!((c.decorators.len(), c.funcs[0].decorators.len()), (1, 0), "the group is the file's, not the function's");
        // every step moves the object's device, so the numbers say what the script worked out
        let root = "@activity_bundle(0x10)\n@phase(\"p1\", \"r\")\nm_mission1 p1\nobject o\nsquad a\nsquad b\n\n@startup()\nscript one():\n    p1.n = 5\n    while true:\n        sleep(1)\n\n@startup()\nscript two():\n    sleep_until(p1.told)\n    o.set_device_position(p1.n)\n";
        let phase = "bool told = false\nint n = 0\nencounter_handle e\n\nscript main():\n    sleep(0.3)\n    told = true\n    sleep(0.3)\n    e.go([\n        [1, 2],\n        [3, 4]])\n";
        let e = "@activity_bundle(0x10)\nobject o\nsquad a\nsquad b\n\ncommand_script orders(x):\n    teleport_somewhere(x)\n\nscript side():\n    sleep(60)\n\ndef go(l):\n    sent = []\n    for i in range(0, 9):\n        if i == 2:\n            break\n        sent[i] = l[i][1]\n    sent[0] = sent[0] + 10\n    o.set_device_position(sent[0])\n    o.set_device_position(sent[1])\n    orders(1)\n    if a == a and a != b:\n        o.set_device_position(6)\n    if get_outer().p1.told and not side.is_finished():\n        side.wake()\n        side.kill()\n        if side.is_finished():\n            o.set_device_position(7)\n";
        let (c, w) = asked("newer", &[("m.es", root), ("m_mission1.esp", phase), ("e.es", e)], &[("o", 4, 0), ("a", 1, 1), ("b", 1, 2)], |_| {}, 1500);
        let moved: Vec<f32> = c.iter().filter_map(|c| if let Command::Object(_, ObjectOp::DevicePosition(p)) = c { Some(*p) } else { None }).collect();
        assert_eq!(moved, [5.0, 12.0, 4.0, 6.0, 7.0]);
        w.lock().unwrap().stop = true;
    }

    #[test]
    fn members_that_are_given_orders_have_their_own_rows() {
        let file = |t: &str| parse_source("e", t).unwrap();
        let a = file("squad s\nsquad_member s__a\nsquad_member s__b\n\ndef f():\n    s.place()\n    s__a.place()\n    sleep_until(s__b.is_alive())\n");
        let b = file("squad_member s__c\nsquad_member s__d\n\ndef f(who):\n    if who.get_health_fraction() < 0.5:\n        pass\n");
        let own = |f: Vec<&File>| {
            let mut o: Vec<String> = own_members(f).into_iter().collect();
            o.sort();
            o
        };
        assert_eq!(own(vec![&a]), ["s__a"]);
        assert_eq!(own(vec![&a, &b]), ["s__a", "s__c", "s__d"], "whichever `who` is");
    }

    /// The Dark Beyond's west dropship (its squads and members are in the packages) in and out as its script flies it.
    #[test]
    fn a_dropship_flies_in_drops_and_leaves() {
        const G: u32 = 0x2495_F541;
        let row = |kind, index| RowKey { group: G, kind, index };
        let (ship, pilot, drop, other, inn, out) = (row(1, 33), row(2, 34), row(1, 22), row(1, 11), row(56, 177), row(56, 178));
        let e = "@activity_bundle(0x2495f541)\nsquad ship\nsquad_member ship__pilot\nsquad_member other__one\nsquad drop\nsquad other\ncontrol_point_set inn\ncontrol_point_set out\nc_command_script __cs\n\ncommand_script leave(n):\n    for i in range(0, n):\n        move_to(out, i, i == n - 1)\n    ability(\"dropship\", \"0x63C56F3B\")\n    not_an_order(3)\n\n@startup()\nscript go():\n    __cs.move_to(out, 9)\n    __cs.clear()\n    __cs.snap_to(inn, 0)\n    __cs.set_channel_scalar(\"doors\", 1)\n    ship__pilot.place()\n    ship__pilot.execute(__cs)\n    ship__pilot.place()\n    other.place()\n    sleep_until(ship.was_reported_alive())\n    ship__pilot.drop_squad(drop)\n    sleep_until(not ship__pilot.is_dropping())\n    ship__pilot.execute(leave(2))\n    sleep_until(ship.alive_count() == 0)\n    ship__pilot.drop_squad(drop)\n    drop.remove()\n    ship__pilot.place()\n    ship__pilot.remove()\n";
        let dir = std::env::temp_dir().join(format!("d1b-ship-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        for (f, t) in [("m.es", ROOT), ("m_mission1.esp", "script main():\n    sleep(60)\n"), ("e.es", e)] {
            std::fs::write(dir.join(f), t).unwrap();
        }
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let _ = std::fs::remove_dir_all(&dir);
        assert_eq!(m.own_members, HashSet::from(["ship__pilot".to_string()]));
        let names = RowNames(
            [("ship", ship), ("ship__pilot", pilot), ("other__one", row(2, 12)), ("drop", drop), ("other", other), ("inn", inn), ("out", out)]
                .map(|(n, k)| ((G, n.to_string()), (k.kind, k.index)))
                .into(),
        );
        let world: Shared = Default::default();
        start(m, Arc::new(names), world.clone(), None);
        let news = || -> Vec<Command> {
            std::thread::sleep(Duration::from_millis(400));
            std::mem::take(&mut world.lock().unwrap().commands).into_iter().filter(|c| !matches!(c, Command::Phase { .. } | Command::SquadTask(..) | Command::SquadTaskAt(..) | Command::SquadObjective(..))).collect()
        };
        let member = |op| Command::Member(pilot, op);
        let doors = Order::Channel(fnv1("doors"), [1.0; 4]);
        // placed once; the squad `other` has a member that nothing is asked of, so it is placed as a squad
        assert_eq!(news(), [member(MemberOp::Place), member(MemberOp::Execute(vec![Order::SnapTo(inn, 0), doors])), Command::Place(other)]);
        let asked = [ship, other].map(|k| world.lock().unwrap().asked_for(k));
        assert_eq!(asked, [1, 3]);
        let sensed = |alive: bool| {
            let mut w = world.lock().unwrap();
            w.members_alive.insert(pilot, alive);
            w.report_squad(ship, Some(alive as i64), Duration::from_secs(1));
        };
        sensed(true);
        assert_eq!(news(), [Command::Place(drop), member(MemberOp::Drop(drop))]);
        assert!(world.lock().unwrap().dropping.remove(&pilot), "waits for the drop");
        let leave = vec![Order::MoveTo(out, 0, false), Order::MoveTo(out, 1, true), Order::Ability(fnv1("dropship"), 0x63C5_6F3B, None)];
        assert_eq!(news(), [member(MemberOp::Execute(leave))]);
        sensed(false);
        // a ship that is gone drops nobody: the squad comes again all the same
        assert_eq!(news(), [Command::Respawn(drop), Command::SquadAway(drop, false), member(MemberOp::Place), member(MemberOp::Away(false))]);
        let w = world.lock().unwrap();
        assert!(w.dropping.is_empty() && w.squad_alive[&drop] == 0 && !w.standing.contains(&pilot));
    }

    #[test]
    fn a_squad_is_down_only_after_it_stood() {
        // squad 7 of the hangar, which has a definition; the wait is the one the newer scripts share
        let (g, k) = (0x062D_D95Du32, RowKey { group: 0x062D_D95D, kind: 1, index: 7 });
        let mut w = World::default();
        assert_eq!(w.asked_for(k), 0, "not placed");
        let at = Duration::from_secs;
        let mut dice: Vec<u64> = (0..200).map(|_| w.random(6)).collect();
        dice.sort();
        dice.dedup();
        assert_eq!(dice, [0, 1, 2, 3, 4, 5]);
        w.placed.insert(k);
        assert_eq!(w.asked_for(k), 3);
        w.report_squad(k, Some(3), at(1));
        assert!(w.seen_alive.contains(&k) && !w.down_since.contains_key(&k));
        w.report_squad(k, Some(0), at(5));
        w.report_squad(k, Some(0), at(6));
        assert_eq!(w.down_since.get(&k), Some(&at(5)), "since the first 0");
        w.report_squad(k, None, at(7));
        assert!(!w.down_since.contains_key(&k) && w.squad_alive.is_empty());
        assert_eq!(g, k.group);

        let e = "@activity_bundle(0x062dd95d)\nobject o\nsquad s\n\n@startup()\nscript go():\n    o.set_device_position(s.alive_count())\n    s.place()\n    o.set_device_position(s.alive_count())\n    if not s.was_reported_alive():\n        o.set_device_position(10)\n    sleep_until(s.was_reported_alive())\n    if s.count_at_firing_area() == 0 and not s.held_down(0):\n        o.set_device_position(11)\n    sleep_until(s.held_down(0.5))\n    o.set_device_position(12)\n    s.respawn()\n    if not s.was_reported_alive() and s.alive_count() == 3:\n        o.set_device_position(13)\n";
        let dir = std::env::temp_dir().join(format!("d1b-down-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        for (f, t) in [("m.es", ROOT), ("m_mission1.esp", "script main():\n    sleep(60)\n"), ("e.es", e)] {
            std::fs::write(dir.join(f), t).unwrap();
        }
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let _ = std::fs::remove_dir_all(&dir);
        let names = RowNames(HashMap::from([((g, "s".to_string()), (1, 7)), ((g, "o".to_string()), (4, 0))]));
        let world: Shared = Default::default();
        start(m, Arc::new(names), world.clone(), None);
        let moved = || -> Vec<f32> {
            std::thread::sleep(Duration::from_millis(400));
            world.lock().unwrap().commands.iter().filter_map(|c| if let Command::Object(_, ObjectOp::DevicePosition(p)) = c { Some(*p) } else { None }).collect()
        };
        let report = |n| {
            let mut w = world.lock().unwrap();
            let now = w.now();
            w.report_squad(k, Some(n), now);
        };
        assert_eq!(moved(), [0.0, 3.0, 10.0], "nobody before it is placed, all it was asked for after");
        report(3);
        assert_eq!(moved(), [0.0, 3.0, 10.0, 11.0], "nobody in the firing area is not nobody alive");
        report(0);
        assert_eq!(moved().len(), 4, "down for less than 0.5 s");
        assert_eq!(moved()[4..], [12.0, 13.0]);
        world.lock().unwrap().stop = true;
    }

    #[test]
    fn a_trigger_armed_again_asks_for_a_new_entry() {
        let e = "@activity_bundle(0x10)\nobject o\nplayer_trigger t\n\n@startup()\nscript go():\n    t.reset()\n    sleep_until(t.is_triggered())\n    o.create()\n    t.reset()\n    sleep_until(t.is_triggered())\n    o.destroy()\n";
        let t = RowKey { group: 0x10, kind: 29, index: 3 };
        let files = [("m.es", ROOT), ("m_mission1.esp", "script main():\n    sleep(60)\n"), ("e.es", e)];
        // the player was through it before the script armed it
        let (c, w) = asked("rearm", &files, &[("o", 4, 0), ("t", 29, 3)], |w| drop(w.triggered.insert(t)), 700);
        let o = RowKey { group: 0x10, kind: 4, index: 0 };
        assert_eq!(c, [Command::Object(o, ObjectOp::Create), Command::Rearm(t)]);
        w.lock().unwrap().triggered.insert(t);
        std::thread::sleep(Duration::from_millis(400));
        assert_eq!(w.lock().unwrap().commands.last(), Some(&Command::Object(o, ObjectOp::Destroy)));
        w.lock().unwrap().stop = true;
    }

    #[test]
    fn a_flag_opens_and_closes_its_button() {
        let button = "object _object\nobject_filter _object_filter\nactivity_flag _activity_flag\ninteractable _use\n\ndef user_import():\n    _use.import_only_bind(_object)\n    _activity_flag.import_only_bind(\"m_interact\")\n    _activity_flag.import_only_bind(_object.import_identifier())\n\ndef arm():\n    _use.clear()\n    _object.create()\n    _object_filter.add_players_with_activity_flag(_activity_flag)\n    _use.set_enabled_player_filter(_object_filter)\n    _activity_flag.activate()\n\ndef disarm():\n    _activity_flag.clear()\n\ndef used():\n    return _use.is_active()\n";
        let phase = "button a\nbutton b\n\nscript main():\n    a.arm()\n    b.arm()\n    sleep_until(a.used())\n    a.disarm()\n    sleep(60)\n";
        let rows = [("p1.a._object", 4, 1), ("p1.b._object", 4, 2)];
        let (a, b) = (RowKey { group: 0x10, kind: 4, index: 1 }, RowKey { group: 0x10, kind: 4, index: 2 });
        // a use from before it was armed does not count
        let (c, w) = asked("flag", &[("m.es", ROOT), ("m_mission1.esp", phase), ("button.esu", button)], &rows, |w| drop(w.used.insert(a)), 500);
        use ObjectOp::{Create, Disable, Enable};
        let made = [Command::Object(a, Create), Command::Object(a, Enable), Command::Object(b, Create), Command::Object(b, Enable)];
        assert_eq!(c, made);
        w.lock().unwrap().used.insert(a);
        std::thread::sleep(Duration::from_millis(400));
        // one name for both flags, and yet only the first button closes
        assert_eq!(w.lock().unwrap().commands[made.len() + 1..], [Command::Object(a, Disable)]);
        w.lock().unwrap().stop = true;
    }

    #[test]
    fn an_interactable_is_the_object_it_is_bound_to() {
        let button = "object _object\ninteractable _use\n\ndef user_import():\n    _use.import_only_bind(_object)\n\ndef arm():\n    _object.create()\n    _use.enable_all_players()\n\ndef used():\n    return _use.is_active()\n";
        let phase = "button b\n\nscript main():\n    b.arm()\n    sleep_until(b.used())\n    b._object.delete_object()\n    set_activity_complete()\n\nscript complete():\n    c_lifetime_script_utilities.get_lifetime_sensor().end_game(30)\n";
        let files = [("m.es", "@activity_bundle(0x10)\nm_mission1 p1\n"), ("button.esu", button), ("m_mission1.esp", phase)];
        // the row has no phase in front of its name
        let k = RowKey { group: 0x10, kind: 4, index: 7 };
        let (c, world) = asked("use", &files, &[("b._object", 4, 7)], |_| {}, 300);
        assert_eq!(c, [Command::Object(k, ObjectOp::Create), Command::Object(k, ObjectOp::Enable)]);
        world.lock().unwrap().used.insert(k);
        std::thread::sleep(Duration::from_millis(300));
        let c = world.lock().unwrap().commands.clone();
        assert!(c.ends_with(&[Command::Object(k, ObjectOp::Destroy), Command::Complete, Command::EndGame(30.0)]), "{c:?}");
    }

    #[test]
    fn phases_share_an_encounter_and_waits_do_not_hold_inside() {
        let e = "@activity_bundle(0x10)\nbool done = false\nstatic_array<squad, 2> sq\nplayer_monitor pm\n\ndef dead():\n    for i in range(0, 2):\n        if sq[i].alive_count() > 0:\n            return false\n    return true\n\ndef begin():\n    done = true\n\ndef ended():\n    return done\n";
        // the squads were never sensed: the first wait times out, and the second is met by its other half
        let p1 = "encounter_handle e\nobject o\n\ndef main():\n    sleep_until_timeout(e.dead(), 0.2)\n    sleep_until(e.dead() or e.pm.test_any_inside())\n    o.create()\n    e.begin()\n";
        let p2 = "encounter_handle e\nobject o\n\ndef main():\n    sleep_until(e.ended())\n    o.create()\n";
        let files = [("m.es", "@activity_bundle(0x10)\nm_mission1 p1\nm_mission2 p2\n"), ("e.es", e), ("m_mission1.esp", p1), ("m_mission2.esp", p2)];
        let rows = [("sq[0]", 1, 0), ("sq[1]", 1, 1), ("pm", 28, 2), ("p1.o", 4, 3), ("p2.o", 4, 4)];
        let monitor = RowKey { group: 0x10, kind: 28, index: 2 };
        let (c, _) = asked("share", &files, &rows, |w| w.monitors = HashMap::from([(monitor, (true, 1))]), 900);
        let o = |index| Command::Object(RowKey { group: 0x10, kind: 4, index }, ObjectOp::Create);
        assert_eq!(c, [o(3), o(4)]);
    }

    /// After a wipe the phase and the encounter it used begin again from nothing; one that was only asked keeps its
    /// count, and the phase before it stays done.
    #[test]
    fn a_wipe_begins_the_phase_again() {
        let fight = "@activity_bundle(0x10)\nbool open = false\nobject door\nsquad boss\nplayer_trigger t\n\n@startup()\nscript ready():\n    door.create()\n\ndef begin():\n    if open:\n        return\n    open = true\n    go.wake()\n\nscript go():\n    boss.place()\n    sleep_until(t.is_triggered())\n    sleep(60)\n";
        let count = "@activity_bundle(0x10)\nint tries = 0\nobject mark\n";
        let p1 = "encounter_handle count\nobject o\n\ndef main():\n    sleep(0.2)\n    o.create()\n";
        let p2 = "@hard_wipe()\nencounter_handle fight\nencounter_handle count\nobject o\nobject again\n\ndef main():\n    count.tries = count.tries + 1\n    if count.tries > 1:\n        again.create()\n        return\n    fight.begin()\n    sleep_until(fight.t.is_triggered())\n    o.create()\n    sleep(60)\n";
        let files = [("m.es", "@activity_bundle(0x10)\nm_mission1 p1\nm_mission2 p2\n"), ("fight.es", fight), ("count.es", count), ("m_mission1.esp", p1), ("m_mission2.esp", p2)];
        let rows = [("door", 4, 0), ("boss", 1, 1), ("t", 29, 2), ("p1.o", 4, 3), ("p2.o", 4, 4), ("p2.again", 4, 5)];
        let row = |kind, index| RowKey { group: 0x10, kind, index };
        let (c, w) = asked("wipe", &files, &rows, |_| {}, 900);
        let placed = |c: &Command| matches!(c, Command::Place(k) if *k == row(1, 1));
        assert!(c.contains(&Command::Object(row(4, 3), ObjectOp::Create)) && c.iter().any(placed), "{c:?}");
        w.lock().unwrap().triggered.insert(row(29, 2));
        std::thread::sleep(Duration::from_millis(400));
        {
            let mut w = w.lock().unwrap();
            assert!(w.objects_made.contains(&row(4, 4)) && w.placed.contains(&row(1, 1)));
            w.commands.clear();
            w.wipes += 1;
        }
        std::thread::sleep(Duration::from_millis(900));
        let w = w.lock().unwrap();
        // what the phase and its fight had made is taken back
        assert_eq!(w.commands[..3], [Command::Reset(row(1, 1)), Command::Reset(row(4, 4)), Command::Rearm(row(29, 2))], "{:?}", w.commands);
        // the door is the fight's from before: its own startup makes it again, beside the phase
        for index in [0, 5] {
            assert!(w.commands[3..].contains(&Command::Object(row(4, index), ObjectOp::Create)), "{:?}", w.commands);
        }
        assert_eq!(w.commands.len(), 6);
        assert!(w.commands.contains(&Command::Restarted) && w.triggered.is_empty() && !w.placed.contains(&row(1, 1)));
        assert!(w.finished, "the phase ended this time");
    }

    #[test]
    fn a_timer_runs_from_its_start() {
        let p = "timer t\nobject o\n\ndef main():\n    t.reset(0.5)\n    sleep(0.7)\n    if t.is_expired():\n        return\n    t.start()\n    sleep_until(t.is_expired())\n    o.create()\n";
        let files = [("m.es", "@activity_bundle(0x10)\nm_mission1 p1\n"), ("m_mission1.esp", p)];
        let (c, world) = asked("timer", &files, &[("p1.t", 17, 0), ("p1.o", 4, 1)], |_| {}, 900);
        assert!(c.is_empty(), "{c:?}");
        std::thread::sleep(Duration::from_millis(900));
        assert_eq!(world.lock().unwrap().commands.len(), 2);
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
        let phases: Vec<_> = w.commands.iter().filter_map(|c| if let Command::Phase { name: p, .. } = c { Some(p.as_str()) } else { None }).collect();
        assert_eq!(phases, ["cosmo_m0_phase00_highway_intro", "cosmo_m0_phase02_graveyard"]);
    }

    #[test]
    fn scripts_know_where_the_players_are() {
        // (`n` of the function is its own, not the file's; the count of a bool array; whole division)
        let e = "@activity_bundle(0x062dd95d)\nint n = 7\nstatic_array<bool, 3> seen\nobject o\nsquad s\ndevice d\n\n@startup()\nscript go():\n    int n = 9 // 2\n    o.set_device_position(n)\n    other()\n    sleep_until(s.area_entered())\n    if not s.area_passed() and not s.was_away():\n        o.set_device_position(1)\n    sleep_until(s.area_passed())\n    d.set_device_position(1)\n    sleep_until(s.was_away() and not s.everyone_standing())\n    o.set_device_position(2)\n\ndef other():\n    o.set_device_position(n + len(seen))\n";
        let root = "@activity_bundle(0x10)\n@phase(\"p1\", \"a\")\nm_mission1 p1\nencounter_handle e\n";
        let dir = std::env::temp_dir().join(format!("d1b-areas-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("m")).unwrap();
        for (f, text) in [("m.es", root), ("m/m_mission1.esp", "def main():\n    sleep(60)\n"), ("m/e.es", e)] {
            std::fs::write(dir.join(f), text).unwrap();
        }
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let _ = std::fs::remove_dir_all(&dir);
        let g = 0x062d_d95d;
        let names = HashMap::from([((g, "o".to_string()), (4, 1)), ((g, "s".to_string()), (1, 2)), ((g, "d".to_string()), (22, 3))]);
        let world: Shared = Default::default();
        world.lock().unwrap().ready = true;
        start(m, Arc::new(RowNames(names)), world.clone(), None);
        let moved = || {
            std::thread::sleep(TICK * 5);
            std::mem::take(&mut world.lock().unwrap().commands).into_iter()
                .filter_map(|c| if let Command::Object(k, ObjectOp::DevicePosition(p)) = c { Some((k.kind, p)) } else { None }).collect::<Vec<_>>()
        };
        assert_eq!(moved(), [(4, 4.0), (4, 10.0)]);
        world.lock().unwrap().areas_change(HashSet::from([g]), HashSet::new());
        assert_eq!(moved(), [(4, 1.0)]);
        world.lock().unwrap().areas_change(HashSet::from([g]), HashSet::from([g]));
        assert_eq!(moved(), [(22, 1.0)]);
        world.lock().unwrap().areas_change(HashSet::from([5]), HashSet::from([g]));
        assert_eq!(moved(), []);
        world.lock().unwrap().somebody_down = true;
        assert_eq!(moved(), [(4, 2.0)]);
        world.lock().unwrap().stop = true;
    }

    #[test]
    fn whoever_runs_past_the_graveyard_is_let_on() {
        let Some(dir) = mission_dir("act_cosmo_m0_highway") else { return };
        let m = Arc::new(Mission::load("act_cosmo_m0_highway", &dir).unwrap());
        let names = Arc::new(RowNames::load(&rows_file(), &HashSet::from([m.group, 0x9243_DFFB])).unwrap());
        let world: Shared = Default::default();
        world.lock().unwrap().ready = true;
        start(m.clone(), names, world.clone(), Some(fnv1("graveyard")));
        let last = || world.lock().unwrap().commands.iter().filter_map(|c| if let Command::Phase { name: p, .. } = c { Some(p.clone()) } else { None }).last();
        std::thread::sleep(Duration::from_millis(1500));
        assert_eq!(last().as_deref(), Some("cosmo_m0_phase02_graveyard"), "none of the Fallen is dead, the player is not across");
        // pt_obj_backup_adv, in the doorway that the objective's marker shows
        world.lock().unwrap().triggered.insert(RowKey { group: m.group, kind: 29, index: 39 });
        std::thread::sleep(Duration::from_millis(1500));
        world.lock().unwrap().stop = true;
        assert_eq!(last().as_deref(), Some("cosmo_m0_phase03_hangar"));
    }

    #[test]
    fn a_start_where_the_mission_begins_skips_nothing() {
        // the third phase is back where the first was
        let root = "@activity_bundle(0x10)\n@phase(\"p1\", \"a\")\n@phase(\"p2\", 0x99)\n@phase(\"p3\", \"a\")\nm_mission1 p1\nm_mission2 p2\nm_mission3 p3\n";
        let main = "def main():\n    pass\n";
        let dir = std::env::temp_dir().join(format!("d1b-start-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        for (f, text) in [("m.es", root), ("m_mission1.esp", main), ("m_mission2.esp", main), ("m_mission3.esp", main)] {
            std::fs::write(dir.join(f), text).unwrap();
        }
        let m = Arc::new(Mission::load("m", &dir).unwrap());
        let _ = std::fs::remove_dir_all(&dir);
        let phases = |from| {
            let world: Shared = Default::default();
            start(m.clone(), Arc::new(RowNames(HashMap::new())), world.clone(), Some(from));
            std::thread::sleep(Duration::from_millis(200));
            let w = world.lock().unwrap();
            w.commands.iter().filter_map(|c| if let Command::Phase { name: p, .. } = c { Some(p.clone()) } else { None }).collect::<Vec<_>>()
        };
        assert_eq!(phases(fnv1("a")), ["p1", "p2", "p3"]);
        assert_eq!(phases(0x99), ["p1", "p2", "p3"], "the first phase waits for the player, then the second");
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
            let b = Breach(shared, m);
            assert_eq!(b.news(), ["o_chest_primary_weapon Create"], "the chest is there from the start (breach_chest)");
            b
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
            let mut w = self.0.lock().unwrap();
            let now = w.now();
            w.report_squad(Breach::row(squad), Some(n), now);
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
                    // the mines are not part of any wave (the_mines_arm_in_turn)
                    Command::Object(k, _) if k.group == BREACH && name(k).starts_with("o_fallen_tripwire") => None,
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
        let mut run = Run { mission: b.1.clone(), names: Breach::names(), world: b.0.clone(), objs: Default::default(), holding: HashSet::new(), stage: Arc::new(Live(Instant::now())), why: BTreeSet::new(), asking: false, me: None, wipes: 0, building: None, orders: HashMap::new(), writing: None };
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
    fn the_mines_arm_in_turn() {
        if mission_dir("act_cosmo_m0_highway").is_none() {
            return;
        }
        let b = Breach::start(|t| t);
        b.trigger("pt_tripmines");
        std::thread::sleep(Duration::from_secs(3));
        let mines: Vec<RowKey> = (1..8).map(|n| Breach::row(&format!("o_fallen_tripwire_{n}"))).collect();
        let armed: Vec<RowKey> = (b.0.lock().unwrap().commands.iter())
            .filter_map(|c| if let Command::Object(k, ObjectOp::DevicePosition(1.0)) = c { Some(*k) } else { None })
            .collect();
        assert_eq!(armed, mines);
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
