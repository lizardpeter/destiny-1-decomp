//! Character appearance: Bungie.net's customization values to the client's creation request.
//!
//! The client names a race, gender and class by their position in three hash lists of the
//! investment definitions (root +0xd8, +0xc8, +0xb8), and an appearance (0x8080181A) by indices:
//! a face (position in the hash list at root +0x488; races are 0 Human, 1 Awoken, 2 Exo, as the
//! character screen names them), three option numbers (hair, feature,
//! decal) and colours (positions in the hash list at root +0x4b8). Bungie.net's character data
//! gives the same choices as the hashes those lists hold.
//!
//! Which values a race and gender can take is the customization option table (root +0xf8):
//! 6 rows of 0xC8 bytes {i8 race, i8 gender, 10 arrays from +8}: faces (i16), hair, feature and
//! decal option numbers (i8), skin, lip and eye colours (i16), hair colours and feature colours
//! (3 x i16 each, -1 unused) and decal colours (i16). The appearance's members follow that order.
//!
//! Evidence for the mapping: a request made on the creation screens (the test in this file) has
//! every member inside its array of the request's race and gender row, and the three characters
//! of analysis/research/bungie-accounts/d1-Dattowatto (bungie.rs test) have every Bungie.net hash
//! inside the array of the same name. Bungie.net's hair colour is the first of a hair colour
//! triple. Inferred, not traced: the feature colour triple is the one at the hair colour's
//! position (the creation screens offer no feature colour; in the screen-made request both are
//! position 1, and Bungie.net reports the feature colour as the empty hash, which is the triple's
//! first element -1). Bungie.net's `wearHelmet` is not mapped: the appearance's last member is
//! written 0, as the creation screens sent it.

use crate::invest::Value;
use crate::progression::{i16_at, tag, tag_array, u32_at};

const ROOT_CLASSES: u32 = 0xb8;
const ROOT_GENDERS: u32 = 0xc8;
const ROOT_RACES: u32 = 0xd8;
const ROOT_OPTIONS: u32 = 0xf8;
const ROOT_FACES: u32 = 0x488;
const ROOT_COLOURS: u32 = 0x4b8;

/// Hash of the empty string (FNV-1 offset basis): Bungie.net's "none".
pub const NO_HASH: u32 = 0x811c_9dc5;

/// The hashes of a hash list tag (its array at +8).
fn hashes(root_offset: u32) -> Vec<u32> {
    let b = tag(root_offset);
    let (n, s) = tag_array(b, 8);
    (0..n.max(0) as usize).map(|i| u32_at(b, s + 4 * i)).collect()
}

fn position(root_offset: u32, hash: u32, what: &str) -> Result<i64, String> {
    hashes(root_offset).iter().position(|&h| h == hash).map(|i| i as i64).ok_or(format!("{what} {hash} is not in the client's list"))
}

/// The values one race and gender can take (a row of the customization option table).
#[derive(Debug, Clone, PartialEq)]
pub struct Options {
    pub faces: Vec<i16>,
    pub hair: Vec<i8>,
    pub feature: Vec<i8>,
    pub decal: Vec<i8>,
    pub skin: Vec<i16>,
    pub lip: Vec<i16>,
    pub eye: Vec<i16>,
    pub hair_colours: Vec<[i16; 3]>,
    pub feature_colours: Vec<[i16; 3]>,
    pub decal_colours: Vec<i16>,
}

pub fn options(race: i64, gender: i64) -> Option<Options> {
    let b = tag(ROOT_OPTIONS);
    let (n, s) = tag_array(b, 8);
    let row = (0..n.max(0) as usize).map(|i| s + 0xC8 * i).find(|&r| (b[r] as i8 as i64, b[r + 1] as i8 as i64) == (race, gender))?;
    let bytes = |k: usize| {
        let (n, s) = tag_array(b, row + 8 + 16 * k);
        (0..n.max(0) as usize).map(|i| b[s + i] as i8).collect::<Vec<i8>>()
    };
    let shorts = |k: usize| {
        let (n, s) = tag_array(b, row + 8 + 16 * k);
        (0..n.max(0) as usize).map(|i| i16_at(b, s + 2 * i)).collect::<Vec<i16>>()
    };
    let triples = |k: usize| {
        let (n, s) = tag_array(b, row + 8 + 16 * k);
        (0..n.max(0) as usize).map(|i| [i16_at(b, s + 6 * i), i16_at(b, s + 6 * i + 2), i16_at(b, s + 6 * i + 4)]).collect::<Vec<[i16; 3]>>()
    };
    Some(Options {
        faces: shorts(0),
        hair: bytes(1),
        feature: bytes(2),
        decal: bytes(3),
        skin: shorts(4),
        lip: shorts(5),
        eye: shorts(6),
        hair_colours: triples(7),
        feature_colours: triples(8),
        decal_colours: shorts(9),
    })
}

