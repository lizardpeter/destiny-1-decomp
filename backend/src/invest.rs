//! Investment ("world server") messages carried in BAP client_to_world_server_request (10) /
//! response (11).
//!
//! Payload (writer 0x261E90, reader 0x262260): an MSB-first bitstream
//! ```text
//! u16  server message id (0x01F7 ...)
//! ...  request or response struct, serialized from the engine's type descriptors
//! 1    has_extra; if set: u16 length + bytes
//! ```
//! The message table (id -> request/response type, investment tag 80a5e37a) and the layout of
//! every engine type (descriptors in the executable) are generated from the game's files into
//! analysis/ps4-0133/investment/wire_schema.json by tools/packages/wire_schema.py
//! (docs/investment.md, "The wire schema"). Type descriptors (reader 0x101EB30, per-kind
//! handlers at 0x19131B0): a struct is a list of members; a member with `pres` is preceded
//! by a presence bit; kind 1 nests another type. A type with `array` is a fixed array of
//! its single member (`off` = stride); a kind-1 member with `count_at` holds a variable
//! count read from the int at that offset of the enclosing struct. Numbers are written as
//! `value + bias` in `bits` bits (kinds 3/7 int8, 4/8 int16, 5/9 int32, 6/10 int64), kind 2
//! is one bit, kind 11 a raw 32-bit float.

use serde::Deserialize;
use std::{collections::HashMap, sync::OnceLock};

#[derive(Deserialize)]
pub struct Schema {
    pub messages: HashMap<String, MessageDef>,
    pub types: HashMap<String, TypeDef>,
}

#[derive(Deserialize)]
pub struct MessageDef {
    pub req: String,
    pub res: String,
}

#[derive(Deserialize, Default)]
pub struct TypeDef {
    #[serde(default)]
    pub hash: String,
    #[serde(default)]
    pub size: u32,
    #[serde(default)]
    pub array: u32,
    #[serde(default)]
    pub members: Vec<Member>,
}

#[derive(Deserialize, Clone)]
pub struct Member {
    pub kind: u8,
    pub off: i32,
    #[serde(default)]
    pub pres: u8,
    #[serde(rename = "type")]
    pub ty: Option<String>,
    pub count_at: Option<i32>,
    #[serde(default)]
    pub bias: i32,
    #[serde(default)]
    pub bits: u32,
    /// Third parameter word: for floats (kind 11) the quantized bit count (0 or 32 = raw).
    #[serde(default)]
    pub p2: i32,
}

pub fn schema() -> &'static Schema {
    static S: OnceLock<Schema> = OnceLock::new();
    S.get_or_init(|| serde_json::from_str(include_str!("../../analysis/ps4-0133/investment/wire_schema.json")).expect("investment schema"))
}

fn ty(id: &str) -> &'static TypeDef {
    schema().types.get(id).unwrap_or_else(|| panic!("investment type {id} missing from schema"))
}

/// A decoded/encodable value. Structs are positional (one entry per member, `None` = absent
/// optional member); arrays hold their elements.
#[derive(Clone, Debug, PartialEq)]
pub enum Value {
    Int(i64),
    Bool(bool),
    Float(f32),
    Struct(Vec<Option<Value>>),
    Array(Vec<Option<Value>>),
}

impl Value {
    pub fn int(&self) -> i64 {
        match self {
            Value::Int(v) => *v,
            Value::Bool(b) => *b as i64,
            _ => 0,
        }
    }
}

#[derive(Default)]
pub struct BitWriter {
    out: Vec<u8>,
    acc: u64,
    n: u32,
}

impl BitWriter {
    pub fn bits(&mut self, v: u64, bits: u32) {
        for i in (0..bits).rev() {
            self.acc = (self.acc << 1) | ((v >> i) & 1);
            self.n += 1;
            if self.n == 8 {
                self.out.push(self.acc as u8);
                self.acc = 0;
                self.n = 0;
            }
        }
    }
    pub fn bit(&mut self, b: bool) {
        self.bits(b as u64, 1);
    }
    /// Bits written so far.
    pub fn bit_len(&self) -> usize {
        self.out.len() * 8 + self.n as usize
    }
    /// Append the first `bits` bits of another writer's output (MSB first).
    pub fn append(&mut self, data: &[u8], bits: usize) {
        for i in 0..bits {
            self.bit((data[i / 8] >> (7 - i % 8)) & 1 == 1);
        }
    }
    pub fn finish(mut self) -> Vec<u8> {
        if self.n > 0 {
            self.out.push((self.acc << (8 - self.n)) as u8);
        }
        self.out
    }
}

pub struct BitReader<'a> {
    data: &'a [u8],
    pos: usize,
    pub overrun: bool,
}

impl<'a> BitReader<'a> {
    pub fn new(data: &'a [u8]) -> Self {
        BitReader { data, pos: 0, overrun: false }
    }
    pub fn bits(&mut self, bits: u32) -> u64 {
        let mut v = 0u64;
        for _ in 0..bits {
            let b = match self.data.get(self.pos / 8) {
                Some(byte) => (byte >> (7 - self.pos % 8)) & 1,
                None => {
                    self.overrun = true;
                    0
                }
            };
            v = (v << 1) | b as u64;
            self.pos += 1;
        }
        v
    }
    pub fn bit(&mut self) -> bool {
        self.bits(1) == 1
    }
    pub fn remaining_bits(&self) -> usize {
        (self.data.len() * 8).saturating_sub(self.pos)
    }
}

fn mask(bits: u32) -> u64 {
    if bits >= 64 { u64::MAX } else { (1u64 << bits) - 1 }
}

fn encode_scalar(w: &mut BitWriter, m: &Member, v: Option<&Value>) {
    let v = v.cloned().unwrap_or(Value::Int(0));
    match m.kind {
        2 => w.bit(v.int() != 0),
        // quantized float (0x72C20): the raw p2-bit integer, as decode_scalar returns it
        11 if m.p2 > 0 && m.p2 < 32 => w.bits(v.int() as u64 & mask(m.p2 as u32), m.p2 as u32),
        11 => w.bits(match v { Value::Float(f) => f.to_bits() as u64, other => (other.int() as f32).to_bits() as u64 }, 32),
        3..=10 => w.bits((v.int().wrapping_add(m.bias as i64)) as u64 & mask(m.bits), m.bits),
        // type handle (0x102C1D0): presence bit, then u32; -1 = absent
        23 => {
            let t = v.int() as u32;
            w.bit(t != u32::MAX);
            if t != u32::MAX {
                w.bits(t as u64, 32);
            }
        }
        // 8-byte identifier (0x102D280 -> 0x808004AC: u8[8] in memory order)
        35 => {
            for b in (v.int() as u64).to_le_bytes() {
                w.bits(b as u64, 8);
            }
        }
        // three raw f32 (a position), as decode_scalar reads it
        13 => {
            let f: Vec<f32> = match &v {
                Value::Struct(f) => f.iter().map(|x| match x { Some(Value::Float(v)) => *v, Some(o) => o.int() as f32, None => 0.0 }).collect(),
                _ => Vec::new(),
            };
            for i in 0..3 {
                w.bits(f.get(i).copied().unwrap_or(0.0).to_bits() as u64, 32);
            }
        }
        // an optional u32 handle: presence bit, then the u32; -1 = absent
        18 | 20 | 21 | 22 => {
            let h = v.int() as u32;
            w.bit(h != u32::MAX);
            if h != u32::MAX {
                w.bits(h as u64, 32);
            }
        }
        // a tagged id: a 6-bit kind, then the id in that kind's form. The writer (0x1028F90)
        // takes the kind from the id (0x2CB180): none (-1) is kind 22. Encoded from
        // Struct[kind, value]; anything else is none.
        24 | 25 => match &v {
            Value::Struct(f) if f.len() == 2 => {
                let k = f[0].as_ref().map_or(22, |k| k.int()) as u8;
                w.bits(k as u64, 6);
                let mut inner = m.clone();
                inner.kind = k;
                encode_scalar(w, &inner, f[1].as_ref());
            }
            _ => {
                w.bits(22, 6);
                w.bit(false);
            }
        },
        // typed value (0x80800046): presence bit, the u32 type, then that type. Encoded from
        // Struct[type, value]; anything else is absent.
        34 | 41 => match &v {
            Value::Struct(f) if f.len() == 2 => {
                let t = f[0].as_ref().map_or(u32::MAX, |t| t.int() as u32);
                w.bit(t != u32::MAX);
                if t != u32::MAX {
                    w.bits(t as u64, 32);
                    encode(w, &format!("{t:#010x}"), f[1].as_ref().unwrap_or(&Value::Struct(Vec::new())));
                }
            }
            _ => w.bit(false),
        },
        // one order of a command script (writer 0x102A500): the order's number, the end condition's, then
        // both payloads. From Struct[order, end, payload, end payload], as decode_scalar reads it.
        38 => {
            let f: &[Option<Value>] = if let Value::Struct(f) = &v { f } else { &[] };
            let at = |i: usize| f.get(i).cloned().flatten();
            let (order, end) = (at(0).map_or(0, |v| v.int()), at(1).map_or(0, |v| v.int()));
            encode(w, ORDER_NUMBER, &Value::Struct(vec![Some(Value::Int(order))]));
            encode(w, END_NUMBER, &Value::Struct(vec![Some(Value::Int(end))]));
            encode(w, ORDER_TYPES[order as usize], &at(2).unwrap_or(Value::Int(0)));
            encode(w, END_TYPES[end as usize], &at(3).unwrap_or(Value::Int(0)));
        }
        k => panic!("investment kind {k} not supported for encoding"),
    }
}

