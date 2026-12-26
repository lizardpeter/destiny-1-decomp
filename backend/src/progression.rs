//! Progression: XP, ranks and the policies that scale and cap them, as the game computes them.
//!
//! Every function here is the Rust form of a faithful reconstruction in `src/` (named at each
//! function), with the same arithmetic: 32-bit wrapping adds, the step walk's signed compares, the
//! x86 float conversions (cvttss2si gives `i32::MIN` out of range) and the same order of effects.
//! The definitions are the original ones, read from the tags extracted from the game's packages
//! (`analysis/ps4-0133/investment/`, docs/investment.md) with the client's layouts. Checked against
//! the original functions by `tests/replay/verify_backend_progression.py`.

use std::collections::HashMap;
use std::sync::OnceLock;

mod tags {
    include!(concat!(env!("OUT_DIR"), "/investment_tags.rs"));
}

pub(crate) fn i16_at(b: &[u8], o: usize) -> i16 {
    i16::from_le_bytes(b[o..o + 2].try_into().unwrap())
}
fn i32_at(b: &[u8], o: usize) -> i32 {
    i32::from_le_bytes(b[o..o + 4].try_into().unwrap())
}
pub(crate) fn u32_at(b: &[u8], o: usize) -> u32 {
    u32::from_le_bytes(b[o..o + 4].try_into().unwrap())
}
pub(crate) fn i64_at(b: &[u8], o: usize) -> i64 {
    i64::from_le_bytes(b[o..o + 8].try_into().unwrap())
}
fn f32_at(b: &[u8], o: usize) -> f32 {
    f32::from_le_bytes(b[o..o + 4].try_into().unwrap())
}

/// A tag array at `o`: a 64-bit count and an offset relative to the offset field; the
/// elements follow a 16-byte header there. Returns (count, offset of the first element).
pub(crate) fn tag_array(b: &[u8], o: usize) -> (i64, usize) {
    let count = i64_at(b, o);
    let start = (o as i64 + 8 + i64_at(b, o + 8) + 0x10) as usize;
    (count, start)
}

/// One instruction of an unlock expression (8 bytes: i8 opcode, i32 operand at +4).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct UnlockOp {
    pub opcode: i8,
    pub operand: i32,
}

pub(crate) fn expression(b: &[u8], o: usize) -> Vec<UnlockOp> {
    let (count, start) = tag_array(b, o);
    (0..count.max(0) as usize)
        .map(|i| UnlockOp { opcode: b[start + 8 * i] as i8, operand: i32_at(b, start + 8 * i + 4) })
        .collect()
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Step {
    pub cost: i32,
    /// Step +4: -1 none; otherwise reaching the step refreshes derived state.
    pub on_reach: i16,
}

/// A policy (0x40 bytes, `ProgressionPolicy` in include/spasaha/investment/progression.h).
#[derive(Clone, Debug, PartialEq)]
pub struct Policy {
    pub combine: i8,
    /// Whether the expression's tag array has a nonzero (low 32 bits of the) count (0028eba0).
    pub has_expression: bool,
    pub expression: Vec<UnlockOp>,
    pub min_rank: i32,
    pub max_rank: i32,
    pub bound_margin_min: i32,
    pub bound_margin_max: i32,
    pub needs_no_budget: u8,
    pub needs_flag_4: u8,
    pub needs_not_flag_4: u8,
    pub needs_flag_5: u8,
    pub needs_not_flag_5: u8,
    pub multiplier: f32,
    pub cap_a: i32,
    pub cap_b: i32,
    pub rank_cap: i32,
}

/// A progression definition (0x38-byte row of the progression table).
#[derive(Clone, Debug, PartialEq)]
pub struct Progression {
    pub hash: u32,
    pub scope: i8,
    pub repeat_last: bool,
    pub steps: Vec<Step>,
    pub policies: Vec<Policy>,
    pub account_slot: i16,
}

/// A grant category (0x28-byte row): the progressions an amount goes to and the unlock
/// counters it also adds to.
#[derive(Clone, Debug, PartialEq)]
pub struct GrantCategory {
    pub hash: u32,
    pub all_items: bool,
    pub progressions: Vec<i16>,
    /// (counter, has condition, condition)
    pub counters: Vec<(u16, bool, Vec<UnlockOp>)>,
}

pub struct Definitions {
    pub progressions: Vec<Progression>,
    pub categories: Vec<GrantCategory>,
    /// Definitions globals +0x166: the character level progression.
    pub level_progression: i16,
    /// Definitions globals +0x16a: what a character's experience goes to after the last level.
    pub after_level_progression: i16,
}

/// The progression table is investment root +0x338, the grant categories +0x358, the globals
/// +0xa8 (definitions manager slots +0x1b8, +0x1b0, +0x68).
const ROOT_PROGRESSIONS: u32 = 0x338;
const ROOT_CATEGORIES: u32 = 0x358;
const ROOT_GLOBALS: u32 = 0xa8;

pub(crate) fn tag(root_offset: u32) -> &'static [u8] {
    tags::TAGS.iter().find(|t| t.1 == Some(root_offset)).map(|t| t.2).expect("investment tag")
}