/// A character's look as Bungie.net gives it (characterBase.customization).
#[derive(Debug, Clone, PartialEq)]
pub struct Look {
    pub personality: u32,
    pub face: u32,
    pub skin_colour: u32,
    pub lip_colour: u32,
    pub eye_colour: u32,
    pub hair_colour: u32,
    pub feature_colour: u32,
    pub decal_colour: u32,
    pub hair_index: i64,
    pub feature_index: i64,
    pub decal_index: i64,
}

/// The name block of a creation request (17 bytes): the creation screens send "Guardian".
const NAME: &[u8] = b"Guardian";

/// The creation request (0x80801860) of a character with these race, gender and class hashes and
/// this look. Fails when a value is not one the client offers that race and gender.
pub fn creation_request(race_hash: u32, gender_hash: u32, class_hash: u32, look: &Look) -> Result<Value, String> {
    use Value::*;
    let race = position(ROOT_RACES, race_hash, "race")?;
    let gender = position(ROOT_GENDERS, gender_hash, "gender")?;
    let class = position(ROOT_CLASSES, class_hash, "class")?;
    let o = options(race, gender).ok_or(format!("no customization options for race {race} gender {gender}"))?;
    let one_of = |list: &[i16], root: u32, hash: u32, what: &str| -> Result<i64, String> {
        let i = position(root, hash, what)?;
        list.contains(&(i as i16)).then_some(i).ok_or(format!("{what} {hash} (index {i}) is not offered to race {race} gender {gender}"))
    };
    let option = |list: &[i8], v: i64, what: &str| -> Result<i64, String> {
        list.contains(&(v as i8)).then_some(v).ok_or(format!("{what} {v} is not offered to race {race} gender {gender}"))
    };
    let face = one_of(&o.faces, ROOT_FACES, look.face, "face")?;
    let skin = one_of(&o.skin, ROOT_COLOURS, look.skin_colour, "skin colour")?;
    let lip = one_of(&o.lip, ROOT_COLOURS, look.lip_colour, "lip colour")?;
    let eye = one_of(&o.eye, ROOT_COLOURS, look.eye_colour, "eye colour")?;
    let decal_colour = one_of(&o.decal_colours, ROOT_COLOURS, look.decal_colour, "decal colour")?;
    let hair = position(ROOT_COLOURS, look.hair_colour, "hair colour")?;
    let at = o.hair_colours.iter().position(|t| t[0] as i64 == hair).ok_or(format!("hair colour {} is not offered to race {race} gender {gender}", look.hair_colour))?;
    let feature = o.feature_colours.get(at).copied().unwrap_or([-1; 3]);
    let colours = hashes(ROOT_COLOURS);
    let first = if feature[0] < 0 { NO_HASH } else { colours[feature[0] as usize] };
    if first != look.feature_colour {
        return Err(format!("feature colour {} does not match the hair colour's position {at}", look.feature_colour));
    }
    let triple = |t: [i16; 3]| Array(t.iter().map(|&v| Some(Int(v as i64))).collect());
    let appearance = Struct(vec![
        Some(Int(face)),
        Some(Int(option(&o.hair, look.hair_index, "hair")?)),
        Some(Int(option(&o.feature, look.feature_index, "feature")?)),
        Some(Int(option(&o.decal, look.decal_index, "decal")?)),
        Some(Int(skin)),
        Some(Int(lip)),
        Some(Int(eye)),
        Some(triple(o.hair_colours[at])),
        Some(triple(feature)),
        Some(Int(decal_colour)),
        Some(Int(look.personality as i64)),
        Some(Int(0)),
    ]);
    let mut name: Vec<Option<Value>> = NAME.iter().map(|&c| Some(Int(c as i64))).collect();
    name.resize(17, Some(Int(0)));
    Ok(Struct(vec![Some(Struct(vec![Some(Int(race)), Some(Int(gender)), Some(Int(class))])), Some(appearance), Some(Struct(vec![Some(Array(name))]))]))
}