fn decode_scalar(r: &mut BitReader, m: &Member) -> Value {
    match m.kind {
        2 => Value::Bool(r.bit()),
        11 if m.p2 > 0 && m.p2 < 32 => Value::Int(r.bits(m.p2 as u32) as i64), // quantized (0x72C20)
        11 => Value::Float(f32::from_bits(r.bits(32) as u32)),
        3..=10 => {
            let raw = r.bits(m.bits) as i64;
            let v = raw.wrapping_sub(m.bias as i64);
            // sign-extend to the field width (8/16/32/64 by kind)
            let w = match m.kind { 3 | 7 => 8, 4 | 8 => 16, 5 | 9 => 32, _ => 64 };
            Value::Int(if w == 64 { v } else { ((v << (64 - w)) >> (64 - w)) as i64 })
        }
        23 => Value::Int(if r.bit() { r.bits(32) as u32 as i64 } else { -1 }),
        35 => {
            let mut b = [0u8; 8];
            for x in &mut b {
                *x = r.bits(8) as u8;
            }
            Value::Int(u64::from_le_bytes(b) as i64)
        }
        // Kinds below: per-kind decoders in the client's table at 0x1913060 (decoded 2026-10-15).
        0 | 17 => Value::Int(0), // nothing on the wire
        12 => Value::Int(r.bits(64) as i64),
        // point3d (0x2CA900): 3 x 32 bits unless world-position quantization is on
        // (0x267FB28, off in practice)
        13 => Value::Struct((0..3).map(|_| Some(Value::Float(f32::from_bits(r.bits(32) as u32)))).collect()),
        // vector3d (0x72D90): bit "zero"; else 19-bit direction + 16-bit length
        14 => {
            if r.bit() {
                Value::Int(0)
            } else {
                let dir = r.bits(19);
                let len = r.bits(16);
                Value::Struct(vec![Some(Value::Int(dir as i64)), Some(Value::Int(len as i64))])
            }
        }
        18 | 20 | 21 | 22 => Value::Int(if r.bit() { r.bits(32) as u32 as i64 } else { -1 }),
        19 => {
            if r.bit() {
                let h = r.bits(32);
                let k = r.bits(6);
                Value::Struct(vec![Some(Value::Int(h as i64)), Some(Value::Int(k as i64))])
            } else {
                Value::Int(-1)
            }
        }
        // variant: 6-bit kind, then a value of that kind
        24 | 25 => {
            let k = r.bits(6) as u8;
            let mut inner = m.clone();
            inner.kind = k;
            decode_scalar(r, &inner)
        }
        26 => Value::Struct(vec![Some(Value::Int(r.bits(64) as i64)), Some(Value::Int(r.bits(64) as i64))]),
        27 | 28 => {
            if !r.bit() {
                Value::Int(-1)
            } else if !r.bit() {
                Value::Struct((0..3).map(|_| Some(Value::Int(r.bits(64) as i64))).collect())
            } else {
                Value::Struct(vec![Some(Value::Int(r.bits(32) as i64)), Some(Value::Int(r.bits(32) as i64)), Some(Value::Int(r.bits(12) as i64))])
            }
        }
        29 => {
            let h = if r.bit() { Some(Value::Int(((r.bits(32) << 6) | r.bits(6)) as i64)) } else { None };
            Value::Struct(vec![h, Some(Value::Int(r.bits(64) as i64)), Some(Value::Int(r.bits(64) as i64))])
        }
        // typed value: type handle (0x80800046), then that type; read as it is written: {type, value}
        34 | 41 => {
            let t = if r.bit() { r.bits(32) as u32 } else { u32::MAX };
            if t == u32::MAX {
                Value::Int(-1)
            } else {
                let id = format!("{t:#010x}");
                let value = schema().types.contains_key(&id).then(|| decode(r, &id));
                Value::Struct(vec![Some(Value::Int(t as i64)), value])
            }
        }
        // an order (reader 0x102D330); an order or end condition the client does not have ends the reading
        38 => {
            let number = |r: &mut BitReader, ty| match decode(r, ty) {
                Value::Struct(f) => f.first().cloned().flatten().map_or(-1, |v| v.int()),
                _ => -1,
            };
            let (order, end) = (number(r, ORDER_NUMBER), number(r, END_NUMBER));
            let types = |t: &[&'static str], n: i64| usize::try_from(n).ok().and_then(|n| t.get(n).copied());
            let (Some(a), Some(b)) = (types(&ORDER_TYPES, order), types(&END_TYPES, end)) else {
                r.overrun = true;
                return Value::Int(-1);
            };
            let payload = decode(r, a);
            let ending = decode(r, b);
            Value::Struct(vec![Some(Value::Int(order)), Some(Value::Int(end)), Some(payload), Some(ending)])
        }
        k => panic!("investment kind {k} not supported for decoding"),
    }
}

/// The types of a command script's order (kind 38, `0x80804242`): its number, its end condition's number, and by those
/// the payloads. The client looks them up in two tables (`001c0630`, `001c0740`) of type handles (`01974be0` to
/// `01974c50`), which its handle table (`01979..` to `0197d..`) ties to these types' hashes.
const ORDER_NUMBER: &str = "0x808040f7";
const END_NUMBER: &str = "0x8080424e";
const ORDER_TYPES: [&str; 10] =
    ["0x80800547", "0x8080047d", "0x80800716", "0x8080040b", "0x80800842", "0x80800335", "0x8080079f", "0x8080051e", "0x80800661", "0x808008d3"];
const END_TYPES: [&str; 3] = ["0x808007b3", "0x80800453", "0x8080046b"];

/// Number of elements of a nested array member, given the already-encoded sibling values.
fn element_count(t: &TypeDef, m: &Member, parent: &TypeDef, siblings: &[Option<Value>]) -> usize {
    match m.count_at {
        Some(off) => parent
            .members
            .iter()
            .position(|s| s.off == off)
            .and_then(|i| siblings.get(i).cloned().flatten())
            .map(|v| v.int().max(0) as usize)
            .unwrap_or(0)
            .min(t.array as usize),
        None => t.array as usize,
    }
}

pub fn encode(w: &mut BitWriter, type_id: &str, v: &Value) {
    let t = ty(type_id);
    let fields: &[Option<Value>] = match v {
        Value::Struct(f) | Value::Array(f) => f,
        _ => &[],
    };
    encode_members(w, t, fields);
}

fn encode_members(w: &mut BitWriter, t: &TypeDef, fields: &[Option<Value>]) {
    if t.array > 0 {
        // Fixed array; the caller chose how many elements to write.
        let m = &t.members[0];
        for e in fields {
            encode_member(w, m, e.as_ref(), t, &[]);
        }
        return;
    }
    for (i, m) in t.members.iter().enumerate() {
        encode_member(w, m, fields.get(i).and_then(|f| f.as_ref()), t, &fields[..i.min(fields.len())]);
    }
}

fn encode_member(w: &mut BitWriter, m: &Member, v: Option<&Value>, parent: &TypeDef, siblings: &[Option<Value>]) {
    if m.pres != 0 {
        w.bit(v.is_some());
        if v.is_none() {
            return;
        }
    }
    if m.kind == 1 {
        let sub = ty(m.ty.as_deref().unwrap());
        let fields: Vec<Option<Value>> = match v {
            Some(Value::Struct(f)) | Some(Value::Array(f)) => f.clone(),
            _ => Vec::new(),
        };
        if sub.array > 0 {
            let n = element_count(sub, m, parent, siblings);
            let mut elems = fields;
            elems.resize(n, None);
            // an absent element of a non-optional array is written as zero
            let em = &sub.members[0];
            let zero = Value::Int(0);
            for e in &elems {
                let e = e.as_ref().or(if em.pres != 0 { None } else { Some(&zero) });
                encode_member(w, em, e, sub, &[]);
            }
        } else if m.count_at.is_some() {
            // a counted struct that is not an array type: `count` of them (0 or 1 in practice;
            // 0x808046B4's list), given as an array of structs
            let n = counted(m, parent, siblings);
            for i in 0..n {
                let f: Vec<Option<Value>> = match fields.get(i).cloned().flatten() {
                    Some(Value::Struct(f)) => f,
                    _ => Vec::new(),
                };
                encode_members(w, sub, &f);
            }
        } else {
            encode_members(w, sub, &fields);
        }
    } else {
        encode_scalar(w, m, v);
    }
}

/// The count a `count_at` member names in its enclosing struct.
fn counted(m: &Member, parent: &TypeDef, siblings: &[Option<Value>]) -> usize {
    m.count_at
        .and_then(|off| parent.members.iter().position(|s| s.off == off))
        .and_then(|i| siblings.get(i).cloned().flatten())
        .map_or(0, |v| v.int().max(0) as usize)
}

/// A value read from a type's in-memory image (little-endian, at the members' offsets), every
/// optional member present: for row values known as byte images (what the client holds), so
/// they go through the same codec. Kind 11 with a quantized width takes the raw integer.
pub fn from_image(type_id: &str, image: &[u8]) -> Value {
    image_members(ty(type_id), image, 0)
}

fn image_members(t: &TypeDef, b: &[u8], base: usize) -> Value {
    if t.array > 0 {
        let m = &t.members[0];
        let stride = m.off as usize;
        return Value::Array((0..t.array as usize).map(|i| Some(image_member(m, b, base + i * stride, true))).collect());
    }
    Value::Struct(t.members.iter().map(|m| Some(image_member(m, b, base + m.off as usize, false))).collect())
}

fn image_member(m: &Member, b: &[u8], at: usize, element: bool) -> Value {
    let get = |n: usize| -> u64 {
        let mut v = [0u8; 8];
        if at + n <= b.len() {
            v[..n].copy_from_slice(&b[at..at + n]);
        }
        u64::from_le_bytes(v)
    };
    let sext = |v: u64, w: u32| ((v << (64 - w)) as i64) >> (64 - w);
    let _ = element;
    match m.kind {
        1 => {
            let sub = ty(m.ty.as_deref().unwrap());
            if sub.array > 0 {
                let em = &sub.members[0];
                let stride = em.off as usize;
                Value::Array((0..sub.array as usize).map(|i| Some(image_member_scalar_or_struct(em, b, at + i * stride))).collect())
            } else {
                image_members(sub, b, at)
            }
        }
        2 => Value::Bool(get(1) != 0),
        3 | 7 => Value::Int(sext(get(1), 8)),
        4 | 8 => Value::Int(sext(get(2), 16)),
        5 | 9 | 23 => Value::Int(sext(get(4), 32)),
        6 | 10 | 35 => Value::Int(get(8) as i64),
        11 if m.p2 > 0 && m.p2 < 32 => Value::Int(0),
        11 => Value::Float(f32::from_bits(get(4) as u32)),
        13 => Value::Struct((0..3).map(|i| Some(Value::Float(f32::from_bits({
            let o = at + 4 * i;
            if o + 4 <= b.len() { u32::from_le_bytes(b[o..o + 4].try_into().unwrap()) } else { 0 }
        })))).collect()),
        // an order: the numbers at +0 and +4, the end condition's payload at +8, the order's at +0x10 (`001c0900`,
        // `001c0910`)
        38 => {
            let (order, end) = (get(1) as usize, b.get(at + 4).copied().unwrap_or(0) as usize);
            Value::Struct(vec![
                Some(Value::Int(order as i64)),
                Some(Value::Int(end as i64)),
                Some(image_members(ty(ORDER_TYPES[order]), b, at + 0x10)),
                Some(image_members(ty(END_TYPES[end]), b, at + 8)),
            ])
        }
        _ => Value::Int(0),
    }
}

fn image_member_scalar_or_struct(m: &Member, b: &[u8], at: usize) -> Value {
    // an array element's member: its offset is the stride, the element starts at `at`
    let mut e = m.clone();
    e.off = 0;
    image_member(&e, b, at, true)
}

pub fn decode(r: &mut BitReader, type_id: &str) -> Value {
    let t = ty(type_id);
    Value::Struct(decode_members(r, t))
}

fn decode_members(r: &mut BitReader, t: &TypeDef) -> Vec<Option<Value>> {
    let mut out: Vec<Option<Value>> = Vec::with_capacity(t.members.len());
    for m in &t.members {
        let v = decode_member(r, m, t, &out);
        out.push(v);
    }
    out
}

fn decode_member(r: &mut BitReader, m: &Member, parent: &TypeDef, siblings: &[Option<Value>]) -> Option<Value> {
    if m.pres != 0 && !r.bit() {
        return None;
    }
    if r.overrun {
        return None;
    }
    if m.kind == 1 {
        let sub = ty(m.ty.as_deref().unwrap());
        if sub.array > 0 {
            let n = element_count(sub, m, parent, siblings);
            let em = &sub.members[0];
            let elems = (0..n).map(|_| decode_member(r, em, sub, &[])).collect();
            Some(Value::Array(elems))
        } else if m.count_at.is_some() {
            let n = counted(m, parent, siblings).min(8);
            Some(Value::Array((0..n).map(|_| Some(Value::Struct(decode_members(r, sub)))).collect()))
        } else {
            Some(Value::Struct(decode_members(r, sub)))
        }
    } else {
        Some(decode_scalar(r, m))
    }
}

/// Short text form of a value; int8 arrays print as strings.
pub fn show(v: &Value) -> String {
    match v {
        Value::Int(i) => i.to_string(),
        Value::Bool(b) => b.to_string(),
        Value::Float(f) => format!("{f}"),
        Value::Struct(f) => format!("{{{}}}", f.iter().map(|x| x.as_ref().map(show).unwrap_or("-".into())).collect::<Vec<_>>().join(", ")),
        Value::Array(e) => {
            let bytes: Option<Vec<u8>> = e.iter().map(|x| match x { Some(Value::Int(i)) if (0..256).contains(i) => Some(*i as u8), _ => None }).collect();
            match bytes {
                Some(b) if !b.is_empty() && b[0].is_ascii_graphic() => {
                    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
                    format!("{:?}", String::from_utf8_lossy(&b[..end]))
                }
                _ => format!("[{}]", e.iter().map(|x| x.as_ref().map(show).unwrap_or("-".into())).collect::<Vec<_>>().join(", ")),
            }
        }
    }
}

/// Parsed world server request: message id, its decoded request struct, extra bytes.
pub struct Request {
    pub id: u16,
    pub body: Option<Value>,
    pub extra: Option<Vec<u8>>,
}

pub fn parse_request(payload: &[u8]) -> Request {
    let mut r = BitReader::new(payload);
    let id = r.bits(16) as u16;
    let body = schema().messages.get(&format!("{id:#x}")).map(|d| decode(&mut r, &d.req));
    let extra = if r.bit() {
        let n = r.bits(16) as usize;
        Some((0..n).map(|_| r.bits(8) as u8).collect())
    } else {
        None
    };
    Request { id, body, extra }
}

/// World server response payload for message `id` carrying `body` (response type).
pub fn response(id: u16, body: &Value) -> Vec<u8> {
    response_with_extra(id, body, None)
}

/// Response with the optional extra blob (u16 length + bytes). Family subscriptions (0xCE)
/// carry the family's queuez update there: the client decodes it with the message-123 class
/// and applies it (0x571150 -> 0x571BE0 -> 0x566050).
pub fn response_with_extra(id: u16, body: &Value, extra: Option<&[u8]>) -> Vec<u8> {
    let def = &schema().messages[&format!("{id:#x}")];
    let mut w = BitWriter::default();
    w.bits(id as u64, 16);
    encode(&mut w, &def.res, body);
    w.bit(extra.is_some());
    if let Some(e) = extra {
        w.bits(e.len() as u64, 16);
        for &b in e {
            w.bits(b as u64, 8);
        }
    }
    w.finish()
}

/// A response with every optional member absent and every number zero.
pub fn empty_response(id: u16) -> Vec<u8> {
    response(id, &Value::Struct(Vec::new()))
}

/// One object of a queuez family update: its type, id and value.
pub struct Object {
    pub ty: &'static str,
    pub soid: i64,
    pub value: Value,
}

/// A family update ("transaction") of a queuez update notification (BAP message 123).
pub struct FamilyUpdate {
    pub family: u32,
    pub root: i64,
    pub version: i32,
    /// bit 0: baseline (full state) rather than a delta
    pub flags: u8,
    pub objects: Vec<Object>,
}

/// queuez_to_client_update_notification payload (decoder 0x56A0C0, reader 0x566050/0x5662D0):
/// ```text
/// u32 BE transaction count (non-zero)
/// per transaction: u32 BE family type, u64 BE family root soid, i32 BE version
///                  (-1 = none), u8 flags, u32 BE object count
///   per object:    u32 BE type hash, u64 BE soid, u32 BE payload length, payload
/// ```
/// An object payload is the bitstream of its type; its first member must be its soid
/// (0x56C780). Objects of length 0 are removals (0x56CDA0).
pub fn queuez_update(updates: &[FamilyUpdate]) -> Vec<u8> {
    let mut out = Vec::new();
    out.extend_from_slice(&(updates.len() as u32).to_be_bytes());
    for u in updates {
        out.extend_from_slice(&u.family.to_be_bytes());
        out.extend_from_slice(&u.root.to_be_bytes());
        out.extend_from_slice(&u.version.to_be_bytes());
        out.push(u.flags);
        out.extend_from_slice(&(u.objects.len() as u32).to_be_bytes());
        for o in &u.objects {
            let hash = u32::from_str_radix(ty(o.ty).hash.trim_start_matches("0x"), 16).unwrap_or(0);
            let mut w = BitWriter::default();
            encode(&mut w, o.ty, &o.value);
            let payload = w.finish();
            out.extend_from_slice(&hash.to_be_bytes());
            out.extend_from_slice(&o.soid.to_be_bytes());
            out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
            out.extend_from_slice(&payload);
        }
    }
    out
}

/// Family 3 (account): root object 0x80801951 {soid, {character count, character ids},
/// ...} and up to 10 character summaries 0x80801954.
pub const FAMILY_ACCOUNT: u32 = 3;
pub const TYPE_ACCOUNT: &str = "0x80801951";

pub const TYPE_CHARACTER_SUMMARY: &str = "0x80801954";

pub const TYPE_CREATE_REQUEST: &str = "0x80801860";

/// Characters on the account. A character stored before the backend kept items, records and
/// flags (all three empty) is given what a new character starts with.
pub fn characters() -> Vec<crate::account::Character> {
    let list = crate::account::characters();
    if list.iter().any(|c| c.items.is_empty() && c.records.is_empty() && c.flags.is_empty()) {
        let offset = crate::account::id_offset();
        crate::account::with(|a| {
            for i in 0..a.characters.len() {
                let c = &a.characters[i];
                if c.items.is_empty() && c.records.is_empty() && c.flags.is_empty() {
                    starting_state(a, offset, i);
                }
            }
        });
        return crate::account::characters();
    }
    // One imported before the import set what Bungie.net does not report has the Tower locked or hidden (B0377).
    if list.iter().any(crate::rewards::lacks_unreported) {
        crate::account::with(|a| a.characters.iter_mut().filter(|c| crate::rewards::lacks_unreported(c)).for_each(crate::rewards::finish_unreported));
        return crate::account::characters();
    }
    // One made before the backend gave a new character armour wears none, and has no body in the world (B0358).
    if list.iter().any(|c| !crate::gear::wears_armour(&c.items)) {
        let offset = crate::account::id_offset();
        crate::account::with(|a| (0..a.characters.len()).filter(|&i| !crate::gear::wears_armour(&a.characters[i].items)).collect::<Vec<_>>()
            .into_iter().for_each(|i| starting_gear(a, offset, i)));
        return crate::account::characters();
    }
    list
}

/// The character the player is playing (account::Account::active), if one is chosen.
pub fn active_character() -> Option<crate::account::Character> {
    let id = crate::account::read(|a| a.active)?;
    characters().into_iter().find(|c| c.id == id)
}

/// Choose the character to play (0x1F8); false if the account has no such character.
pub fn select_character(id: i64) -> bool {
    crate::account::transient(|a| {
        let known = a.characters.iter().any(|c| c.id == id);
        if known && a.active != Some(id) {
            a.activity = None;
            a.active = Some(id);
        }
        known
    })
}

/// Store a new character from its creation request (hex of 0x80801860) and make it the one
/// being played; returns its id.
pub fn new_character(creation: String) -> i64 {
    let offset = crate::account::id_offset();
    crate::account::with(|a| add_character(a, offset, creation))
}

/// Shared by character creation and a staged new-character command.
pub fn add_character(a: &mut crate::account::Account, offset: i64, creation: String) -> i64 {
    let first = FIRST_CHARACTER_ID_BASE + offset;
    let id = first + a.characters.len() as i64;
    a.characters.push(crate::account::Character {
        id,
        creation,
        client_state: None,
        items: vec![],
        records: vec![],
        flags: Default::default(),
        stats: vec![],
        lost_items: vec![],
        loot: vec![],
        loot_received: vec![],
        timers: Default::default(),
        counters: Default::default(),
    });
    starting_state(a, offset, a.characters.len() - 1);
    a.activity = None;
    a.active = Some(id);
    id
}

/// Dress character number `n` (from 0) in an item the backend makes, instead of what it wears there (headless tests):
/// a new instance (gear::make_instance) at the replaced item's level, with every step active that can be. Of an exclusive
/// set, whose nodes are the choices of a subclass's column, that is the first, or the one in `nodes`.
pub fn dress(a: &mut crate::account::Account, offset: i64, n: usize, hash: u32, nodes: &[usize]) -> Result<i64, String> {
    let row = crate::gear::by_hash(hash).ok_or("no such item")?;
    let ch = a.characters.get(n).ok_or("no such character")?;
    let class = ["titan", "hunter", "warlock"].get(creation_class(&ch.creation) as usize).copied();
    if row.slot.is_none() || row.class.is_some() && row.class.as_deref() != class {
        return Err(format!("item {hash} (slot {:?}, class {:?}) is not for this character ({class:?})", row.slot, row.class));
    }
    let account: Vec<(i32, i64)> = a.flags.iter().map(|(&f, &v)| (f, v)).collect();
    let state = crate::rewards::unlock_state(&flag_settings_of(account, Some(ch)), server_time());
    let mut item = crate::account::new_item(a, offset, hash);
    crate::gear::make_instance(&mut item, &state)?;
    let items = &mut a.characters[n].items;
    if let Some(i) = items.iter().position(|i| i.equipped && crate::gear::by_hash(i.hash).is_some_and(|r| r.slot == row.slot)) {
        let old = items.remove(i);
        item.primary = old.primary;
        if let (Some(new), Some(old)) = (item.reported.as_mut(), old.reported) {
            (new.item_level, new.quality_level, new.equip_level) = (old.item_level, old.quality_level, old.equip_level);
        }
    }
    item.equipped = true;
    // (a step can wait for others: again until nothing more goes)
    for _ in 0..8 {
        for node in 0..row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize)).map_or(0, |g| g.nodes.len()) {
            let _ = crate::gear::grid_request(&mut item, 0x321, node);
        }
    }
    for &node in nodes {
        crate::gear::grid_request(&mut item, 0x322, node)?;
    }
    let id = item.id;
    items.insert(0, item);
    Ok(id)
}