fn parse_progression(b: &[u8], r: usize) -> Progression {
    let (n, s) = tag_array(b, r + 8);
    let steps = (0..n.max(0) as usize)
        .map(|i| Step { cost: i32_at(b, s + 8 * i), on_reach: i16_at(b, s + 8 * i + 4) })
        .collect();
    let (n, s) = tag_array(b, r + 0x18);
    let policies = (0..n.max(0) as usize)
        .map(|i| {
            let p = s + 0x40 * i;
            Policy {
                combine: b[p] as i8,
                has_expression: i32_at(b, p + 8) != 0,
                expression: expression(b, p + 8),
                min_rank: i32_at(b, p + 0x18),
                max_rank: i32_at(b, p + 0x1c),
                bound_margin_min: i32_at(b, p + 0x20),
                bound_margin_max: i32_at(b, p + 0x24),
                needs_no_budget: b[p + 0x2a],
                needs_flag_4: b[p + 0x2b],
                needs_not_flag_4: b[p + 0x2c],
                needs_flag_5: b[p + 0x2d],
                needs_not_flag_5: b[p + 0x2e],
                multiplier: f32_at(b, p + 0x30),
                cap_a: i32_at(b, p + 0x34),
                cap_b: i32_at(b, p + 0x38),
                rank_cap: i32_at(b, p + 0x3c),
            }
        })
        .collect();
    Progression {
        hash: u32_at(b, r),
        scope: b[r + 4] as i8,
        repeat_last: b[r + 5] != 0,
        steps,
        policies,
        account_slot: i16_at(b, r + 0x30),
    }
}

fn parse_category(b: &[u8], r: usize) -> GrantCategory {
    let (n, s) = tag_array(b, r + 8);
    let progressions = (0..n.max(0) as usize).map(|i| i16_at(b, s + 2 * i)).collect();
    let (n, s) = tag_array(b, r + 0x18);
    let counters = (0..n.max(0) as usize)
        .map(|i| {
            let e = s + 0x18 * i;
            (u16::from_le_bytes([b[e], b[e + 1]]), i32_at(b, e + 8) != 0, expression(b, e + 8))
        })
        .collect();
    GrantCategory { hash: u32_at(b, r), all_items: b[r + 4] != 0, progressions, counters }
}

/// Rows of a table tag: the tag data's array at +8.
fn rows(b: &'static [u8], size: usize) -> impl Iterator<Item = usize> {
    let (n, s) = tag_array(b, 8);
    (0..n.max(0) as usize).map(move |i| s + size * i)
}

