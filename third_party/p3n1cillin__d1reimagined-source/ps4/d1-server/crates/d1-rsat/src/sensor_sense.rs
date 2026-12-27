// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//! Native RSAT decoder for build 56578's raw udt 6 `sensor_sense_update`.
//!
//! Same framing as `d1_oracle::sensor_sense` (traced from 56578 sender `0x299CB0` -> `0x2D0500`
//! -> writer `0x2D0640`), with every embedded object (name reference `0x808004B1` and every
//! replicated B body) decoded through [`crate::Decoder`] instead of Unicorn.
//!
//! Because `d1-rsat` loads every anchored descriptor from the owned eboot rather than a fixed
//! allowlist of kind-`0x22` typed values, prop state updates (`0x80800387` -> `0x80804117` ->
//! `0x80804153`) carrying any eboot-resident command descriptor decode natively, without the
//! oracle's typed-value allowlist.

use std::collections::HashMap;

use crate::bits::BitReader;
use crate::decode::{Decoded, Decoder};
use crate::error::{Result, RsatError};
use crate::schema::Schemas;
use crate::sensor::TAG_NAME_REF;

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct SenseName {
    pub group: u32,
    pub kind: u8,
    pub index: i16,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SenseEntry {
    pub name: SenseName,
    pub tag: u32,
    pub revision: u32,
    pub body_bits: u32,
    pub reused_observation: bool,
    pub changed_offsets: Vec<usize>,
    pub image: Vec<u8>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct SenseFrame {
    pub initial_flag: bool,
    pub generation: u8,
    pub padding_bits: usize,
    pub entries: Vec<SenseEntry>,
}

/// Per-generation observed overlay cache. Kept separate so callers with a custom [`SenseCodec`]
/// (such as a hybrid native + oracle fallback decoder) share the exact same transactional framing.
#[derive(Clone, Default, Debug)]
pub struct Observations {
    generation: Option<u8>,
    images: HashMap<SenseName, Vec<u8>>,
}

/// Codec operations used by [`decode_frame_with`].
pub trait SenseCodec {
    fn name(&mut self, payload: &[u8]) -> Result<Decoded>;
    fn size(&mut self, tag: u32) -> Result<usize>;
    fn body(&mut self, tag: u32, payload: &[u8], seed: &[u8]) -> Result<Decoded>;
}

/// Native [`SenseCodec`] backed purely by [`Schemas`] and [`Decoder`].
pub struct NativeSenseCodec<'a> {
    schemas: &'a Schemas,
}

impl<'a> NativeSenseCodec<'a> {
    pub fn new(schemas: &'a Schemas) -> Self {
        Self { schemas }
    }
}

impl SenseCodec for NativeSenseCodec<'_> {
    fn name(&mut self, payload: &[u8]) -> Result<Decoded> {
        Decoder::new(self.schemas).decode(TAG_NAME_REF, payload)
    }

    fn size(&mut self, tag: u32) -> Result<usize> {
        Ok(self.schemas.get(tag)?.struct_size as usize)
    }

    fn body(&mut self, tag: u32, payload: &[u8], seed: &[u8]) -> Result<Decoded> {
        Decoder::new(self.schemas).decode_replicated(tag, payload, seed)
    }
}

/// One ordered capture from one connection, decoded natively without Unicorn.
pub struct SenseDecoder<'a> {
    schemas: HashMap<u8, u32>,
    codec: NativeSenseCodec<'a>,
    observations: Observations,
}

impl<'a> SenseDecoder<'a> {
    pub fn new(rsat: &'a Schemas, schemas: HashMap<u8, u32>) -> Result<Self> {
        if rsat.cells.name != "later-56578" {
            return Err(RsatError::Build(
                "udt 6 framing is measured only for later-56578".into(),
            ));
        }
        if schemas.is_empty() {
            return Err(RsatError::Frame(
                "supply native-observed kind:B-tag mappings".into(),
            ));
        }
        rsat.check_decode(TAG_NAME_REF)?;
        for &tag in schemas.values() {
            rsat.check_decode(tag)?;
        }
        Ok(Self {
            schemas,
            codec: NativeSenseCodec::new(rsat),
            observations: Observations::default(),
        })
    }