/// What a new character starts with: its class's starting subclass, equipped
/// (gear::starting_subclass), its first armour, Ghost and emblem (starting_gear), a level record at 0
/// (level 1: the level progression's first step costs nothing) and the flags its creation record names, 2838
/// among them (a new character: the prologue holds it; it also gates joining, 0x546F20). The subclass gets a new talent grid instance (gear::make_instance) for
/// the character as it is then.
fn starting_state(a: &mut crate::account::Account, offset: i64, index: usize) {
    let class = creation_class(&a.characters[index].creation);
    let mut subclass = crate::account::new_item(a, offset, crate::gear::starting_subclass(class));
    subclass.equipped = true;
    let level = crate::progression::definitions().level_progression;
    let ch = &mut a.characters[index];
    ch.records.push(crate::progression::Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression: level });
    for flag in creation_flags(class, creation_race(&ch.creation)) {
        match flag_slot(flag as i64) {
            Some(FlagSlot::Character(_)) | None => a.characters[index].flags.insert(flag, 2),
            Some(_) => a.flags.insert(flag, 2),
        };
    }
    let account: Vec<(i32, i64)> = a.flags.iter().map(|(&f, &v)| (f, v)).collect();
    let state = crate::rewards::unlock_state(&flag_settings_of(account, Some(&a.characters[index])), server_time());
    if let Err(e) = crate::gear::make_instance(&mut subclass, &state) {
        tracing::warn!("item {}: no talent grid instance: {e}", subclass.id);
    }
    a.characters[index].items.push(subclass);
    starting_gear(a, offset, index);
}

/// A new character's first armour, class item, Ghost and emblem, worn, and their slots open.
fn starting_gear(a: &mut crate::account::Account, offset: i64, index: usize) {
    let class = creation_class(&a.characters[index].creation).clamp(0, 2) as usize;
    let account: Vec<(i32, i64)> = a.flags.iter().map(|(&f, &v)| (f, v)).collect();
    let state = crate::rewards::unlock_state(&flag_settings_of(account, Some(&a.characters[index])), server_time());
    for hash in crate::gear::STARTING_GEAR[class] {
        let row = crate::gear::by_hash(hash).expect("a starting item");
        let mut item = crate::account::new_item(a, offset, hash);
        if let Err(e) = crate::gear::make_instance(&mut item, &state) {
            tracing::warn!("item {}: no talent grid instance: {e}", item.id);
        }
        let ch = &mut a.characters[index];
        item.equipped = !ch.items.iter().any(|i| i.equipped && crate::gear::by_hash(i.hash).is_some_and(|r| r.slot == row.slot));
        for f in crate::gear::equip_flags(row).0 {
            ch.flags.insert(f, 2);
        }
        ch.items.push(item);
    }
}

/// The flags true for a new character of this class and race: its creation record in the client's data (investment root
/// +0xe8, tag 80a63a74, class 8080190d: 0xb0-byte records {u8 class, u8 race, .., the flags' list at +0x30: {i16 flag, i8 state}}).
fn creation_flags(class: i64, race: i64) -> Vec<i32> {
    use crate::progression::{i16_at, tag_array};
    let b = crate::progression::tag(0xe8);
    let (n, records) = tag_array(b, 8);
    let record = (0..n.max(0) as usize).map(|i| records + 0xb0 * i).find(|&r| (b[r] as i64, b[r + 1] as i64) == (class, race));
    let Some(r) = record else { return vec![NEW_CHARACTER_FLAG] };
    let (n, flags) = tag_array(b, r + 0x30);
    (0..n.max(0) as usize).filter(|i| b[flags + 4 * i + 2] == 2).map(|i| i16_at(b, flags + 4 * i) as i32).collect()
}

/// A character's progression records as the client wants them: with the level's (definitions globals +0x166) and what
/// experience goes to after the last level (+0x16a, 118), at 0 when the character has none yet. The character's display
/// (00573950) reads both without a check, and a new character without the second stopped the game as its first mission
/// loaded (B0356).
fn served_records(records: &[crate::progression::Record]) -> Vec<crate::progression::Record> {
    let defs = crate::progression::definitions();
    let always = [defs.level_progression, defs.after_level_progression];
    let missing = always.into_iter().filter(|&p| p >= 0 && !records.iter().any(|r| r.progression == p));
    let missing = missing.map(|progression| crate::progression::Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression });
    records.iter().cloned().chain(missing).collect()
}

/// Master flag 2838 (character slot 673): true for a character that has not finished the prologue.
pub(crate) const NEW_CHARACTER_FLAG: i32 = 2838;
/// Master flag 836: true once the prologue is done (false gates the prologue).
pub(crate) const PROLOGUE_DONE_FLAG: i32 = 836;

/// The player's activity host can change the profile between requests. Only that player's
/// primary connection should take the pending push.
pub(crate) fn mark_profile_dirty() {
    crate::account::transient(|a| a.profile_dirty = true);
}
pub fn take_profile_dirty() -> bool {
    crate::account::transient(|a| std::mem::take(&mut a.profile_dirty))
}

const TYPE_ACCOUNT_CLIENT_STATE: &str = "0x80801716";
const TYPE_CHARACTER_CLIENT_STATE: &str = "0x8080193c";

fn stored_state(hex_state: Option<String>, ty: &str) -> Option<Value> {
    let bytes = unhex(&hex_state?);
    Some(decode(&mut BitReader::new(&bytes), ty))
}