/// The first value of every option a race and gender has: what `d1-backend new-character` gives a
/// character made without the creation screens.
pub fn first_look(race: i64, gender: i64) -> Option<Look> {
    let o = options(race, gender)?;
    let colours = hashes(ROOT_COLOURS);
    let faces = hashes(ROOT_FACES);
    let colour = |i: i16| if i < 0 { NO_HASH } else { colours[i as usize] };
    Some(Look {
        personality: NO_HASH,
        face: faces[*o.faces.first()? as usize],
        skin_colour: colour(*o.skin.first()?),
        lip_colour: colour(*o.lip.first()?),
        eye_colour: colour(*o.eye.first()?),
        hair_colour: colour(o.hair_colours.first()?[0]),
        feature_colour: o.feature_colours.first().map_or(NO_HASH, |t| colour(t[0])),
        decal_colour: colour(*o.decal_colours.first()?),
        hair_index: *o.hair.first()? as i64,
        feature_index: *o.feature.first()? as i64,
        decal_index: *o.decal.first()? as i64,
    })
}

/// The race, gender and class hashes at these positions of the client's lists.
pub fn hashes_of(race: i64, gender: i64, class: i64) -> Option<(u32, u32, u32)> {
    let at = |root: u32, i: i64| usize::try_from(i).ok().and_then(|i| hashes(root).get(i).copied());
    Some((at(ROOT_RACES, race)?, at(ROOT_GENDERS, gender)?, at(ROOT_CLASSES, class)?))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::invest::{encode, BitWriter, TYPE_CREATE_REQUEST};

    /// A request made on the creation screens: race 1 (Awoken), gender 0 (male), class 1 (Hunter).
    pub const SCREEN_MADE: &str = "c0e0303045b0301030e250e490ce10ea70ea90eaafffeffff0e6d0def02393b8ae3faf0f97274f0f74040404040404040400";

    fn hex_of(v: &Value) -> String {
        let mut w = BitWriter::default();
        encode(&mut w, TYPE_CREATE_REQUEST, v);
        w.finish().iter().map(|x| format!("{x:02x}")).collect()
    }

    #[test]
    fn option_table() {
        let o = options(1, 0).expect("awoken male");
        assert_eq!(o.faces, vec![556, 557, 558, 559, 560, 561, 562]);
        assert_eq!((o.hair.len(), o.feature.len(), o.decal.len()), (15, 1, 9));
        assert_eq!((o.skin.len(), o.lip.len(), o.eye.len(), o.decal_colours.len()), (9, 18, 9, 27));
        assert_eq!((o.hair_colours[1], o.feature_colours[1]), ([1875, 1876, 1877], [-1, -1, 1846]));
        // Exos (race 2) have no feature colours
        let h = options(2, 0).expect("exo male");
        assert_eq!((h.skin.len(), h.lip.len(), h.feature_colours.len(), h.hair_colours[0]), (27, 9, 0, [2124, -1, -1]));
        assert!(options(3, 0).is_none());
    }

    /// The hashes of the screen-made request's values give that request back, bit for bit.
    #[test]
    fn screen_made_request_from_hashes() {
        let (faces, colours) = (hashes(ROOT_FACES), hashes(ROOT_COLOURS));
        let (race, gender, class) = hashes_of(1, 0, 1).unwrap();
        let mut look = Look {
            personality: NO_HASH,
            face: faces[557],
            skin_colour: colours[1810],
            lip_colour: colours[1828],
            eye_colour: colours[1648],
            hair_colour: colours[1875],
            feature_colour: NO_HASH,
            decal_colour: colours[1783],
            hair_index: 1,
            feature_index: 0,
            decal_index: 1,
        };
        assert_eq!(hex_of(&creation_request(race, gender, class, &look).unwrap()), SCREEN_MADE);
        // a value of another race is refused
        look.skin_colour = colours[2079];
        assert!(creation_request(race, gender, class, &look).unwrap_err().contains("skin colour"));
        // every race and gender has a first look, and it is one the builder accepts
        for r in 0..3 {
            for g in 0..2 {
                let (rh, gh, ch) = hashes_of(r, g, 0).unwrap();
                creation_request(rh, gh, ch, &first_look(r, g).unwrap()).unwrap();
            }
        }
    }
}
