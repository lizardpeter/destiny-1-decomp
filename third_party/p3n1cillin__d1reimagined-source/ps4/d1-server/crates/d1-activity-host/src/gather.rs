// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//! What a chest or a material node in the open world pays (`D1_AH_GATHER_REWARDS`, #1321).
//!
//! The client opens them by itself and reports each one opened as an incident chain (udt 18):
//! `gather_material` and one incident that says what was opened. The live host answered with stacks pushed into the
//! inventory 0.2 to 0.5 s later (live captures of the older build, 122 reports; incidents by name hash).

use crate::open_world::Destination;

/// `gather_material` (0x7a0fd954).
const GATHER_MATERIAL: u32 = 1851;
/// Opened with Glimmer and material in the captures (Moon and Cosmodrome 0x7c4067d2, Venus 0x9c385120 and 0xe0b355e5, Mars
/// 0xa618ca58), and the one 56578 clients report for a gold chest in the Cosmodrome (0xcb7fe037, not in the captures).
const CHESTS: [u32; 5] = [1879, 2402, 3451, 2545, 3123];
/// The tutorial's weapon cache is paid on its own way (F49).
const TUTORIAL_CACHE: u32 = 1131;
/// Paid material and no Glimmer in the captures (Venus, Moon, Mars, Cosmodrome).
const NODES: [u32; 4] = [433, 1432, 2280, 3418];

pub const GLIMMER: u32 = 3_159_615_086;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Opened {
    Chest,
    Node,
}

pub fn knob() -> bool {
    std::env::var("D1_AH_GATHER_REWARDS").is_ok_and(|v| v.trim() == "1")
}

/// Whether the chain says that something was opened, and not the tutorial's cache.
pub fn gathers(types: &[u32]) -> bool {
    types.contains(&GATHER_MATERIAL) && !types.contains(&TUTORIAL_CACHE)
}

/// What the chain says was opened; `Err` with the incidents for a `gather_material` whose second incident is not known.
pub fn opened(types: &[u32]) -> Option<Result<Opened, &[u32]>> {
    let has = |set: &[u32]| types.iter().any(|t| set.contains(t));
    if !gathers(types) {
        return None;
    }
    Some(match (has(&CHESTS), has(&NODES)) {
        (true, _) => Ok(Opened::Chest),
        (_, true) => Ok(Opened::Node),
        _ => Err(types),
    })
}

/// The report's length in bytes up to the end of the place.
const BODY_MIN: u32 = 70;
/// Places paid for between two joins at most: they come from the player's client, and nobody opens this many in one visit.
/// A client that joins again starts over, so in the end the wallet's and the stacks' own caps bound it.
pub const PLACES_MAX: usize = 256;

/// Who opened it (the player key at body bit 225) and where it stands: three floats, kept as bits, at body bits 460, 492
/// and 524. In all 119 captured reports, raids with six players among them, the opener is the player whose client sent it.
pub fn report(image: &[u8]) -> Option<([u8; 8], [u32; 3])> {
    if u32::from_le_bytes(image.get(0xD4..0xD8)?.try_into().ok()?) < BODY_MIN {
        return None;
    }
    let at = |bit| crate::state::body_bits(image, bit, 32).map(|v| v as u32);
    let place = [at(460)?, at(492)?, at(524)?];
    let real = place.iter().all(|v| f32::from_bits(*v).abs() < 20_000.0); // no world is this wide; not true for NaN
    real.then_some((crate::state::body_bits(image, 225, 64)?.to_be_bytes(), place))
}

/// `(item, count)` stacks. A chest: 37 to 50 Glimmer (the captures' range, 29 chests on three planets) and one of the
/// destination's material, two in a quarter of them; a node: one. Which material belongs to which destination is the items'
/// own naming, seen in the captures for Venus only.
pub fn pays(opened: Opened, destination: Option<Destination>, roll: u64) -> Vec<(u32, u32)> {
    let material = material_of(destination);
    let mut out = Vec::new();
    let mut count = 1;
    if opened == Opened::Chest {
        out.push((GLIMMER, 37 + (roll % 14) as u32));
        count += u32::from((roll >> 32) % 4 == 0);
    }
    out.extend(material.map(|m| (m, count)));
    out
}

/// The planetary material of `destination`.
pub fn material_of(destination: Option<Destination>) -> Option<u32> {
    match destination {
        Some(Destination::Earth) => Some(2_882_093_969), // Spinmetal
        Some(Destination::Moon) => Some(1_797_491_610),  // Helium Filaments
        Some(Destination::Venus) => Some(2_254_123_540), // Spirit Bloom
        Some(Destination::Mars) => Some(3_242_866_270),  // Relic Iron
        Some(Destination::Dreadnaught) => Some(3_164_836_592), // Wormspore
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn chests_pay_glimmer_and_material_and_nodes_material() {
        assert_eq!(opened(&[1851, 3123]), Some(Ok(Opened::Chest)));
        assert_eq!(opened(&[1851, 3418]), Some(Ok(Opened::Node)));
        assert_eq!(opened(&[1851, 529]), Some(Err(&[1851, 529][..])));
        assert_eq!((opened(&[3123]), opened(&[1851, 1131])), (None, None));
        for roll in [0, 13, 14, u64::MAX, 1 << 32] {
            let chest = pays(Opened::Chest, Some(Destination::Earth), roll);
            assert_eq!(chest.iter().map(|s| s.0).collect::<Vec<_>>(), [GLIMMER, 2_882_093_969]);
            assert!((37..=50).contains(&chest[0].1) && (1..=2).contains(&chest[1].1), "{chest:?}");
        }
        assert_eq!(pays(Opened::Node, Some(Destination::Venus), 0), [(2_254_123_540, 1)]);
        assert_eq!(pays(Opened::Node, None, 0), []);
    }
}