/// The account's client state as it is sent: what is stored, with the console's first-start setup marked as done (preferences 0x808017D6,
/// +0x10: 0057f5e0, 0079da10). Its screens set the margin of a television and the brightness; a PC's display needs neither, and both are in the
/// game's settings. An account without preferences gets the client's own first ones, as it reported them.
fn account_client_state(stored: Option<String>) -> Value {
    use Value::*;
    let mut state = match stored_state(stored, TYPE_ACCOUNT_CLIENT_STATE) {
        Some(Struct(s)) => s,
        _ => vec![None, None],
    };
    let mut preferences = match state[1].take() {
        Some(Struct(p)) if matches!(p.get(1), Some(Some(Struct(_)))) => p,
        _ => {
            let first = [0, 0, 2, 0, 1, 0, 3, 0, 0, 0, 0, 8, 6].map(|n| Some(Int(n)));
            let flags = [false, false, false, false, true, false].map(|b| Some(Bool(b)));
            let own = std::iter::once(Some(Bool(true))).chain(first).chain(flags).chain([Some(Int(3))]).collect();
            vec![None, Some(Struct(own)), None]
        }
    };
    if let Some(Some(Struct(own))) = preferences.get_mut(1) {
        own[0] = Some(Bool(true));
    }
    state[1] = Some(Struct(preferences));
    Struct(state)
}

/// An account client state (hex of 0x80801716) with every "seen" bit set (0x8080172C: 128 x u64
/// and 4 x u32; dismissing the Destiny 2 offer sets bits 11/15/16 of u32 [0], "Armsday" lives in
/// the u32s too): the one-time screens (the Destiny 2 pre-order offer, Armsday, ...) do not come
/// up. For accounts made without the client's first-run screens (`d1-backend import-bungie`,
/// `new-character`); the client's own reports replace it.
pub fn seen_everything_state() -> String {
    use Value::*;
    let words = Array((0..128).map(|_| Some(Int(-1))).collect());
    let v = Struct(vec![Some(Struct(vec![Some(words), Some(Array((0..4).map(|_| Some(Int(0xFFFF_FFFF))).collect()))])), None]);
    let mut w = BitWriter::default();
    encode(&mut w, TYPE_ACCOUNT_CLIENT_STATE, &v);
    hex(&w.finish())
}

/// Store a reported client state (0x2BD account, 0x2BE active character); true if changed.
fn store_client_state(id: u16, v: &Value) -> bool {
    let ty = if id == 0x2bd { TYPE_ACCOUNT_CLIENT_STATE } else { TYPE_CHARACTER_CLIENT_STATE };
    let mut w = BitWriter::default();
    encode(&mut w, ty, v);
    let h = hex(&w.finish());
    crate::account::with(|a| {
        let active = a.active;
        let slot = if id == 0x2bd { Some(&mut a.client_state) } else { a.characters.iter_mut().find(|c| Some(c.id) == active).map(|c| &mut c.client_state) };
        match slot {
            Some(cur) if cur.as_deref() != Some(h.as_str()) => {
                *cur = Some(h);
                true
            }
            _ => false,
        }
    })
}

pub const FIRST_CHARACTER_ID_BASE: i64 = 0x4D31_0000_0000_0100;
/// The current player's first character id (slot n: base + n << 32).
#[cfg(test)]
pub fn first_character_id() -> i64 {
    FIRST_CHARACTER_ID_BASE + crate::account::id_offset()
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}
fn unhex(s: &str) -> Vec<u8> {
    (0..s.len() / 2).filter_map(|i| u8::from_str_radix(&s[2 * i..2 * i + 2], 16).ok()).collect()
}

/// The creation request's {race/gender/class} and appearance, as stored for a character.
fn creation(ch: &crate::account::Character) -> (Option<Value>, Option<Value>) {
    let bytes = unhex(&ch.creation);
    let mut r = BitReader::new(&bytes);
    match decode(&mut r, TYPE_CREATE_REQUEST) {
        Value::Struct(f) => (f.first().cloned().flatten(), f.get(1).cloned().flatten()),
        _ => (None, None),
    }
}

/// {count, ids[10]} as used by the account summary and the profile.
fn character_list() -> Value {
    use Value::*;
    let ids: Vec<i64> = characters().iter().map(|c| c.id).collect();
    Struct(vec![Some(Int(ids.len() as i64)), Some(Array(ids.iter().map(|&i| Some(Int(i))).collect()))])
}

/// Unlock flags, 2 bits each in memory: 0 unknown, 1 false, 2 true. The game's unlock
/// expressions (0x28E590) fail on unknown flags, so a new player needs every flag defined:
/// the profile carries 3100 (0x808018C7 +0x383C, type 0x80800300) and 512 more (+0x5428,
/// 0x80801807), the active character
/// 2560 (0x80801714 +0x53C0, type 0x8080165B). All false = nothing done yet, which is what
/// lets the prologue (first mission) start: it requires flags 836 and 2838 to be false.
/// Account-wide overrides for scope-0 flags (master flag index, state 1 false / 2 true).
/// 836 false gates the prologue; 0x1A3 / 0x1B8 are the alternatives of an activity
/// purchase prerequisite (world transition, 0x5505C0: "unpurchased prerequisites").
const PROFILE_FLAG_OVERRIDES: &[(i64, i64)] = &[(836, 1), (0x1A3, 2), (0x1B8, 2)];

/// Flags a character past the opening story has that nothing imported sets (research: read off
/// the director's activity and destination lists, D1_TRACE_DIRECTOR / D1_TRACE_UNLOCK). 98 is a
/// profile stored flag: story missions and destinations read "hidden if not 98". 3916 is a
/// profile flag the Director tests both ways (some event nodes hidden while it is true, others
/// while it is false); no public response names it. Measured with an imported account
/// (D1_WATCH_FLAGS, docs/findings-log.md): the client derives 2539, 2549 and 2566 itself from
/// the imported progression records (scope 8), so they are not here. Release-dated flags
/// (430/434/435/5998) come from the schedule at the server time, completion flags and equip
/// requirements from an imported account's data (bungie.rs).
pub(crate) const VETERAN_FLAGS: &[i64] = &[98, 3916];

/// Content ownership flags (profile extra slots; found by running every activity's purchase
/// prerequisite check, D1_DUMP_PREREQS, against an account owning nothing; 407 activities
/// test `834 or (833 and not 830)`).
const OWNERSHIP_FLAGS: &[i64] = &[833, 2668, 2669, 2670, 5021, 6029];

/// Where a master flag index is stored: the unlock flag storage tag (investment root +0x528, 80a5ffcc), read by
/// the definitions manager's +0x290 (profile, 3,100 slots), +0x298 (profile extra, 274) and +0x2A0 (character,
/// 2,189): TagArrays at +0x08, +0x18 and +0x28 of 8-byte rows {u32 hash, i16 flag index, i16}. A slot's position
/// in its list is where the flag's state is kept (profile 0x808018C7 +0x383C, +0x5430; active character
/// +0x53C0). Flags in none of these come from the override lists, the schedule (scope 12) or derived scopes.
#[derive(Clone, Copy, PartialEq, Debug)]
pub(crate) enum FlagSlot {
    Profile(usize),
    ProfileExtra(usize),
    Character(usize),
}

const UNLOCK_FLAG_STORAGE: u32 = 0x528;

/// The flag indices of one storage list of the unlock flag storage tag.
fn storage_list(tag: &[u8], at: usize) -> Vec<i64> {
    use crate::progression::{i16_at, i64_at};
    let (count, offset) = (i64_at(tag, at), i64_at(tag, at + 8));
    let start = (at as i64 + 8 + offset + 0x10) as usize;
    (0..count.max(0) as usize).map(|i| i16_at(tag, start + 8 * i + 4) as i64).collect()
}

/// The master flag index of an unlock flag hash (each storage row is {u32 hash, i16 flag index}):
/// how a flag named by hash, such as an activity's completion flag in Bungie's manifest, is
/// found in the client's numbering.
pub(crate) fn flag_by_hash(hash: u32) -> Option<i64> {
    static M: OnceLock<HashMap<u32, i64>> = OnceLock::new();
    M.get_or_init(|| {
        use crate::progression::{i16_at, tag_array, u32_at};
        let tag = crate::progression::tag(UNLOCK_FLAG_STORAGE);
        let mut m = HashMap::new();
        for at in [0x08, 0x18, 0x28] {
            let (n, s) = tag_array(tag, at);
            for i in 0..n.max(0) as usize {
                m.insert(u32_at(tag, s + 8 * i), i16_at(tag, s + 8 * i + 4) as i64);
            }
        }
        m
    })
    .get(&hash)
    .copied()
}

pub(crate) fn flag_slot(flag: i64) -> Option<FlagSlot> {
    static M: OnceLock<HashMap<i64, FlagSlot>> = OnceLock::new();
    M.get_or_init(|| {
        let tag = crate::progression::tag(UNLOCK_FLAG_STORAGE);
        let mut m = HashMap::new();
        m.extend(storage_list(tag, 0x08).into_iter().enumerate().map(|(i, f)| (f, FlagSlot::Profile(i))));
        m.extend(storage_list(tag, 0x18).into_iter().enumerate().map(|(i, f)| (f, FlagSlot::ProfileExtra(i))));
        m.extend(storage_list(tag, 0x28).into_iter().enumerate().map(|(i, f)| (f, FlagSlot::Character(i))));
        m
    })
    .get(&flag)
    .copied()
}

/// Where a character keeps an unlock counter: its place in the counter storage tag's second list (root +0x548, 80a5ffce;
/// definitions manager +0x2C8), which is the counter's place at active character +0x5DC0 (0028bc60, scope 7).
pub(crate) fn counter_slot(counter: i32) -> Option<usize> {
    static M: OnceLock<HashMap<i64, usize>> = OnceLock::new();
    M.get_or_init(|| storage_list(crate::progression::tag(0x548), 0x18).into_iter().enumerate().map(|(i, c)| (c, i)).collect())
        .get(&(counter as i64)).copied()
}

/// Write this account's flag settings that have a storage slot of the kind `pick` selects.
fn set_slots(flags: &mut Value, ch: Option<&crate::account::Character>, pick: impl Fn(FlagSlot) -> Option<usize>) {
    if let Value::Array(a) = flags {
        for (f, state) in flag_settings(ch) {
            if let Some(i) = flag_slot(f).and_then(&pick).filter(|&i| i < a.len()) {
                a[i] = Some(Value::Int(state));
            }
        }
    }
}

/// The override lists (profile: at most 64): the settings of flags with no storage slot.
fn profile_flag_overrides(ch: Option<&crate::account::Character>) -> Vec<(i64, i64)> {
    let mut ov: Vec<(i64, i64)> = flag_settings(ch).into_iter().filter(|&(f, _)| flag_slot(f).is_none()).collect();
    ov.truncate(64);
    ov
}

/// Flag settings for this account and character (state 1 false / 2 true): the fixed overrides,
/// then the flags stored for the account and for the character (a new character has 2838 true:
/// with 836 false the prologue starts; an imported character past the prologue has 836 true, 2838
/// false and the veteran flags true, bungie.rs); then D1B_FLAGS_TRUE / D1B_FLAGS_FALSE
/// (comma-separated master flag indices, research).
pub(crate) fn flag_settings(ch: Option<&crate::account::Character>) -> Vec<(i64, i64)> {
    let account: Vec<(i32, i64)> = crate::account::read(|a| a.flags.iter().map(|(&f, &v)| (f, v)).collect());
    flag_settings_of(account, ch)
}

/// flag_settings for an account whose flags are at hand (inside account::with).
pub(crate) fn flag_settings_of(account: Vec<(i32, i64)>, ch: Option<&crate::account::Character>) -> Vec<(i64, i64)> {
    let list = |k: &str| -> Vec<i64> {
        std::env::var(k).unwrap_or_default().split(',').filter_map(|t| t.trim().parse().ok()).collect()
    };
    let mut ov: Vec<(i64, i64)> = PROFILE_FLAG_OVERRIDES.to_vec();
    let mut set = |flag: i64, state: i64| match ov.iter_mut().find(|(f, _)| *f == flag) {
        Some(e) => e.1 = state,
        None => ov.push((flag, state)),
    };
    for (f, state) in account.into_iter().chain(ch.into_iter().flat_map(|c| c.flags.iter().map(|(&f, &v)| (f, v)))) {
        set(f as i64, state);
    }
    // content ownership (account flags the server derives from purchased offers; the world
    // transition's purchase prerequisites 0x5505C0 test them, e.g. Moon missions need 2668):
    // everything is owned unless D1B_OWN_ALL=0
    if std::env::var("D1B_OWN_ALL").map_or(true, |v| v != "0") {
        for &f in OWNERSHIP_FLAGS {
            set(f, 2);
        }
    }
    for f in list("D1B_FLAGS_TRUE") {
        set(f, 2);
    }
    for f in list("D1B_FLAGS_FALSE") {
        set(f, 1);
    }
    ov
}