pub fn definitions() -> &'static Definitions {
    static D: OnceLock<Definitions> = OnceLock::new();
    D.get_or_init(|| {
        let p = tag(ROOT_PROGRESSIONS);
        let c = tag(ROOT_CATEGORIES);
        let g = tag(ROOT_GLOBALS);
        Definitions {
            progressions: rows(p, 0x38).map(|r| parse_progression(p, r)).collect(),
            categories: rows(c, 0x28).map(|r| parse_category(c, r)).collect(),
            level_progression: i16_at(g, 8 + 0x166),
            after_level_progression: i16_at(g, 8 + 0x16a),
        }
    })
}

impl Definitions {
    /// Definitions manager +0x478 (unchecked in the client; out of range is no definition here).
    pub fn progression(&self, index: i16) -> Option<&Progression> {
        usize::try_from(index).ok().and_then(|i| self.progressions.get(i))
    }
}

// ---- arithmetic as the client does it ----

fn cvtt(f: f32) -> i32 {
    // cvttss2si: NaN and out-of-range values give the "integer indefinite" i32::MIN.
    if f.is_nan() || f >= 2147483648.0 || f < -2147483648.0 {
        i32::MIN
    } else {
        f as i32
    }
}

/// progression_walk_steps (00274af0): (completed, remaining, next cost, step index). With no
/// definition or no steps: (-1, total, 0, -1).
pub fn walk_steps(def: Option<&Progression>, total: i32) -> (i32, i32, i32, i32) {
    let Some(def) = def.filter(|d| !d.steps.is_empty()) else { return (-1, total, 0, -1) };
    let n = def.steps.len() as i32;
    let (mut index, mut done, mut left) = (0i32, 0i32, total);
    loop {
        let cost = def.steps[index as usize].cost;
        if left < cost {
            break;
        }
        left = left.wrapping_sub(cost);
        index += 1;
        if def.repeat_last && index > n - 1 {
            index = n - 1;
        }
        done += 1;
        if index >= n {
            break;
        }
    }
    let next = if index < n { def.steps[index as usize].cost.max(0) } else { 0 };
    (done, left, next, index)
}

/// What the unlock expressions read: the profile's unlock flags and counters.
pub trait UnlockState {
    /// 0028cfe0
    fn flag(&self, index: i32) -> u8;
    /// 0028d160
    fn counter(&self, index: i32) -> i32;
}

/// The profile's unlock state (profile +4): 0x2000 flag bytes, then 0x800 counters.
#[derive(Clone, Debug, PartialEq, serde::Serialize, serde::Deserialize)]
pub struct Unlocks {
    pub flags: Vec<u8>,
    pub counters: Vec<i32>,
}

impl Default for Unlocks {
    fn default() -> Self {
        Unlocks { flags: vec![0; 0x2000], counters: vec![0; 0x800] }
    }
}

impl UnlockState for Unlocks {
    /// unlock_flag_set (0028cfe0): set when the byte is 2; the index is the register's low 16 bits.
    fn flag(&self, index: i32) -> u8 {
        let i = index as u16 as usize;
        (i <= 0x1fff && self.flags.get(i) == Some(&2)) as u8
    }
    /// unlock_counter_value (0028d160)
    fn counter(&self, index: i32) -> i32 {
        let i = index as u16 as usize;
        if i <= 0x7ff { self.counters.get(i).copied().unwrap_or(0) } else { 0 }
    }
}

/// The client's `idiv` traps on `i32::MIN / -1` and `i32::MIN % -1` in an unlock expression (B0203): the
/// client process dies there, so a grant that reaches it has no outcome to reproduce.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Trap;