    /// Decode transactionally. A bad packet does not commit any of its overlays.
    pub fn decode(&mut self, payload: &[u8]) -> Result<SenseFrame> {
        decode_frame_with(payload, &self.schemas, &mut self.codec, &mut self.observations)
    }
}

fn require(r: &BitReader<'_>, count: u64) -> Result<()> {
    if count > r.bit_len().saturating_sub(r.bit_pos()) {
        return Err(RsatError::Frame(format!(
            "truncated udt 6 at bit {}: need {count} bits",
            r.bit_pos()
        )));
    }
    Ok(())
}

fn read_u64(r: &mut BitReader<'_>, count: u32) -> Result<u64> {
    require(r, u64::from(count))?;
    r.read(count).ok_or_else(|| {
        RsatError::Frame(format!(
            "truncated udt 6 at bit {}: need {count} bits",
            r.bit_pos()
        ))
    })
}

/// Byte-align the remaining bits from `r.bit_pos()` so both native and oracle decoders see a
/// 0-offset payload, matching `d1_oracle::sensor_sense::Bits::remainder`.
fn remainder(bytes: &[u8], pos: usize) -> Vec<u8> {
    let count = bytes.len() * 8 - pos;
    let mut output = vec![0u8; count.div_ceil(8)];
    for bit in 0..count {
        let source = pos + bit;
        output[bit / 8] |= ((bytes[source / 8] >> (7 - source % 8)) & 1) << (7 - bit % 8);
    }
    output
}

/// Say which entry a codec failure belongs to, as `d1_oracle::sensor_sense` does: a bare codec
/// error names a tag but not the entry (kind, B tag, bit position) whose body it could not walk.
/// The variant is kept, so [`RsatError::is_unsupported`] still tells a static refusal apart.
fn with_entry_context(e: RsatError, name: SenseName, tag: u32, bit: u64) -> RsatError {
    let ctx = format!(
        "udt 6 entry {:#x}/{}/{} (kind {:#x}, B tag {tag:#010x}, body at bit {bit})",
        name.group, name.kind, name.index, name.kind
    );
    match e {
        RsatError::Unsupported { tag, field, what } => {
            RsatError::Unsupported { tag, field, what: format!("{ctx}: {what}") }
        }
        RsatError::Runtime { tag, what } => RsatError::Runtime { tag, what: format!("{ctx}: {what}") },
        RsatError::Wire { tag, what } => RsatError::Wire { tag, what: format!("{ctx}: {what}") },
        other => RsatError::Frame(format!("{ctx}: {other}")),
    }
}