/// Seconds since 1970 for the client's scheduled content: now, or D1B_SERVER_TIME (research).
pub fn server_time() -> i64 {
    std::env::var("D1B_SERVER_TIME").ok().and_then(|v| v.parse().ok()).unwrap_or_else(|| {
        std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs() as i64).unwrap_or(0)
    })
}

fn unlock_flags(n: usize) -> Value {
    Value::Array((0..n).map(|_| Some(Value::Int(1))).collect())
}

/// Character summary 0x80801954 / active character 0x80801714 both start
/// {soid, {race, gender, class}, appearance}.
fn character_head(ch: &crate::account::Character) -> Value {
    use Value::*;
    let (rgc, look) = creation(ch);
    Struct(vec![Some(Int(ch.id)), Some(rgc.unwrap_or(Struct(vec![Some(Int(0)), Some(Int(0)), Some(Int(0))]))), look])
}

/// The class value of a creation request (hex; its {race, gender, class} member 2).
pub(crate) fn creation_class(creation: &str) -> i64 {
    let bytes = unhex(creation);
    match decode(&mut BitReader::new(&bytes), TYPE_CREATE_REQUEST) {
        Value::Struct(f) => match f.first().cloned().flatten() {
            Some(Value::Struct(rgc)) => rgc.get(2).cloned().flatten().map(|v| v.int()).unwrap_or(0),
            _ => 0,
        },
        _ => 0,
    }
}

/// The race value of a creation request (its {race, gender, class} member 0).
fn creation_race(creation: &str) -> i64 {
    match decode(&mut BitReader::new(&unhex(creation)), TYPE_CREATE_REQUEST) {
        Value::Struct(f) => match f.into_iter().next().flatten() {
            Some(Value::Struct(rgc)) => rgc.first().cloned().flatten().map_or(0, |v| v.int()),
            _ => 0,
        },
        _ => 0,
    }
}

/// Head plus the equipped loadout at member `at` (peer character 0x808017FD member 3,
/// character summary 0x80801954 member 4): what the game dresses the character in.
fn character_with_loadout(ch: &crate::account::Character, at: usize) -> Value {
    let mut f = match character_head(ch) {
        Value::Struct(f) => f,
        v => return v,
    };
    f.resize(at + 2, None);
    let mut loadout = crate::gear::loadout_value(&ch.items, level(ch).0, &character_stats(ch));
    if let Value::Struct(m) = &mut loadout {
        m[7] = Some(crate::gear::effects_value(&ch.timers, server_time()));
    }
    f[at] = Some(loadout);
    // next member: 0x80801923 {f32 progress, i32 grimoire, i16}
    f[at + 1] = Some(level_value(ch));
    Value::Struct(f)
}

/// The character's stats with what it wears now.
fn character_stats(ch: &crate::account::Character) -> Vec<(i8, i32)> {
    crate::item_stats::character_stats(&ch.items, &crate::rewards::unlock_state(&flag_settings(Some(ch)), server_time()))
}

/// The character's level (the level progression's record walked through its steps, 0x274AF0)
/// and the progress towards the next level (0..1).
pub(crate) fn level(ch: &crate::account::Character) -> (i64, f32) {
    let defs = crate::progression::definitions();
    let Some(r) = ch.records.iter().find(|r| r.progression == defs.level_progression) else { return (0, 0.0) };
    let (done, left, next, _) = crate::progression::walk_steps(defs.progression(r.progression), r.total);
    let progress = if next > 0 { left as f32 / next as f32 } else { 0.0 };
    (done.max(0) as i64, progress)
}

/// 0x80801923 {f32, i32, i16} (summary member 5, peer character member 4, active character
/// member 17 +8): the nameplate's progress bar towards the next level (0..1), the grimoire
/// score (the stacked-cards number under the level on the character screen: 0x266520 sums
/// the scores of the unlocked grimoire cards) and the emblem worn, by item table row (-1 none; the
/// player card draws it, 0x00a2f8a0).
fn level_value(ch: &crate::account::Character) -> Value {
    use Value::*;
    let grimoire = crate::account::read(|a| a.grimoire) as i64;
    Struct(vec![Some(Float(level(ch).1)), Some(Int(grimoire)), Some(Int(crate::gear::emblem(&ch.items)))])
}

/// 0x808016F8 {i32 level, i32 light, 0x80801923}: active character member 17, activity status member 4.
fn standing_value(ch: &crate::account::Character) -> Value {
    use Value::*;
    let light = character_stats(ch).iter().find(|s| s.0 == 0).map_or(0, |s| s.1 as i64);
    Struct(vec![Some(Int(level(ch).0)), Some(Int(light)), Some(level_value(ch))])
}

/// Character creation (0x1F5): store it and return its id.
pub fn create_character(req: &Request) -> i64 {
    let mut w = BitWriter::default();
    encode(&mut w, TYPE_CREATE_REQUEST, req.body.as_ref().unwrap_or(&Value::Struct(vec![])));
    new_character(hex(&w.finish()))
}

pub fn account_baseline() -> FamilyUpdate {
    use Value::*;
    let account = Struct(vec![Some(Int(account_id())), Some(character_list()), None, None]);
    let mut objects = vec![Object { ty: TYPE_ACCOUNT, soid: account_id(), value: account }];
    for ch in characters() {
        objects.push(Object { ty: TYPE_CHARACTER_SUMMARY, soid: ch.id, value: character_with_loadout(&ch, 4) });
    }
    FamilyUpdate { family: FAMILY_ACCOUNT, root: account_id(), version: crate::account::next_version(FAMILY_ACCOUNT), flags: 1, objects }
}

/// Family 4 (account profile): slot 0 0x80801803 wraps the profile 0x808018C7 {soid,
/// {character count, ids}, ..., +0x68 linked object id, ...}. The client registers it for the
/// account after sign-in and waits for its baseline (account slot ready flag, 0x586970).
pub const FAMILY_PROFILE: u32 = 4;
pub const TYPE_PROFILE: &str = "0x80801803";
/// Family 4 slot 1: the active character's full state (wrapper of 0x80801714 {soid,
/// {race, gender, class}, appearance, ...}). The profile's +0x68 names it; the account slot
/// only reports a character as selected once that object exists (0x586970 / 0x586510).
pub const TYPE_ACTIVE_CHARACTER: &str = "0x80801743";

pub fn profile_baseline() -> FamilyUpdate {
    use Value::*;
    let active = active_character();
    let mut profile: Vec<Option<Value>> = vec![Some(Int(account_id())), Some(character_list()), None, active.as_ref().map(|c| Int(c.id))];
    profile.resize(15, None);
    profile[5] = Some(account_client_state(crate::account::read(|a| a.client_state.clone())));
    // member 6 (+0x4C0, 0x80800FE6): the account's inventory list (inventory.rs): the vault's
    // items, each in the vault section the vault vendor transfers its bucket to, and the
    // account-wide currencies (Glimmer, Silver, Legendary Marks), also those a character carries
    let (entries, errors) = crate::account::read(|a| {
        crate::inventory::account_entries(&a.vault, a.characters.iter().flat_map(|c| c.items.iter()))
    });
    for e in errors {
        tracing::warn!("account inventory: {e}");
    }
    profile[6] = Some(crate::inventory::list_value(&entries));
    // member 9 (+0x304C, 0x80804745): 127 x 0x8080176B, the account-scope progression records
    // (scope 0) at their definition's account slot (+0x30)
    let defs = crate::progression::definitions();
    let mut slots: Vec<Option<Value>> = vec![None; 127];
    for r in crate::account::read(|a| a.records.clone()) {
        if let Some(slot) = defs.progression(r.progression).map(|d| d.account_slot).filter(|s| (0..127).contains(s)) {
            slots[slot as usize] = Some(Struct(vec![Some(Int(r.total as i64)), Some(Int(r.accumulator_a as i64)),
                                                    Some(Int(r.accumulator_b as i64)), Some(Int(r.progression as i64))]));
        }
    }
    if slots.iter().any(|s| s.is_some()) {
        profile[9] = Some(Array(slots));
    }
    let mut stored = unlock_flags(3100);
    set_slots(&mut stored, active.as_ref(), |s| match s { FlagSlot::Profile(i) => Some(i), _ => None });
    profile[10] = Some(stored);
    // +0x4AC0 (0x80800FD7): {i64, {count, 64 {flag, state}}, {count, 64 {value, i32}}}:
    // overrides for flags of no storage scope (applied by 0x28BC60 case 5)
    let ov: Vec<Option<Value>> = profile_flag_overrides(active.as_ref())
        .into_iter()
        .map(|(flag, state)| Some(Struct(vec![Some(Int(flag)), Some(Int(state))])))
        .collect();
    profile[12] = Some(Struct(vec![None, Some(Struct(vec![Some(Int(ov.len() as i64)), Some(Array(ov))])),
                                   Some(Struct(vec![Some(Int(0)), Some(Array(vec![]))]))]));
    // +0x5428 (0x80801807): {i64, 512 more flags}
    let mut extra = unlock_flags(512);
    set_slots(&mut extra, active.as_ref(), |s| match s { FlagSlot::ProfileExtra(i) => Some(i), _ => None });
    profile[14] = Some(Struct(vec![None, Some(extra)]));
    let profile = Struct(profile);
    let mut objects = vec![Object { ty: TYPE_PROFILE, soid: account_id(), value: Struct(vec![Some(profile)]) }];
    if let Some(ch) = active {
        let mut c = match character_head(&ch) {
            Struct(f) => f,
            _ => vec![],
        };
        c.resize(18, None);
        // member 6 (+0x2C20, 0x808017B9): the activity it is in {index, 0, .., completed}; -1, -1: none
        let (index, second, completed) = crate::rewards::current_activity(ch.id).map_or((-1, -1, false), |(i, done)| (i as i64, 0, done));
        c[6] = Some(Struct(vec![Some(Int(index)), Some(Int(second)), Some(Int(0)), Some(Int(0)), Some(Int(0)), Some(Bool(completed))]));
        c[7] = stored_state(ch.client_state.clone(), TYPE_CHARACTER_CLIENT_STATE);
        // +0x3E58 (0x80801755) member 7 (+0x3E80, 0x808017B4 {present, i64 seconds}): the
        // server time the scheduled unlock flags (scope 12: expansions, events, weekly
        // rotations) are evaluated at (0x265100). Without it the client counts from 0, i.e.
        // 1970, before anything was released.
        let mut timing = vec![None; 8];
        timing[7] = Some(Struct(vec![Some(Bool(true)), Some(Int(server_time()))]));
        c[9] = Some(Struct(timing));
        // character flags (slot 673 = flag 2838: a new character, held in the prologue;
        // it also gates joining, 0x546F20)
        let mut flags = unlock_flags(2560);
        set_slots(&mut flags, Some(&ch), |s| match s { FlagSlot::Character(i) => Some(i), _ => None });
        c[11] = Some(flags);
        // member 12 (+0x5DC0): the character's unlock counters
        let mut counters = vec![Some(Int(0)); 1024];
        for (&counter, &value) in &ch.counters {
            if let Some(i) = counter_slot(counter) {
                counters[i] = Some(Int(value as i64));
            }
        }
        c[12] = Some(Array(counters));
        // +0x6FD0 (0x808018BB) +0x84: up to 20 {flag, state} overrides for flags kept
        // nowhere else (applied by 0x28BC60 scope 0, after the stored lists; e.g. 836, which
        // gates the prologue)
        let overrides: Vec<Option<Value>> = profile_flag_overrides(Some(&ch))
            .into_iter()
            .take(20)
            .map(|(f, st)| Some(Struct(vec![Some(Int(f)), Some(Int(st))])))
            .collect();
        // member 5: equipped item ids in equipment slot order
        c[5] = Some(crate::gear::equipment_value(&ch.items));
        // member 10 (+0x3E90): what lies in the world for the character
        c[10] = Some(crate::loot::records_value(&ch.loot));
        // member 13 (+0x6DC0, 64 x i64): until when each effect of a used item lasts (crate::trade; 0026ebf0 sets them,
        // 0026e690 refuses the next use before then)
        if !ch.timers.is_empty() {
            c[13] = Some(Array((0..64).map(|t| Some(Int(ch.timers.get(&t).copied().unwrap_or(0)))).collect()));
        }
        // member 3: the character's inventory (every item it carries)
        c[3] = Some(crate::gear::inventory_value(&ch.items, &ch.lost_items));
        // member 8 (+0x3660, 0x808047A7): the character's progressions, {7-bit count, up to
        // 127 x 0x8080176B {i32 total, i32, i32, i16 progression index}} (0x275A00, scope 1).
        // The character level is the level progression's (definitions globals +0x166) total
        // walked through its steps (0x274AF0); 0x265C50 recomputes member 17 from it.
        // A character always has the records the client takes without looking whether they are there (served_records).
        let records: Vec<Option<Value>> = served_records(&ch.records)
            .iter()
            .take(127)
            .map(|r| {
                Some(Struct(vec![Some(Int(r.total as i64)), Some(Int(r.accumulator_a as i64)), Some(Int(r.accumulator_b as i64)),
                                 Some(Int(r.progression as i64))]))
            })
            .collect();
        c[8] = Some(Struct(vec![Some(Int(records.len() as i64)), Some(Array(records))]));
        // member 17 0x808016F8 {i32 level, i32 light, 0x80801923 {f32 progress, ...}}:
        // recomputed by the game (0x265C50: level from the progression above, Light by
        // 002661e0 from the equipped items' instance data); sent as what those come to
        c[17] = Some(standing_value(&ch));
        let mut st = vec![None; 8];
        st[5] = Some(Struct(vec![Some(Int(overrides.len() as i64)), Some(Array(overrides))]));
        // member 7 (+0x714C): every activity passes its requirement checks (0x2648D0: the
        // unlock lists 0x267BC0 / 0x2679E0 and 0x2680A0 all yield when it is set; the director
        // lists every activity, 0x263C20). D1B_ALL_ACTIVITIES=1 (research / test characters).
        if std::env::var("D1B_ALL_ACTIVITIES").is_ok_and(|v| v == "1") {
            st[7] = Some(Bool(true));
        }
        c[15] = Some(Struct(st));
        objects.push(Object { ty: TYPE_ACTIVE_CHARACTER, soid: ch.id, value: Struct(vec![Some(Struct(c))]) });
        // the character's items as inventory items (slot 3)
        for (id, v) in crate::gear::item_values(&ch, &ch.items).into_iter().chain(crate::gear::item_values(&ch, &ch.lost_items)) {
            objects.push(Object { ty: crate::gear::TYPE_ITEM, soid: id, value: v });
        }
    }
    // the vault's instanced items, owned by the account
    let owner = account_id();
    for (id, v) in crate::account::read(|a| crate::gear::owned_item_values(owner, crate::gear::OWNER_ACCOUNT, &a.vault)) {
        objects.push(Object { ty: crate::gear::TYPE_ITEM, soid: id, value: v });
    }
    FamilyUpdate { family: FAMILY_PROFILE, root: account_id(), version: crate::account::next_version(FAMILY_PROFILE), flags: 1, objects }
}