/// unlock_expression_value (0028e590).
pub fn evaluate(ops: &[UnlockOp], state: &dyn UnlockState) -> Result<i32, Trap> {
    if ops.is_empty() {
        return Ok(0);
    }
    let mut stack = [0i32; 64];
    let mut top: i32 = -1;
    for op in ops {
        let push = |top: &mut i32, stack: &mut [i32; 64], v: i32| -> bool {
            if *top > 62 {
                *top += 1;
                return false;
            }
            *top += 1;
            stack[*top as usize] = v;
            true
        };
        match op.opcode {
            1 => {
                if *&top > 62 {
                    top += 1;
                    break;
                }
                let v = state.flag(op.operand) as i32;
                push(&mut top, &mut stack, v);
            }
            0x0a => {
                if top > 62 {
                    top += 1;
                    break;
                }
                let v = state.counter(op.operand);
                push(&mut top, &mut stack, v);
            }
            0x0b => {
                if !push(&mut top, &mut stack, op.operand) {
                    break;
                }
            }
            2 => {
                if top < 0 {
                    return Ok(0);
                }
                stack[top as usize] = (stack[top as usize] == 0) as i32;
            }
            0x15 => {
                if top < 0 {
                    return Ok(0);
                }
                stack[top as usize] = stack[top as usize].wrapping_neg();
            }
            code => {
                if top <= 0 {
                    break;
                }
                let (a, b) = (stack[top as usize - 1], stack[top as usize]);
                let v = match code {
                    3 => (a != 0 || b != 0) as i32,
                    4 => (a != 0 && b != 0) as i32,
                    5 => !(a != 0 || b != 0) as i32,
                    6 | 9 => (a != b) as i32,
                    7 => !(a != 0 && b != 0) as i32,
                    8 => (a == b) as i32,
                    0x0c => (a > b) as i32,
                    0x0d => (a >= b) as i32,
                    0x0e => (a < b) as i32,
                    0x0f => (a <= b) as i32,
                    0x10 => a.wrapping_add(b),
                    0x11 => a.wrapping_sub(b),
                    0x12 => a.wrapping_mul(b),
                    0x13 | 0x14 if a == i32::MIN && b == -1 => return Err(Trap),
                    0x13 if b != 0 => a / b,
                    0x14 if b != 0 => a % b,
                    _ => return Ok(0),
                };
                stack[top as usize - 1] = v;
                top -= 1;
            }
        }
    }
    Ok(if top == 0 { stack[0] } else { 0 })
}

/// unlock_expression_holds (0028e530) for a condition known to be present.
pub fn holds(ops: &[UnlockOp], state: &dyn UnlockState) -> Result<bool, Trap> {
    Ok(evaluate(ops, state)? != 0)
}

/// What a grant is applied for (`ProgressionTarget`).
#[derive(Clone, Copy, Debug, PartialEq, Default)]
pub struct Target {
    pub rank_budget: i32,
    pub flag_4: u8,
    pub flag_5: u8,
}

/// A progression record (0x8080176B): total and two more accumulators, and its progression.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Default, serde::Serialize, serde::Deserialize)]
pub struct Record {
    pub total: i32,
    pub accumulator_a: i32,
    pub accumulator_b: i32,
    pub progression: i16,
}

/// Effects a grant has besides its records, in the order the client makes them.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Event {
    /// 0026a4a0(context, cause, progression, rank): a rank was reached.
    RankReached { progression: u16, rank: i32 },
    /// 0028d4f0(context, counter, amount)
    CounterAdd { counter: u16, amount: i32 },
}

fn combine(mode: i8, acc: u8, clause: u8) -> u8 {
    // the operators at 0190fba0 (other modes read past the table; no shipped policy has one)
    if mode == 1 {
        acc & clause
    } else {
        acc | clause
    }
}