/// Decode one udt 6 frame transactionally with a caller-provided [`SenseCodec`].
pub fn decode_frame_with<C: SenseCodec>(
    payload: &[u8],
    schemas: &HashMap<u8, u32>,
    codec: &mut C,
    observations: &mut Observations,
) -> Result<SenseFrame> {
    let mut r = BitReader::new(payload);
    let initial_flag = read_u64(&mut r, 1)? != 0;
    let generation = read_u64(&mut r, 8)? as u8;
    if read_u64(&mut r, 1)? != 0 {
        return Err(RsatError::Frame("udt 6 reserved bit 9 is nonzero".into()));
    }
    let mut pending = if observations.generation == Some(generation) {
        observations.clone()
    } else {
        Observations {
            generation: Some(generation),
            images: HashMap::new(),
        }
    };
    let mut entries = Vec::new();
    while read_u64(&mut r, 1)? != 0 {
        require(&r, 55)?;
        let name = codec.name(&remainder(payload, r.bit_pos() as usize))?;
        if name.bits != 55 || name.object.len() < 8 {
            return Err(RsatError::Frame(
                "udt 6 name did not decode to the measured 55-bit reference".into(),
            ));
        }
        r = BitReader::at(payload, r.bit_pos() + name.bits);
        let name = SenseName {
            group: u32::from_le_bytes(name.object[..4].try_into().unwrap()),
            kind: name.object[4],
            index: i16::from_le_bytes(name.object[6..8].try_into().unwrap()),
        };
        let tag = *schemas.get(&name.kind).ok_or_else(|| {
            RsatError::Frame(format!(
                "no native-observed B tag for kind {:#x} ({:#x}/{})",
                name.kind, name.group, name.index
            ))
        })?;
        let at = r.bit_pos();
        let context = |e: RsatError| with_entry_context(e, name, tag, at);
        let size = codec.size(tag).map_err(context)?;
        let reused_observation = pending.images.contains_key(&name);
        let seed = pending
            .images
            .get(&name)
            .cloned()
            .unwrap_or_else(|| d1_eboot::descriptors::first_image(tag, size));
        let decoded = codec
            .body(tag, &remainder(payload, r.bit_pos() as usize), &seed)
            .map_err(context)?;
        if decoded.bits == 0 || decoded.object.len() != size {
            return Err(RsatError::Frame(
                "invalid udt 6 replicated body shape".into(),
            ));
        }
        require(&r, decoded.bits)?;
        r = BitReader::at(payload, r.bit_pos() + decoded.bits);
        let revision = read_u64(&mut r, 32)? as u32;
        let changed_offsets = seed
            .iter()
            .zip(&decoded.object)
            .enumerate()
            .filter_map(|(offset, (before, after))| (before != after).then_some(offset))
            .collect();
        pending.images.insert(name, decoded.object.clone());
        entries.push(SenseEntry {
            name,
            tag,
            revision,
            body_bits: decoded.bits as u32,
            reused_observation,
            changed_offsets,
            image: decoded.object,
        });
    }
    let padding_bits = (r.bit_len() - r.bit_pos()) as usize;
    if padding_bits >= 8 || (padding_bits > 0 && read_u64(&mut r, padding_bits as u32)? != 0) {
        return Err(RsatError::Frame(
            "udt 6 has extra bytes or nonzero trailing padding".into(),
        ));
    }
    *observations = pending;
    Ok(SenseFrame {
        initial_flag,
        generation,
        padding_bits,
        entries,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::bits::BitWriter;
    use crate::encode::Encoder;

    fn mission_schemas() -> HashMap<u8, u32> {
        HashMap::from([
            (1, 0x8080_0357),
            (2, 0x8080_05D9),
            (3, 0x8080_0830),
            (4, 0x8080_0387),
            (0x0C, 0x8080_2C30),
            (0x1A, 0x8080_048A),
            (0x1C, 0x8080_05C3),
            (0x1D, 0x8080_2B18),
        ])
    }

    #[test]
    fn all_mission_sense_schemas_are_covered_natively() {
        if !crate::test_inputs::selected_eboot() {
            return;
        }
        let s = crate::schemas().unwrap();
        let dec = SenseDecoder::new(s, mission_schemas()).unwrap();
        assert_eq!(dec.schemas.len(), 8);
    }

    #[test]
    fn prop_typed_value_outside_oracle_allowlist_decodes_natively() {
        if !crate::test_inputs::selected_eboot() {
            return;
        }
        let s = crate::schemas().unwrap();
        let enc = Encoder::new(s);
        // 0x80800387 is kind-4 prop B state: +0x20 command block (0x80804117) -> count @ +0x20,
        // array 0x80804153 @ +0x30 (3 x 64 B kind-0x22 typed values).
        // 0x80800842 is a test target from one observation, not a constant: a descriptor outside
        // d1_oracle::sensor::TYPED_VALUE_TYPES, used only to show that a body naming such a type
        // decodes natively. Nothing here ties it to a particular in-game fault.
        let prop_tag = 0x8080_0387u32;
        let cmd_tag = 0x8080_0842u32;
        assert!(s.check_decode(cmd_tag).is_ok());
        let mut prop = vec![0u8; s.get(prop_tag).unwrap().struct_size as usize];
        prop[0x20..0x24].copy_from_slice(&1u32.to_le_bytes()); // 1 command
        prop[0x30..0x34].copy_from_slice(&cmd_tag.to_le_bytes()); // kind 0x22 handle
        let encoded_body = enc.encode_replicated(prop_tag, &prop).unwrap();
        let mut name_img = [0u8; 8];
        name_img[0..4].copy_from_slice(&0x062D_D95Du32.to_le_bytes());
        name_img[4] = 4;
        name_img[6..8].copy_from_slice(&5i16.to_le_bytes());
        let encoded_name = enc.encode(TAG_NAME_REF, &name_img).unwrap();

        let mut w = BitWriter::new();
        w.write_bit(false); // initial_flag
        w.write(3, 8); // generation
        w.write_bit(false); // reserved bit 9
        w.write_bit(true); // has_entry
        w.append(&encoded_name.payload, encoded_name.bits);
        w.append(&encoded_body.payload, encoded_body.bits);
        w.write(42, 32); // revision
        w.write_bit(false); // end entries
        let (_, payload) = w.finish();

        let mut dec = SenseDecoder::new(s, mission_schemas()).unwrap();
        let frame = dec.decode(&payload).unwrap();
        assert_eq!(frame.generation, 3);
        assert_eq!(frame.entries.len(), 1);
        let e = &frame.entries[0];
        assert_eq!(e.name, SenseName { group: 0x062D_D95D, kind: 4, index: 5 });
        assert_eq!(e.tag, prop_tag);
        assert_eq!(e.revision, 42);
        assert_eq!(u32::from_le_bytes(e.image[0x20..0x24].try_into().unwrap()), 1);
        assert_eq!(u32::from_le_bytes(e.image[0x30..0x34].try_into().unwrap()), cmd_tag);
    }

    /// A codec that refuses every body, to see what the frame decoder says about it.
    struct Refusing(RsatError);
    impl SenseCodec for Refusing {
        fn name(&mut self, _: &[u8]) -> Result<Decoded> {
            Ok(Decoded { tag: TAG_NAME_REF, bits: 55, object: vec![0, 0, 0, 0, 4, 0, 5, 0] })
        }
        fn size(&mut self, _: u32) -> Result<usize> {
            Ok(8)
        }
        fn body(&mut self, _: u32, _: &[u8], _: &[u8]) -> Result<Decoded> {
            Err(match &self.0 {
                RsatError::Unsupported { tag, field, what } => {
                    RsatError::Unsupported { tag: *tag, field: *field, what: what.clone() }
                }
                _ => RsatError::Runtime { tag: 1, what: "boom".into() },
            })
        }
    }

    #[test]
    fn codec_failures_name_the_entry_and_keep_their_kind() {
        // initial, generation 3, reserved 0, has_entry, 55 name bits, then the body is refused.
        let mut w = BitWriter::new();
        w.write_bit(false);
        w.write(3, 8);
        w.write_bit(false);
        w.write_bit(true);
        w.write(0, 32);
        w.write(0, 23);
        w.write(0, 16);
        let (_, payload) = w.finish();
        let schemas = HashMap::from([(4u8, 0x8080_0387u32)]);
        for (inner, unsupported) in [
            (RsatError::Unsupported { tag: 9, field: 2, what: "thing".into() }, true),
            (RsatError::Runtime { tag: 1, what: "boom".into() }, false),
        ] {
            let e = decode_frame_with(&payload, &schemas, &mut Refusing(inner), &mut Observations::default())
                .unwrap_err();
            assert_eq!(e.is_unsupported(), unsupported);
            let text = e.to_string();
            assert!(text.contains("udt 6 entry 0x0/4/5 (kind 0x4, B tag 0x80800387, body at bit 66)"), "{text}");
        }
    }
}