/// Family 0 (peer view of an account, rooted at the account id): what every peer in an
/// activity subscribes to for each member (c_investment_peer_subscription_manager, 0x57D1D0,
/// fed by the roster the simulation host enqueues, 0x58B570). Slot 0 0x80801921 {soid,
/// character id @8, ...}; slot 1 0x808017FD {soid, {race, gender, class}, appearance,
/// loadout 0x80801855 @0x30, ...}. The character data cache (0x58D940 / 0x58DC90) resolves
/// account -> character through them and builds the player configuration (body, gear;
/// 0x911850 -> player data +0x1660) the spawner needs: without it the player gets no body.
pub const FAMILY_PEER: u32 = 0;
pub const TYPE_PEER_ACCOUNT: &str = "0x80801921";
pub const TYPE_PEER_CHARACTER: &str = "0x808017fd";

pub fn peer_baseline() -> FamilyUpdate {
    use Value::*;
    let active = active_character();
    let mut objects = vec![Object {
        ty: TYPE_PEER_ACCOUNT,
        soid: account_id(),
        value: Struct(vec![Some(Int(account_id())), active.as_ref().map(|c| Int(c.id))]),
    }];
    if let Some(ch) = active {
        objects.push(Object { ty: TYPE_PEER_CHARACTER, soid: ch.id, value: character_with_loadout(&ch, 3) });
    }
    FamilyUpdate { family: FAMILY_PEER, root: account_id(), version: crate::account::next_version(FAMILY_PEER), flags: 1, objects }
}

/// Baseline of a family the client subscribes to (BAP message 12). Families we hold no
/// objects for get an empty baseline (the client logs "object-count of zero" but marks the
/// family live, which is what the peer-subscription check waits for).
pub fn family_baseline(family: u32, root: i64) -> Option<FamilyUpdate> {
    // Another player's account root (a friend subscribing): build it as that player.
    if let Some(slot) = account_slot(root).filter(|_| root != account_id()) {
        let players = crate::account::players();
        if let Some(name) = players.get(slot) {
            return crate::account::as_player(name, || own_family_baseline(family, root)).unwrap_or_else(|e| {
                tracing::warn!("cannot load family {family} for {name:?}: {e}");
                None
            });
        }
    }
    own_family_baseline(family, root)
}

/// Family 7: the player's network session (what a friend's join manager reads after the
/// roster's "join"). Slot 0 0x8080192C {soid, id of the slot-1 object}; slot 1 0x80801899 {soid, 0x808018FE
/// {bytes[<=128] (0x808043BC: u8 length, bytes) = the 0x4E-byte fireteam session data (the
/// PSN session-data / presence blob: host address, id, security key), u64 network
/// compatibility value (0x5001; the joiner compares it with its own, 0x78C210)}}.
pub const FAMILY_SESSION: u32 = 7;

pub fn session_baseline() -> FamilyUpdate {
    use Value::*;
    // the 0x4E-byte session data (0x2E94F0 copies it only at exactly that length)
    let sid = crate::npwebapi::session_data(&crate::account::current()).filter(|d| d.len() == 0x4E);
    let net_version = crate::account::read(|a| a.net_version).unwrap_or(0x5001) as i64;
    // slot 0 {soid, id of the slot-1 session object} (0x57AA70 follows it; 0 = no session)
    let session_soid = account_id() + 7;
    let mut objects = vec![Object {
        ty: "0x8080192c",
        soid: account_id(),
        value: Struct(vec![Some(Int(account_id())), Some(Int(if sid.is_some() { session_soid } else { 0 }))]),
    }];
    if let Some(sid) = sid {
        let bytes: Vec<Option<Value>> = sid.iter().map(|&b| Some(Int(b as i64))).collect();
        let text = Struct(vec![Some(Int(bytes.len() as i64)), Some(Array(bytes))]);
        objects.push(Object {
            ty: "0x80801899",
            soid: session_soid,
            value: Struct(vec![Some(Int(session_soid)), Some(Struct(vec![Some(text), Some(Int(net_version))]))]),
        });
    }
    FamilyUpdate { family: FAMILY_SESSION, root: account_id(), version: crate::account::next_version(FAMILY_SESSION), flags: 1, objects }
}

/// Family 2: the player's activity status (read by a friend's join manager, 0x580840 /
/// 0x57A970) and by the player cards of the orbit and the roster (0x00a3f1c0). Slot 0 0x808018B7 {soid, id of the
/// character played, ...}; slot 1 0x80801810 {the character's id, i16 @8, i16 @10 (activity indices the join checks when
/// set), i8, 0x808016F8 @16 (level, Light, emblem), 0x808018DB @36 (fireteam limits and privacy)}. The card looks the
/// same id up among the peers' characters (family 0) and shows that one's level, Light and emblem, or without it the ones
/// here: with an id of no character it read level 0 and no emblem (B0380). For now both indices are -1 (unknown),
/// which the join check skips, and the fireteam is open with room for three. No character chosen: nothing to join.
pub const FAMILY_STATUS: u32 = 2;

pub fn status_baseline() -> FamilyUpdate {
    use Value::*;
    let active = active_character();
    let mut objects = vec![Object {
        ty: "0x808018b7",
        soid: account_id(),
        value: Struct(vec![Some(Int(account_id())), active.as_ref().map(|c| Int(c.id))]),
    }];
    if let Some(ch) = active {
        // +36 0x808018DB.+0 0x808018E5 {max fireteam size, max size in an activity with a
        // limit, privacy (0 open, 1 friends, 2 invite, 3 closed), flags}: what a friend's join
        // check (0x955EF0) compares with its fireteam (bits 0x4/0x10000/0x1000/0x2000/0x8..).
        let limits = Struct(vec![Some(Struct(vec![Some(Int(3)), Some(Int(3)), Some(Int(0)), Some(Int(0))])), None, None]);
        objects.push(Object {
            ty: "0x80801810",
            soid: ch.id,
            value: Struct(vec![Some(Int(ch.id)), Some(Int(-1)), Some(Int(-1)), None, Some(standing_value(&ch)), Some(limits)]),
        });
    }
    FamilyUpdate { family: FAMILY_STATUS, root: account_id(), version: crate::account::next_version(FAMILY_STATUS), flags: 1, objects }
}

fn own_family_baseline(family: u32, root: i64) -> Option<FamilyUpdate> {
    Some(match family {
        FAMILY_STATUS if root == account_id() => status_baseline(),
        FAMILY_SESSION if root == account_id() => session_baseline(),
        FAMILY_ACCOUNT if root == account_id() => account_baseline(),
        FAMILY_PROFILE if root == account_id() => profile_baseline(),
        FAMILY_PEER if root == account_id() => peer_baseline(),
        _ => FamilyUpdate { family, root, version: crate::account::next_version(family), flags: 1, objects: vec![] },
    })
}

/// Family-5 root object id: the client pre-registers that family with this soid and binds
/// the 0x1F7 response's last struct to it (0x586A10 -> 0x56D110).
pub const FAMILY5_ROOT_SOID: i64 = i64::MAX;
/// Account id returned by investment sign-in (0x1F7 response +8); the client keeps it in its
/// account slot (0x586A10) and needs it non-zero.
pub const ACCOUNT_ID_BASE: i64 = 0x4D31_0000_0000_0001;
pub fn account_id_for_slot(slot: usize) -> i64 {
    ACCOUNT_ID_BASE + ((slot as i64) << 32)
}

/// Only an account root, never a character, item or session object.
pub fn account_slot(id: i64) -> Option<usize> {
    let offset = id.checked_sub(ACCOUNT_ID_BASE)?;
    (offset >= 0 && offset & 0xffff_ffff == 0).then_some((offset >> 32) as usize)
}

/// The current player's account id (slot n: base + n << 32).
pub fn account_id() -> i64 {
    ACCOUNT_ID_BASE + crate::account::id_offset()
}

/// A talent grid request on one of the active character's items or the vault's.
fn grid_request(item: i64, request: u16, node: i64) -> Result<(), String> {
    let node = usize::try_from(node).map_err(|_| format!("node {node}"))?;
    crate::account::with(|a| {
        let active = a.active;
        let items = a.characters.iter_mut().filter(|c| Some(c.id) == active).flat_map(|c| c.items.iter_mut()).chain(a.vault.iter_mut());
        let mut found = None;
        for it in items {
            if it.id == item {
                found = Some(it);
                break;
            }
        }
        let it = found.ok_or_else(|| "not an item of the active character or the vault".to_string())?;
        crate::gear::grid_request(it, request, node)
    })
}