/// progression_policy_applies (00274fd0).
pub fn policy_applies(p: &Policy, state: &dyn UnlockState, t: &Target, rank: i32, bound: i32) -> Result<bool, Trap> {
    let mut acc = (p.combine == 1) as u8;
    let mut any = false;
    if p.has_expression {
        acc = combine(p.combine, (p.combine == 1) as u8, (evaluate(&p.expression, state)? != 0) as u8);
        any = true;
    }
    let mut clause = |acc: &mut u8, v: u8| {
        *acc = combine(p.combine, *acc, v);
        any = true;
    };
    if p.min_rank > 0 {
        clause(&mut acc, (p.min_rank <= rank) as u8);
    }
    if p.max_rank > 0 {
        clause(&mut acc, (p.max_rank >= rank) as u8);
    }
    if bound != 0 {
        if p.bound_margin_min > 0 {
            clause(&mut acc, (bound.wrapping_sub(p.bound_margin_min) >= rank) as u8);
        }
        if p.bound_margin_max > 0 {
            clause(&mut acc, (bound.wrapping_sub(p.bound_margin_max) < rank) as u8);
        }
    }
    if p.needs_flag_4 != 0 {
        clause(&mut acc, t.flag_4);
    }
    if p.needs_not_flag_4 != 0 {
        clause(&mut acc, (t.flag_4 == 0) as u8);
    }
    if p.needs_flag_5 != 0 {
        clause(&mut acc, t.flag_5);
    }
    if p.needs_not_flag_5 != 0 {
        clause(&mut acc, (t.flag_5 == 0) as u8);
    }
    if p.needs_no_budget != 0 {
        clause(&mut acc, (t.rank_budget <= 0 && t.rank_budget != -1) as u8);
    }
    Ok(if any { acc != 0 } else { true })
}

/// progression_rank_cap (00274c10).
pub fn rank_cap(def: &Progression, state: &dyn UnlockState, t: &Target, record: &Record) -> Result<i32, Trap> {
    let mut cap = 0;
    for p in &def.policies {
        if p.rank_cap == 0 {
            continue;
        }
        let rank = walk_steps(Some(def), record.total).0;
        if policy_applies(p, state, t, rank, 0)? {
            cap = if cap == 0 { p.rank_cap } else { cap.min(p.rank_cap) };
        }
    }
    Ok(cap)
}

/// progression_policy_terms (00275220): (multiplier, cap A, cap B).
pub fn policy_terms(
    def: &Progression,
    state: &dyn UnlockState,
    t: &Target,
    rank: i32,
    bound: i32,
) -> Result<(f32, i32, i32), Trap> {
    let (mut m, mut a, mut b) = (1.0f32, 0i32, 0i32);
    for p in &def.policies {
        if !policy_applies(p, state, t, rank, bound)? {
            continue;
        }
        m *= p.multiplier;
        if p.cap_a != 0 {
            a = if a == 0 { p.cap_a } else { a.min(p.cap_a) };
        }
        if p.cap_b != 0 {
            b = if b == 0 { p.cap_b } else { b.min(p.cap_b) };
        }
    }
    Ok((m, a, b))
}