/// Build the response payload for a world server request (None: no response). Every
/// request needs an answer, in order: the client matches a response only against the oldest
/// outstanding request of each send queue (0xB30960), so one unanswered message blocks the
/// rest of its queue.
pub fn respond(req: &Request) -> Option<Vec<u8>> {
    use Value::*;
    Some(match req.id {
        // investment sign-in: {status {i8, i32}, i64, i32, i32, family-5 root object}
        0x1f7 => {
            crate::account::transient(|a| {
                a.active = None;
                a.activity = None;
                a.profile_dirty = false;
            });
            response(0x1f7, &Struct(vec![None, Some(Int(account_id())), Some(Int(0)), Some(Int(0)),
                                               Some(Struct(vec![Some(Int(FAMILY5_ROOT_SOID))]))]))
        }
        // subscribe to a family {family type, root soid}: status + the family's baseline
        0xce => {
            let family = match &req.body {
                Some(Struct(f)) => f.first().cloned().flatten().map(|v| v.int()).unwrap_or(-1),
                _ => -1,
            };
            let update = match family as u32 {
                FAMILY_ACCOUNT => Some(queuez_update(&[account_baseline()])),
                _ => None,
            };
            response_with_extra(0xce, &Struct(vec![]), update.as_deref())
        }
        // {status, family-5 root object}: same binding as sign-in
        // character creation: {status, new character id}; the caller then pushes the
        // account and profile families with the new character
        0x1f5 => {
            let id = create_character(req);
            response(0x1f5, &Struct(vec![None, Some(Int(id))]))
        }
        // the client's own state, reported every few seconds: account (0x2BD: seen /
        // acknowledged bits such as dismissed promotions, settings) and active character
        // (0x2BE). The profile carries it back (members 5 / 7); without that the client
        // reverts to what the server has, e.g. the Destiny 2 pre-order screen comes back
        // right after every dismissal.
        // character chosen on the character screen {character id}: {status}; the caller then
        // pushes the profile with that character as the active one
        0x1f8 => {
            let id = match &req.body {
                Some(Struct(f)) => f.first().cloned().flatten().map(|v| v.int()).unwrap_or(0),
                _ => 0,
            };
            if !select_character(id) {
                tracing::warn!("invest: 0x1f8 names character {id:#x}, which this account does not have");
            }
            empty_response(req.id)
        }
        0x2bd | 0x2be => {
            let state = match &req.body {
                Some(Struct(f)) => f.first().cloned().flatten(),
                _ => None,
            };
            // the character's state changes all the time (it holds where the player is), so
            // only an account state change is pushed back right away
            if state.map_or(false, |v| store_client_state(req.id, &v)) && req.id == 0x2bd {
                mark_profile_dirty();
            }
            // D1B_TEST_XP=<amount> (research): every character state report grants that much
            // combat experience to the active character and pushes the profile, standing in for
            // the kill rewards the activity host would pay (rewards.rs) to see the client take
            // a level reached mid-session
            if req.id == 0x2be {
                if let Some(amount) = std::env::var("D1B_TEST_XP").ok().and_then(|v| v.parse().ok()) {
                    if let Some(g) = crate::rewards::grant_active(crate::rewards::COMBAT_XP, amount) {
                        tracing::info!("rewards: {amount} combat xp to character {}: level {} -> {} ({} events)",
                                       g.character, g.level_before, g.level_after, g.events.len());
                        mark_profile_dirty();
                    }
                }
            }
            empty_response(req.id)
        }
        0xcd => response(0xcd, &Struct(vec![None, Some(Struct(vec![Some(Int(FAMILY5_ROOT_SOID))]))])),
        // talent grid requests from the item screens {item id, node}: the item's node states
        // change and the profile is pushed (gear::grid_request). A request the backend refuses
        // is answered all the same (no failure status is known) and the item stays as it was.
        // 0x324 (a node activated with another item, 0026f260) and 0x323 (no sender in this
        // build) are not handled.
        0x321 | 0x322 => {
            let (item, node) = match &req.body {
                Some(Struct(f)) => (f.first().cloned().flatten().map(|v| v.int()).unwrap_or(0),
                                    f.get(1).cloned().flatten().map(|v| v.int()).unwrap_or(-1)),
                _ => (0, -1),
            };
            match grid_request(item, req.id, node) {
                Ok(()) => {
                    tracing::info!("invest: {:#x}: item {item} node {node}", req.id);
                    mark_profile_dirty();
                }
                Err(e) => tracing::warn!("invest: {:#x}: item {item} node {node}: {e}", req.id),
            }
            empty_response(req.id)
        }
        // a transfer through a vendor {i8 vendor, i8 category, i64 instance id, i16 item index,
        // i32 quantity} (0x808018CE; sent by the item screen's action 7, 00a29d30 -> 005526a0,
        // after the client's own check 0026d970): the vault's moves an item between the active
        // character and the vault (inventory::transfer). A transfer the backend refuses is
        // answered all the same (no failure status is known) and nothing moves.
        0x195 => {
            let f = match &req.body {
                Some(Struct(f)) => f.clone(),
                _ => vec![],
            };
            let int = |i: usize| f.get(i).cloned().flatten().map(|v| v.int());
            let (vendor, category, instance, index, quantity) =
                (int(0).unwrap_or(-1), int(1).unwrap_or(-1), int(2).unwrap_or(0), int(3).unwrap_or(-1), int(4).unwrap_or(0));
            match vendor_transfer(vendor, category, instance, index, quantity) {
                Ok(()) => {
                    tracing::info!("invest: transfer: vendor {vendor} bucket {category} item {instance} (index {index}) x{quantity}");
                    mark_profile_dirty();
                }
                Err(e) => tracing::warn!("invest: transfer: vendor {vendor} bucket {category} item {instance} (index {index}) x{quantity}: {e}"),
            }
            empty_response(req.id)
        }
        // buying, wearing, dismantling (crate::trade); the caller then pushes the profile and the peer view
        id @ (crate::quests::ANSWER | crate::trade::BUY | crate::trade::EQUIP | crate::trade::UNEQUIP | crate::trade::ACTION | crate::trade::MARK) => {
            match crate::trade::answer(id, req.body.as_ref().unwrap_or(&Struct(vec![]))) {
                Ok(said) => tracing::info!("trade: {said}"),
                Err(e) => tracing::warn!("trade: {id:#x}: {e}"),
            }
            empty_response(id)
        }
        // a world drop picked up (crate::loot); the caller then pushes the profile and the peer view
        crate::loot::CLAIM => response(crate::loot::CLAIM, &crate::loot::answer(req.body.as_ref())),
        id => empty_response(id),
    })
}

fn vendor_transfer(vendor: i64, category: i64, instance: i64, index: i64, quantity: i64) -> Result<(), String> {
    let category = u8::try_from(category).map_err(|_| format!("bucket {category}"))?;
    let direction = crate::inventory::transfer_direction(vendor, category)?;
    let row = usize::try_from(index).ok().and_then(|i| crate::gear::items().get(i)).ok_or_else(|| format!("item index {index}"))?;
    let quantity = i32::try_from(quantity).map_err(|_| format!("quantity {quantity}"))?;
    crate::account::with(|a| {
        let active = a.active.ok_or("no active character")?;
        let ch = a.characters.iter_mut().find(|c| c.id == active).ok_or("no active character")?;
        crate::inventory::transfer(direction, &mut ch.items, &mut ch.lost_items, &mut a.vault, instance, row.hash, quantity)
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The console's setup screens do not come up: not on a new account, an imported one, or one that was asked before.
    #[test]
    fn the_first_start_setup_is_done() {
        let asked = {
            let Value::Struct(mut s) = account_client_state(None) else { panic!() };
            let Some(Value::Struct(p)) = &mut s[1] else { panic!() };
            let Some(Value::Struct(own)) = &mut p[1] else { panic!() };
            (own[0], own[12]) = (Some(Value::Bool(false)), Some(Value::Int(5)));
            let mut w = BitWriter::default();
            encode(&mut w, TYPE_ACCOUNT_CLIENT_STATE, &Value::Struct(s));
            hex(&w.finish())
        };
        for (stored, brightness) in [(None, 8), (Some(seen_everything_state()), 8), (Some(asked), 5)] {
            let mut w = BitWriter::default();
            encode(&mut w, TYPE_ACCOUNT_CLIENT_STATE, &account_client_state(stored));
            let sent = show(&decode(&mut BitReader::new(&w.finish()), TYPE_ACCOUNT_CLIENT_STATE));
            assert!(sent.contains(&format!("{{true, 0, 0, 2, 0, 1, 0, 3, 0, 0, 0, 0, {brightness}, 6,")), "{}", &sent[sent.len() - 300..]);
        }
    }

    #[test]
    fn create_character_roundtrip() {
        let _store = crate::account::test_store();
        // request: race 1, gender 0, class 2 and a default appearance
        let body = Value::Struct(vec![Some(Value::Struct(vec![Some(Value::Int(1)), Some(Value::Int(0)), Some(Value::Int(2))]))]);
        let mut w = BitWriter::default();
        w.bits(0x1f5, 16);
        encode(&mut w, TYPE_CREATE_REQUEST, &body);
        w.bit(false);
        let req = parse_request(&w.finish());
        assert_eq!(req.id, 0x1f5);
        let resp = respond(&req).unwrap();
        let mut r = BitReader::new(&resp);
        assert_eq!(r.bits(16), 0x1f5);
        let v = decode(&mut r, &schema().messages["0x1f5"].res);
        assert!(show(&v).contains(&first_character_id().to_string()), "{}", show(&v));
        let ch = &crate::account::characters()[0];
        assert!(show(&character_head(ch)).starts_with(&format!("{{{}, {{1, 0, 2}}", first_character_id())));
        // what a new character starts with: the warlock's starting subclass and first gear, all worn, a level
        // record at 0 (level 1) and the flags of its creation record, 2838 true among them
        let sub = &ch.items[..];
        assert_eq!(sub.iter().skip(1).map(|i| i.hash).collect::<Vec<_>>(), crate::gear::STARTING_GEAR[2]);
        assert!(sub.iter().all(|i| i.equipped));
        assert_eq!(creation_flags(2, 1), [2838, 2859, 931, 932, 864, 883, 894, 898, 843, 1875, 899, 2874, 3740]);
        assert_eq!(crate::account::read(|a| a.flags.get(&883).copied()), Some(2), "an account flag");
        assert_eq!((sub[0].hash, sub[0].equipped, sub[0].id), (3828867689, true, crate::account::FIRST_ITEM_ID));
        assert_eq!(ch.records, vec![crate::progression::Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression: 117 }]);
        assert_eq!(ch.flags.get(&2838), Some(&2));
        assert_eq!(level(ch), (1, 0.0));
        // the families are built from that storage
        let profile = profile_baseline();
        let active = profile.objects.iter().find(|o| o.ty == TYPE_ACTIVE_CHARACTER).expect("active character");
        let Value::Struct(w) = &active.value else { panic!() };
        let Some(Value::Struct(c)) = &w[0] else { panic!() };
        // equipment entry 0 is the subclass slot; the inventory holds it at the
        // first entry of the subclass bucket's section (6: entries 40..43), the rest free
        assert!(show(c[5].as_ref().unwrap()).starts_with(&format!("[{}, {},", crate::account::FIRST_ITEM_ID, crate::account::FIRST_ITEM_ID + 1)), "{}", show(c[5].as_ref().unwrap()));
        let inv = show(c[3].as_ref().unwrap());
        let free = "{-1}, ".repeat(40);
        assert!(inv.starts_with(&format!("{{8, [{free}{{713, {}, 1, -, -}}, {{-1}}", crate::account::FIRST_ITEM_ID)), "{inv}");
        assert!(show(c[8].as_ref().unwrap()).starts_with("{2, [{0, 0, 0, 117}, {0, 0, 0, 118}"), "{}", show(c[8].as_ref().unwrap()));
        assert!(show(c[17].as_ref().unwrap()).starts_with("{1, 3,"), "{}", show(c[17].as_ref().unwrap()));
        let items: Vec<&Object> = profile.objects.iter().filter(|o| o.ty == crate::gear::TYPE_ITEM).collect();
        assert_eq!(items.len(), 8);
        assert_eq!(items[0].soid, crate::account::FIRST_ITEM_ID);
        let summary = account_baseline();
        let s = summary.objects.iter().find(|o| o.ty == TYPE_CHARACTER_SUMMARY).expect("summary");
        assert!(show(&s.value).contains(&format!("{{{}, 713, ", crate::account::FIRST_ITEM_ID)), "{}", show(&s.value));
        // the pushes encode
        assert!(!queuez_update(&[summary, profile]).is_empty());
    }

    fn account_progression() -> i16 {
        crate::progression::definitions().progressions.iter().position(|p| p.scope == 0 && p.account_slot >= 0).expect("account progression") as i16
    }

    #[test]
    fn profile_pushes_are_per_player() {
        use crate::account::as_player;
        let _store = crate::account::test_store();
        as_player("Alice", mark_profile_dirty).unwrap();
        assert!(!as_player("Bob", take_profile_dirty).unwrap());
        as_player("Bob", mark_profile_dirty).unwrap();
        as_player("Alice", mark_profile_dirty).unwrap();
        assert!(as_player("Alice", take_profile_dirty).unwrap());
        assert!(!as_player("Alice", take_profile_dirty).unwrap(), "one push covers both changes");
        assert!(as_player("Bob", take_profile_dirty).unwrap());
        assert!(!as_player("Bob", take_profile_dirty).unwrap());
    }

    /// A character made before there was starting gear, with armour it was given since but could not put on.
    #[test]
    fn a_bare_character_is_dressed_once() {
        let _store = crate::account::test_store();
        new_character(String::new());
        crate::account::with(|a| {
            a.characters[0].items.truncate(1);
            let spare = crate::account::new_item(a, 0, crate::gear::STARTING_GEAR[0][3]);
            a.characters[0].items.push(spare);
        });
        for _ in 0..2 {
            let items = characters()[0].items.clone();
            assert_eq!(items.len(), 2 + 7);
            assert_eq!(items.iter().filter(|i| i.equipped).count(), 1 + 7);
        }
    }

    /// An account with several characters: nothing is played until the client chooses (0x1F8).
    #[test]
    fn character_selection_and_what_the_screens_show() {
        let _store = crate::account::test_store();
        crate::account::as_player("selection-test", || {
            let make = |id: i64, xp: i32| crate::account::Character {
                id,
                creation: String::new(),
                client_state: None,
                items: vec![],
                records: vec![crate::progression::Record { total: xp, accumulator_a: 0, accumulator_b: 0, progression: 117 }],
                flags: Default::default(),
                stats: vec![(crate::gear::LIGHT_STAT, 400)],
                lost_items: vec![],
                loot: vec![],
                loot_received: vec![],
                timers: Default::default(),
                counters: Default::default(),
            };
            crate::account::with(|a| {
                a.characters = vec![make(71, 346000), make(72, 900)];
                // an account-scope record (the first progression with an account slot)
                a.records = vec![crate::progression::Record { total: 4000, accumulator_a: 0, accumulator_b: 0, progression: account_progression() }];
            });
            let request = |id: u16, character: i64| {
                let mut w = BitWriter::default();
                w.bits(id as u64, 16);
                encode(&mut w, &schema().messages[&format!("{id:#x}")].req, &Value::Struct(vec![Some(Value::Int(character))]));
                w.bit(false);
                respond(&parse_request(&w.finish())).unwrap()
            };
            // sign-in: no character is active, the profile names none and carries no active object
            let profile = profile_baseline();
            assert!(active_character().is_none());
            assert!(profile.objects.iter().all(|o| o.ty != TYPE_ACTIVE_CHARACTER));
            assert!(peer_baseline().objects.iter().all(|o| o.ty != TYPE_PEER_CHARACTER));
            // a character the account does not have is not chosen
            request(0x1f8, 99);
            assert_eq!(crate::account::with(|a| a.active), None);
            request(0x1f8, 72);
            assert_eq!(active_character().map(|c| c.id), Some(72));
            request(0x1f8, 71);
            let profile = profile_baseline();
            let active = profile.objects.iter().find(|o| o.ty == TYPE_ACTIVE_CHARACTER).expect("active character");
            assert_eq!(active.soid, 71);
            let Value::Struct(w) = &active.value else { panic!() };
            let Some(Value::Struct(c)) = &w[0] else { panic!() };
            // member 17: level 40 and the Light of what is worn (the starting gear), not the one reported at the import
            assert!(show(c[17].as_ref().unwrap()).starts_with("{40, 3,"), "{}", show(c[17].as_ref().unwrap()));
            // the profile's account records, at the definition's account slot
            let Value::Struct(w) = &profile.objects[0].value else { panic!() };
            let Some(Value::Struct(p)) = &w[0] else { panic!() };
            let Some(Value::Array(slots)) = &p[9] else { panic!("no account records") };
            let slot = crate::progression::definitions().progressions[account_progression() as usize].account_slot as usize;
            assert_eq!((slots.len(), slots.iter().filter(|s| s.is_some()).count()), (127, 1));
            assert_eq!(show(slots[slot].as_ref().unwrap()), format!("{{4000, 0, 0, {}}}", account_progression()));
            // the character list: each summary's loadout starts with the level and lists the stats
            let summary = account_baseline();
            let levels: Vec<String> = summary.objects.iter().filter(|o| o.ty == TYPE_CHARACTER_SUMMARY).map(|o| {
                let Value::Struct(f) = &o.value else { panic!() };
                let Some(Value::Struct(l)) = &f[4] else { panic!() };
                format!("{} {}", show(l[0].as_ref().unwrap()), &show(l[12].as_ref().unwrap())[..8])
            }).collect();
            assert_eq!(levels, vec!["40 [{0, 3},", "2 [{0, 3},"]);
            crate::rewards::activity_started(93);
            // sign-in again: the choice is made anew
            respond(&parse_request(&{
                let mut w = BitWriter::default();
                w.bits(0x1f7, 16);
                encode(&mut w, &schema().messages["0x1f7"].req, &Value::Struct(vec![]));
                w.bit(false);
                w.finish()
            }));
            assert!(active_character().is_none());
            assert_eq!(crate::rewards::current_activity(71), None);
            assert!(!take_profile_dirty());
        }).unwrap();
    }

    #[test]
    fn unlock_flag_storage_lists() {
        let tag = crate::progression::tag(UNLOCK_FLAG_STORAGE);
        let (p, x, c) = (storage_list(tag, 0x08), storage_list(tag, 0x18), storage_list(tag, 0x28));
        assert_eq!((p.len(), x.len(), c.len()), (3100, 274, 2189));
        assert_eq!((&p[..3], &x[..3], &c[..3]), (&[0, 1, 2][..], &[304, 305, 306][..], &[34, 35, 36][..]));
        assert_eq!(flag_slot(305), Some(FlagSlot::ProfileExtra(1)));
        assert_eq!(flag_slot(36), Some(FlagSlot::Character(2)));
    }

    #[test]
    fn vault_transfer_requests_move_items() {
        let _store = crate::account::test_store();
        let dir = crate::bungie::tests::dattowatto("vault_transfer");
        let (mut account, _) = crate::bungie::import(&dir).expect("import");
        let ch = account.characters[0].id;
        account.active = Some(ch);
        // an unequipped weapon the character carries (the public import has only what is
        // equipped: a copy of one of those, under a new id)
        let mut item = account.characters[0].items.iter()
            .find(|it| crate::gear::by_hash(it.hash).is_some_and(|r| (2..=4).contains(&r.bucket) && r.unique))
            .expect("a weapon").clone();
        item.id = 7_000_000_001;
        item.equipped = false;
        account.characters[0].items.push(item.clone());
        let row = crate::gear::by_hash(item.hash).unwrap();
        crate::account::replace(&crate::account::current(), account).unwrap();
        let transfer = |category: u8| {
            let body = Value::Struct([26, category as i64, item.id, row.index, 1].into_iter().map(|v| Some(Value::Int(v))).collect());
            let mut w = BitWriter::default();
            w.bits(0x195, 16);
            encode(&mut w, &schema().messages["0x195"].req, &body);
            w.bit(false);
            assert!(respond(&parse_request(&w.finish())).is_some());
        };
        let account_list = || {
            let p = profile_baseline();
            let Value::Struct(top) = &p.objects[0].value else { panic!() };
            let Some(Value::Struct(profile)) = &top[0] else { panic!() };
            let Some(Value::Struct(list)) = &profile[6] else { panic!() };
            let Some(Value::Array(e)) = &list[1] else { panic!() };
            e.iter().enumerate().filter_map(|(i, v)| match v {
                Some(Value::Struct(f)) if f.len() == 5 => Some((i, f[1].as_ref().map(|v| v.int()))),
                _ => None,
            }).collect::<Vec<_>>()
        };
        transfer(row.bucket);
        assert!(crate::account::with(|a| a.vault.iter().any(|i| i.id == item.id) && !a.characters[0].items.iter().any(|i| i.id == item.id)));
        assert_eq!(account_list(), vec![(200, Some(item.id))], "in the vault's weapon section");
        let owned = profile_baseline().objects.iter().any(|o| o.soid == item.id && show(&o.value).contains(&format!("{{{}, {{{}, 0}}", item.id, account_id())));
        assert!(owned, "the vault's item object is the account's");
        transfer(24);
        assert!(crate::account::with(|a| a.vault.is_empty() && a.characters[0].items.iter().any(|i| i.id == item.id)));
        assert!(account_list().is_empty());
    }

    #[test]
    fn grid_requests_change_the_item() {
        let _store = crate::account::test_store();
        let dir = crate::bungie::tests::dattowatto("grid_requests");
        let (mut account, _) = crate::bungie::import(&dir).expect("import");
        let ch = account.characters[0].id;
        account.active = Some(ch);
        // the first item with a node whose set has another node active
        let (item, node) = account.characters[0].items.iter().find_map(|it| {
            let row = crate::gear::by_hash(it.hash)?;
            let grid = crate::gear::grids().get(row.talent_grid? as usize)?;
            let rep = it.reported.as_ref()?;
            let n = (0..grid.nodes.len()).find(|&n| {
                grid.nodes[n].set.is_some() && !rep.nodes[n].0
                    && (0..grid.nodes.len()).any(|o| o != n && grid.nodes[o].set == grid.nodes[n].set && rep.nodes[o].0)
            })?;
            Some((it.clone(), n))
        }).expect("an item with a node to swap to");
        crate::account::replace(&crate::account::current(), account).unwrap();
        let request = |id: u16, node: usize| {
            let mut w = BitWriter::default();
            w.bits(id as u64, 16);
            encode(&mut w, &schema().messages[&format!("{id:#x}")].req, &Value::Struct(vec![Some(Value::Int(item.id)), Some(Value::Int(node as i64))]));
            w.bit(false);
            let req = parse_request(&w.finish());
            assert!(respond(&req).is_some());
        };
        let stored = || crate::account::with(|a| a.characters[0].items.iter().find(|i| i.id == item.id).unwrap().clone());
        let bytes = |it: &crate::account::Item| {
            let row = crate::gear::by_hash(it.hash).unwrap();
            crate::gear::instance_of(row, &crate::gear::grids()[row.talent_grid.unwrap() as usize], it.reported.as_ref().unwrap()).unwrap()
        };
        let (before, rolls) = bytes(&item);
        let _ = take_profile_dirty();
        request(0x322, node);
        assert!(take_profile_dirty());
        let swapped = stored();
        let (after, kept) = bytes(&swapped);
        assert_eq!(kept, rolls);
        assert!(before[node] == 0 && after[node] != 0);
        let other = (0..36).find(|&o| o != node && before[o] != 0 && after[o] == 0).expect("the other node goes off");
        assert_eq!((0..36).filter(|&i| before[i] != after[i]).count(), 2);
        // a second swap to the same node, and an activation of it, are refused and change nothing
        request(0x322, node);
        request(0x321, node);
        assert!(!take_profile_dirty());
        assert_eq!(stored().reported, swapped.reported);
        // swapping back gives the item as imported, with its rolls fixed
        request(0x322, other);
        let back = stored();
        assert_eq!(bytes(&back), (before, rolls));
        assert_eq!(back.reported.as_ref().unwrap().nodes, item.reported.as_ref().unwrap().nodes);
        assert_eq!(back.reported.as_ref().unwrap().rolls, Some(rolls));
        let sorted = |it: &crate::account::Item| {
            let mut p = it.reported.as_ref().unwrap().perks.clone();
            p.sort();
            p
        };
        assert_eq!(sorted(&back), sorted(&item));
        // a swap's perks: of the saved account's items, a swap that turns perks off and on
        // gives the new variant's perks in place of the old one's
        let (mut changed, mut checked) = (0, 0);
        for it in crate::account::with(|a| a.characters.iter().flat_map(|c| c.items.clone()).collect::<Vec<_>>()) {
            let row = crate::gear::by_hash(it.hash).unwrap();
            let Some(grid) = row.talent_grid.and_then(|g| crate::gear::grids().get(g as usize)) else { continue };
            for n in 0..grid.nodes.len() {
                let mut swapped = it.clone();
                if crate::gear::grid_request(&mut swapped, 0x322, n).is_err() {
                    continue;
                }
                checked += 1;
                let (_, rolls) = bytes(&it);
                let inst = |i: &crate::account::Item| crate::item_stats::Instance { item: row, grid: Some(grid), level: 0, quality: 0, nodes: bytes(i).0, rolls };
                let rows = |i: &crate::account::Item| crate::item_stats::variant_perks(&inst(i));
                let (old, new) = (rows(&it), rows(&swapped));
                let hashes = |rs: &[u16]| rs.iter().map(|&r| crate::gear::perk_hash(r).unwrap()).filter(|&h| crate::gear::perk_index(h).is_some()).collect::<Vec<_>>();
                let has = |i: &crate::account::Item, h: u32| i.reported.as_ref().unwrap().perks.iter().any(|p| p.0 == h);
                for h in hashes(&new).into_iter().filter(|h| !hashes(&old).contains(h)) {
                    assert!(has(&swapped, h), "item {} node {n}: perk {h} of the new variant", it.id);
                }
                for h in hashes(&old).into_iter().filter(|h| !hashes(&new).contains(h)) {
                    assert!(!has(&swapped, h), "item {} node {n}: perk {h} of the old variant", it.id);
                }
                changed += (hashes(&old) != hashes(&new)) as i32;
            }
        }
        assert!(checked > 40 && changed > 10, "{checked} swaps, {changed} changing perks");
    }

    #[test]
    fn request_1f7_roundtrip() {
        // captured from the client: 0x1F7 with its account name and id
        let hex = "01f744314e6174697665477561726469616e000000000000000000000000000000000000000044063b76cfed0c9500";
        let bytes: Vec<u8> = (0..hex.len()).step_by(2).map(|i| u8::from_str_radix(&hex[i..i + 2], 16).unwrap()).collect();
        let req = parse_request(&bytes);
        assert_eq!(req.id, 0x1f7);
        let body = req.body.unwrap();
        assert!(show(&body).contains("D1NativeGuardian"), "{}", show(&body));
        let mut w = BitWriter::default();
        w.bits(0x1f7, 16);
        encode(&mut w, &schema().messages["0x1f7"].req, &body);
        w.bit(false);
        assert_eq!(w.finish(), bytes);
    }
}