/// progression_apply_to_record (00275370): applies part of `amount` to the record, up to the
/// next step, under the policies; returns how much of the (unscaled) amount it used. The
/// definition must exist (the client reads it unchecked once the multiplier matters: B0201).
pub fn apply_to_record(
    def: &Progression,
    state: &dyn UnlockState,
    t: &mut Target,
    record: &mut Record,
    amount: i32,
    events: &mut Vec<Event>,
) -> Result<i32, Trap> {
    let cap_rank = rank_cap(def, state, t, record)?;
    let rank = walk_steps(Some(def), record.total).0;
    let (mult, cap_a, cap_b) = policy_terms(def, state, t, rank, cap_rank)?;
    if mult.is_finite() && 0.001f32 > mult.abs() {
        return Ok(amount);
    }
    let (_, into, step_cost, index) = walk_steps(Some(def), record.total);
    let n = def.steps.len() as i64;
    let scaled = cvtt(amount as f32 * mult);
    let (mut delta, mut used);
    if amount >= 0 {
        delta = step_cost.wrapping_sub(into).min(scaled);
        used = if index as i64 == n && !def.repeat_last { amount } else { 0 };
    } else {
        let first = def.steps.iter().position(|s| s.cost != 0).unwrap_or(def.steps.len()) as i32;
        if index == first {
            delta = into.wrapping_neg().max(scaled);
            used = amount;
        } else {
            delta = (!into).max(scaled);
            used = 0;
        }
    }
    if cap_a != 0 && record.accumulator_a.wrapping_add(delta) > cap_a {
        delta = cap_a.wrapping_sub(record.accumulator_a).max(0);
    }
    if cap_b != 0 && record.accumulator_b.wrapping_add(delta) > cap_b {
        delta = cap_b.wrapping_sub(record.accumulator_b).max(0);
    }
    if cap_rank != 0 {
        let mut limit = 0i32;
        if !def.steps.is_empty() && cap_rank > 0 {
            let n = def.steps.len() as i32;
            if def.repeat_last {
                let mut i = 0i32;
                for _ in 0..cap_rank {
                    limit = limit.wrapping_add(def.steps[i as usize].cost);
                    i = (i + 1).min(n - 1);
                }
            } else {
                for s in &def.steps[..cap_rank.min(n) as usize] {
                    limit = limit.wrapping_add(s.cost);
                }
            }
        }
        if record.total.wrapping_add(delta) > limit {
            delta = limit.wrapping_sub(record.total).max(0);
        }
    }
    if delta == 0 {
        used = amount;
    }
    let old_rank = walk_steps(Some(def), record.total).0;
    record.total = record.total.wrapping_add(delta);
    record.accumulator_a = record.accumulator_a.wrapping_add(delta);
    record.accumulator_b = record.accumulator_b.wrapping_add(delta);
    let new_rank = walk_steps(Some(def), record.total).0;
    if new_rank > old_rank {
        for k in old_rank..new_rank {
            events.push(Event::RankReached { progression: record.progression as u16, rank: k });
        }
        if t.rank_budget != -1 {
            t.rank_budget = t.rank_budget.wrapping_add(old_rank.wrapping_sub(new_rank)).max(0);
        }
    }
    if used != 0 {
        return Ok(used);
    }
    let back = delta as f32 / mult;
    Ok(cvtt(if amount >= 0 { back.ceil() } else { back.floor() }))
}

/// The caller's loop (00274230): apply until the amount is used, while what is left keeps its sign.
pub fn apply_all(
    def: &Progression,
    state: &dyn UnlockState,
    t: &mut Target,
    record: &mut Record,
    amount: i32,
    events: &mut Vec<Event>,
) -> Result<(), Trap> {
    if amount == 0 {
        return Ok(());
    }
    let mut left = amount;
    loop {
        left = left.wrapping_sub(apply_to_record(def, state, t, record, left, events)?);
        let more = if amount > 0 { left > 0 } else { (amount & left) < 0 };
        if !more {
            return Ok(());
        }
    }
}

/// An inventory item as a grant sees it: its entry id, equipped state and own progression record.
#[derive(Clone, Debug, PartialEq)]
pub struct ItemProgress {
    pub id: u64,
    pub equipped: bool,
    pub record: Record,
}

/// The records a grant can reach: the account's slots, the active character's list, its items.
pub struct Owner<'a> {
    pub account: &'a mut [Record],
    pub character: &'a mut Vec<Record>,
    pub items: &'a mut [ItemProgress],
}

/// What a grant was given for (`GrantSnapshot`): items it is for, rank budgets per record.
#[derive(Default)]
pub struct Snapshot {
    pub items: Vec<u64>,
    /// (which record, budget); the last match wins
    pub budgets: Vec<(RecordRef, i32)>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RecordRef {
    Account(usize),
    Character(usize),
    Item(usize),
}

impl Snapshot {
    fn budget(&self, r: RecordRef) -> i32 {
        self.budgets.iter().rev().find(|b| b.0 == r).map_or(-1, |b| b.1)
    }
}

/// progression_grant_category (00274230). On `Err` the client would have died part way through: the
/// records and events are then partly applied and must be discarded by the caller.
pub fn grant_category(
    defs: &Definitions,
    category: &GrantCategory,
    owner: &mut Owner,
    snapshot: &Snapshot,
    state: &dyn UnlockState,
    amount: i32,
    events: &mut Vec<Event>,
) -> Result<(), Trap> {
    for &progression in &category.progressions {
        let Some(def) = defs.progression(progression) else { continue };
        match def.scope {
            2 => {
                for (i, item) in owner.items.iter_mut().enumerate() {
                    if item.record.progression != progression {
                        continue;
                    }
                    let listed = category.all_items || snapshot.items.contains(&item.id);
                    let mut t = Target {
                        rank_budget: snapshot.budget(RecordRef::Item(i)),
                        flag_4: listed as u8,
                        flag_5: item.equipped as u8,
                    };
                    apply_all(def, state, &mut t, &mut item.record, amount, events)?;
                }
            }
            1 => {
                for (i, record) in owner.character.iter_mut().enumerate() {
                    if record.progression != progression {
                        continue;
                    }
                    let mut t = Target { rank_budget: snapshot.budget(RecordRef::Character(i)), ..Target::default() };
                    apply_all(def, state, &mut t, record, amount, events)?;
                }
            }
            0 => {
                let slot = def.account_slot as usize;
                if let Some(record) = owner.account.get_mut(slot).filter(|r| r.progression == progression) {
                    let mut t = Target { rank_budget: snapshot.budget(RecordRef::Account(slot)), ..Target::default() };
                    apply_all(def, state, &mut t, record, amount, events)?;
                }
            }
            _ => {}
        }
    }
    for (counter, has_condition, condition) in &category.counters {
        if !has_condition || holds(condition, state)? {
            events.push(Event::CounterAdd { counter: *counter, amount });
        }
    }
    Ok(())
}

/// The level a character's records give (the level progression's completed steps; 0 without
/// a record).
pub fn character_level(defs: &Definitions, records: &[Record]) -> i32 {
    records
        .iter()
        .find(|r| r.progression == defs.level_progression)
        .map_or(0, |r| walk_steps(defs.progression(r.progression), r.total).0.max(0))
}

#[allow(dead_code)]
pub fn index_by_hash(defs: &Definitions) -> HashMap<u32, usize> {
    defs.progressions.iter().enumerate().map(|(i, p)| (p.hash, i)).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    struct NoUnlocks;
    impl UnlockState for NoUnlocks {
        fn flag(&self, _: i32) -> u8 {
            0
        }
        fn counter(&self, _: i32) -> i32 {
            0
        }
    }

    #[test]
    fn level_table_from_the_packages() {
        let d = definitions();
        assert_eq!((d.level_progression, d.after_level_progression), (117, 118));
        let lv = d.progression(117).unwrap();
        assert_eq!(lv.scope, 1);
        assert_eq!(lv.steps.len(), 40);
        let costs: Vec<i32> = lv.steps.iter().map(|s| s.cost).collect();
        let mut want = vec![0, 900, 4100, 5000, 6000, 7000, 8000];
        want.extend([9000; 30]);
        want.extend([10000, 15000, 20000]);
        assert_eq!(costs, want);
        assert_eq!(walk_steps(Some(lv), 346000).0, 40);
        assert_eq!(walk_steps(Some(lv), 899).0, 1);
        assert_eq!(walk_steps(Some(lv), 900).0, 2);
        assert_eq!(d.categories.len(), 204);
        assert_eq!(d.progressions.len(), 252);
    }

    #[test]
    fn evaluator_edges() {
        let s = NoUnlocks;
        let imm = |v| UnlockOp { opcode: 0x0b, operand: v };
        let op = |c| UnlockOp { opcode: c, operand: 0 };
        assert_eq!(evaluate(&[], &s), Ok(0));
        assert_eq!(evaluate(&[imm(7), imm(3), op(0x11)], &s), Ok(4));
        assert_eq!(evaluate(&[imm(7), imm(0), op(0x13)], &s), Ok(0));
        assert_eq!(evaluate(&[imm(i32::MIN), imm(-1), op(0x14)], &s), Err(Trap));
        // a binary operator with one value ends the expression with that value
        assert_eq!(evaluate(&[imm(9), op(0x10), imm(1), imm(2)], &s), Ok(9));
        assert_eq!(evaluate(&[imm(1), imm(2)], &s), Ok(0));
    }

    /// The cases verify_backend_progression.py ran through the original chain: it sets
    /// D1_PROGRESSION_REPLAY to a directory holding cases.json and reads results.json back.
    #[test]
    #[ignore]
    fn replay_cases() {
        #[derive(serde::Deserialize)]
        struct Case {
            unlocks: usize,
            category: i16,
            amount: i32,
            account: Vec<Record>,
            character: Vec<Record>,
            items: Vec<(u64, bool, Record)>,
            snapshot_items: Vec<u64>,
            budgets: Vec<(u8, usize, i32)>,
        }
        #[derive(serde::Deserialize)]
        struct Input {
            unlocks: Vec<Unlocks>,
            cases: Vec<Case>,
            /// (unlock state, ops as (opcode, operand))
            expressions: Vec<(usize, Vec<(i8, i32)>)>,
        }
        #[derive(serde::Serialize)]
        struct Output {
            grants: Vec<Outcome>,
            /// None where the client traps
            expressions: Vec<Option<i32>>,
        }
        #[derive(serde::Serialize)]
        struct Outcome {
            trapped: bool,
            account: Vec<Record>,
            character: Vec<Record>,
            items: Vec<Record>,
            events: Vec<(u8, u16, i32)>,
        }
        let dir = std::path::PathBuf::from(std::env::var("D1_PROGRESSION_REPLAY").expect("D1_PROGRESSION_REPLAY"));
        let input: Input = serde_json::from_slice(&std::fs::read(dir.join("cases.json")).unwrap()).unwrap();
        let defs = definitions();
        let expressions = input
            .expressions
            .iter()
            .map(|(state, ops)| {
                let ops: Vec<UnlockOp> = ops.iter().map(|&(opcode, operand)| UnlockOp { opcode, operand }).collect();
                evaluate(&ops, &input.unlocks[*state]).ok()
            })
            .collect();
        let mut out = Vec::new();
        for mut c in input.cases {
            let category = &defs.categories[c.category as usize];
            let mut items: Vec<ItemProgress> =
                c.items.iter().map(|&(id, equipped, record)| ItemProgress { id, equipped, record }).collect();
            let refs = |(kind, i, budget): (u8, usize, i32)| {
                let r = match kind {
                    0 => RecordRef::Account(i),
                    1 => RecordRef::Character(i),
                    _ => RecordRef::Item(i),
                };
                (r, budget)
            };
            let snapshot = Snapshot { items: c.snapshot_items.clone(), budgets: c.budgets.iter().copied().map(refs).collect() };
            let mut events = Vec::new();
            let mut owner = Owner { account: &mut c.account, character: &mut c.character, items: &mut items };
            let r = grant_category(defs, category, &mut owner, &snapshot, &input.unlocks[c.unlocks], c.amount, &mut events);
            out.push(Outcome {
                trapped: r.is_err(),
                account: c.account,
                character: c.character,
                items: items.iter().map(|i| i.record).collect(),
                events: events
                    .iter()
                    .map(|e| match *e {
                        Event::RankReached { progression, rank } => (1, progression, rank),
                        Event::CounterAdd { counter, amount } => (2, counter, amount),
                    })
                    .collect(),
            });
        }
        let output = Output { grants: out, expressions };
        std::fs::write(dir.join("results.json"), serde_json::to_vec(&output).unwrap()).unwrap();
    }
}
