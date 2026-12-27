// SPDX-License-Identifier: GPL-2.0-or-later
//! The level geometry of a world (build 56578): baked static pieces and terrain of its bubbles, with one
//! flat colour per material.
//!
//! The chain is world manifest (80800148) -> world (8080052E) -> bubble -> placement set list ->
//! placement set, whose entries (0x90 bytes) point at a resource by a relative offset at +0x88:
//! a static map (80801AEA, parent tag at +0xC) or a terrain (80801C37, tag at +0x18). The world half is
//! the one `tools/ps4_setup/d1-worlds.mjs` walks (Blam-Network tiger, MIT).
//!
//! Source of the knowledge of the geometry tags (static map tables, static and terrain vertex layouts,
//! the terrain vertex transform): MontagueM's Charm (GPL-3.0) and, for the terrain fields, lizardpeter's
//! destiny-1 notes. No code of either is used. Offsets were checked against the 56578 packages (offline).

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::hash::{Hash, Hasher};

use crate::glb::{Geometry, Mesh, Part, Scene, Trs};

pub trait Tags {
    fn read(&mut self, tag: u32) -> Option<Vec<u8>>;
    /// The class word of an entry; for a resource header, the tag of its data.
    fn class(&self, tag: u32) -> Option<u32>;
}

impl Tags for crate::content::Content {
    fn read(&mut self, tag: u32) -> Option<Vec<u8>> {
        crate::content::Content::read(self, tag)
    }
    fn class(&self, tag: u32) -> Option<u32> {
        crate::content::Content::class(self, tag)
    }
}

const WORLD: u32 = 0x8080_052E;
pub const MANIFEST: u32 = 0x8080_0148;
const STATIC_RESOURCE: u32 = 0x8080_1AEA;
const TERRAIN_RESOURCE: u32 = 0x8080_1C37;
const STATIC_MAP: u32 = 0x8080_1B75;
const TERRAIN: u32 = 0x8080_1B2E;
/// Detail levels of a static that are the piece at full detail (Charm's "most detailed" set), and the
/// one that repeats it with fewer triangles.
const FULL_DETAIL: [u8; 5] = [0, 1, 2, 3, 10];
const LOW_DETAIL: u8 = 7;
/// A static material's word at +8: 1 = the visible pass, other values are depth-only passes.
const VISIBLE_PASS: u32 = 1;

// ─── bounds-checked reads ───────────────────────────────────────────────────────────

fn bytes<const N: usize>(d: &[u8], o: usize) -> Option<[u8; N]> {
    d.get(o..o.checked_add(N)?)?.try_into().ok()
}
fn u16at(d: &[u8], o: usize) -> Option<u16> {
    bytes(d, o).map(u16::from_le_bytes)
}
fn u32at(d: &[u8], o: usize) -> Option<u32> {
    bytes(d, o).map(u32::from_le_bytes)
}
fn i64at(d: &[u8], o: usize) -> Option<i64> {
    bytes(d, o).map(i64::from_le_bytes)
}
fn f32at(d: &[u8], o: usize) -> Option<f32> {
    bytes(d, o).map(f32::from_le_bytes)
}

/// The elements of the array block at `o` (u64 count, i64 offset from its own address to a 16-byte
/// header), as `stride`-byte records.
fn array(d: &[u8], o: usize, stride: usize) -> Option<std::slice::ChunksExact<'_, u8>> {
    let count = usize::try_from(i64at(d, o)?).ok()?;
    if count == 0 {
        return Some([].chunks_exact(stride));
    }
    let start = usize::try_from((o as i64 + 8).checked_add(i64at(d, o + 8)?)?)
        .ok()?
        .checked_add(16)?;
    let end = start.checked_add(count.checked_mul(stride)?)?;
    Some(d.get(start..end)?.chunks_exact(stride))
}

fn tags_at(d: &[u8], o: usize) -> Vec<u32> {
    array(d, o, 4)
        .map(|a| {
            a.map(|t| u32::from_le_bytes([t[0], t[1], t[2], t[3]]))
                .collect()
        })
        .unwrap_or_default()
}

// ─── the world ──────────────────────────────────────────────────────────────────────

/// The bubble tags of the static world with this hash, by bubble index.
pub fn bubbles(tags: &mut impl Tags, manifests: &[u32], world_hash: u32) -> Option<Vec<u32>> {
    for &m in manifests {
        let Some(manifest) = tags.read(m) else {
            continue;
        };
        if u32at(&manifest, 0xC) != Some(WORLD) {
            continue;
        }
        let Some(world) = u32at(&manifest, 0x10).and_then(|t| tags.read(t)) else {
            continue;
        };
        let layout = u32at(&world, 8).and_then(|t| tags.read(t));
        if layout.and_then(|l| u32at(&l, 0x10)) == Some(world_hash) {
            return Some(tags_at(&world, 0x10));
        }
    }
    None
}

#[derive(Default)]
pub struct Placed {
    /// Static map tag (80801B75) -> the areas that place it.
    pub statics: BTreeMap<u32, BTreeSet<u32>>,
    pub terrains: BTreeMap<u32, BTreeSet<u32>>,
}

/// Adds what the bubble's placement sets place to `out`, under the area `set`.
pub fn placed(tags: &mut impl Tags, bubble: u32, set: u32, out: &mut Placed) {
    let Some(bubble) = tags.read(bubble) else {
        return;
    };
    let lists = tags_at(&bubble, 8);
    for list in lists {
        let Some(list) = tags.read(list) else {
            continue;
        };
        for placement_set in tags_at(&list, 0x18) {
            let Some(d) = tags.read(placement_set) else {
                continue;
            };
            let count = i64at(&d, 8).unwrap_or(0).max(0) as usize;
            let Some(start) = i64at(&d, 16).and_then(|r| usize::try_from(16 + r + 16).ok()) else {
                continue;
            };
            for i in 0..count.min(d.len() / 0x90) {
                let at = start + i * 0x90 + 0x88;
                let Some(target) = i64at(&d, at)
                    .filter(|&r| r != 0)
                    .and_then(|r| usize::try_from(at as i64 + r).ok())
                else {
                    continue;
                };
                match target.checked_sub(4).and_then(|o| u32at(&d, o)) {
                    Some(STATIC_RESOURCE) => {
                        let map = u32at(&d, target + 0xC)
                            .and_then(|parent| tags.read(parent))
                            .and_then(|p| u32at(&p, 8))
                            .and_then(|data| tags.read(data))
                            .and_then(|m| u32at(&m, 0x30));
                        if let Some(map) = map.filter(|&m| tags.class(m) == Some(STATIC_MAP)) {
                            out.statics.entry(map).or_default().insert(set);
                        }
                    }
                    Some(TERRAIN_RESOURCE) => {
                        if let Some(t) =
                            u32at(&d, target + 0x18).filter(|&t| tags.class(t) == Some(TERRAIN))
                        {
                            out.terrains.entry(t).or_default().insert(set);
                        }
                    }
                    _ => {}
                }
            }
        }
    }
}

/// `set_<slice set>`, or `area_0` for what several areas share.
fn area(sets: &BTreeSet<u32>) -> String {
    match sets.first() {
        Some(s) if sets.len() == 1 => format!("set_{s}"),
        _ => "area_0".into(),
    }
}

// ─── geometry ───────────────────────────────────────────────────────────────────────

/// Triangle strip with restart index to a triangle list, degenerate triangles left out.
pub fn strip(indices: &[u32], restart: u32) -> Vec<u32> {
    let mut out = Vec::new();
    for run in indices.split(|&i| i == restart) {
        for (n, w) in run.windows(3).enumerate() {
            let (a, b, c) = if n % 2 == 0 {
                (w[0], w[1], w[2])
            } else {
                (w[1], w[0], w[2])
            };
            if a != b && b != c && a != c {
                out.extend([a, b, c]);
            }
        }
    }
    out
}

/// Where a static's normal is: (stream, byte offset). The strides are those of its two vertex streams.
fn normal_at(s0: usize, s1: usize, v1: &[u8]) -> Option<(usize, usize)> {
    if s0 == 28 || s0 == 32 {
        return Some((0, 12));
    }
    if s0 == 0x30 {
        return Some((0, 16));
    }
    let uv_in_first = s0 == 12;
    let offset = match s1 {
        8 | 16 => 0,
        12 => 4,
        20 => {
            if uv_in_first {
                0
            } else {
                4
            }
        }
        24 if uv_in_first => 0,
        // Two orders exist for 24 bytes: uv, colour, normal, tangent (normal w 0, tangent w ±1) and
        // uv, normal, tangent, colour.
        24 => {
            if u16at(v1, 14) == Some(0) && matches!(u16at(v1, 22), Some(0x7FFF | 0x8001)) {
                8
            } else {
                4
            }
        }
        28 => 4,
        _ => return None,
    };
    Some((1, offset))
}

fn snorm(d: &[u8], o: usize) -> Option<f32> {
    u16at(d, o).map(|v| (v as i16 as f32 / 32767.0).max(-1.0))
}

fn face_normals(positions: &[[f32; 3]], indices: &[u32]) -> Vec<[f32; 3]> {
    let mut out = vec![[0.0f32; 3]; positions.len()];
    for t in indices.chunks_exact(3) {
        let [a, b, c] = [
            positions[t[0] as usize],
            positions[t[1] as usize],
            positions[t[2] as usize],
        ];
        let (u, v): ([f32; 3], [f32; 3]) = (
            std::array::from_fn(|k| b[k] - a[k]),
            std::array::from_fn(|k| c[k] - a[k]),
        );
        let n = [
            u[1] * v[2] - u[2] * v[1],
            u[2] * v[0] - u[0] * v[2],
            u[0] * v[1] - u[1] * v[0],
        ];
        for &i in t {
            for k in 0..3 {
                out[i as usize][k] += n[k];
            }
        }
    }
    for n in &mut out {
        let len = n.iter().map(|x| x * x).sum::<f32>().sqrt();
        *n = if len > 0.0 {
            std::array::from_fn(|k| n[k] / len)
        } else {
            [0.0, 0.0, 1.0]
        };
    }
    out
}

/// One vertex for each distinct position and normal: the game splits them by texture coordinates, which
/// are not kept.
fn weld(g: Geometry) -> Geometry {
    let mut at = HashMap::new();
    let mut out = Geometry::default();
    let renumbered: Vec<u32> = (0..g.positions.len())
        .map(|i| {
            let (p, n) = (g.positions[i], g.normals[i]);
            *at.entry((p.map(f32::to_bits), n.map(|x| (x * 127.0).round() as i8)))
                .or_insert_with(|| {
                    out.positions.push(p);
                    out.normals.push(n);
                    out.positions.len() as u32 - 1
                })
        })
        .collect();
    out.indices = g.indices.iter().map(|&i| renumbered[i as usize]).collect();
    out
}

/// The stream of a buffer header tag: its stride (vertex) or width flag (index) and its data.
struct Stream {
    header: Vec<u8>,
    data: Vec<u8>,
}

fn stream(tags: &mut impl Tags, tag: u32) -> Option<Stream> {
    let header = tags.read(tag)?;
    let data = tags.class(tag).and_then(|t| tags.read(t))?;
    Some(Stream { header, data })
}

fn indices(s: &Stream, offset: usize, count: usize) -> Option<(Vec<u32>, u32)> {
    let wide = *s.header.get(1)? != 0;
    let size = if wide { 4 } else { 2 };
    let range = s
        .data
        .get(offset.checked_mul(size)?..offset.checked_add(count)?.checked_mul(size)?)?;
    let out = range.chunks_exact(size).map(|c| {
        if wide {
            u32::from_le_bytes([c[0], c[1], c[2], c[3]])
        } else {
            u16::from_le_bytes([c[0], c[1]]) as u32
        }
    });
    Some((out.collect(), if wide { u32::MAX } else { u16::MAX as u32 }))
}

/// The vertices a triangle list uses, renumbered.
fn compact(triangles: &[u32]) -> (Vec<u32>, Vec<usize>) {
    let mut at = HashMap::new();
    let mut used = Vec::new();
    let list = triangles
        .iter()
        .map(|&i| {
            *at.entry(i).or_insert_with(|| {
                used.push(i as usize);
                used.len() as u32 - 1
            })
        })
        .collect();
    (list, used)
}

#[derive(Default, serde::Serialize)]
pub struct Stats {
    pub static_maps: usize,
    pub terrains: usize,
    pub static_pieces: usize,
    pub terrain_pieces: usize,
    pub geometries: usize,
    pub triangles_drawn: usize,
    pub materials_from_texture: usize,
    pub materials_grey: usize,
    /// Texture formats of base textures that are not averaged here -> materials.
    pub grey_by_format: BTreeMap<u16, usize>,
    pub normals_from_faces: usize,
    /// Groups of parts that only come at another detail level, left out as the game's own viewer set does.
    pub groups_without_full_detail: usize,
    /// Tags or ranges that could not be read.
    pub unreadable: usize,
}

struct Builder<'a, T> {
    tags: &'a mut T,
    scene: Scene,
    stats: Stats,
    geometry: HashMap<[u32; 5], Option<usize>>,
    /// Content hash -> geometry: maps carry their own copies of shared pieces.
    content: HashMap<u64, usize>,
    colour: HashMap<[u8; 3], usize>,
    material: HashMap<(u32, bool), usize>,
    mesh: HashMap<(Vec<Part>, Vec<Part>), usize>,
    seen: HashSet<(usize, [u32; 12])>,
}

/// Many materials keep masks in their first sRGB texture (each channel means something else to the shader, which
/// takes the colour from constants): seen as purple, orange or acid green. A surface's own colour is muted, or an
/// earthy red to yellow; anything else is drawn neutral.
fn is_colour([r, g, b]: [u8; 3]) -> bool {
    let (max, min) = (u32::from(r.max(g).max(b)), u32::from(r.min(g).min(b)));
    let limit = if r >= g && g >= b { 75 } else { 35 };
    (max - min) * 100 <= max * limit
}

/// Mean colour (sRGB) of block-compressed or RGBA8 texture data. Block order does not matter for a mean,
/// so the data needs no detiling; all-zero blocks (padding) are left out.
pub fn average(data_format: u16, data: &[u8]) -> Option<[u8; 3]> {
    let mut sum = [0u64; 3];
    let mut n = 0u64;
    let rgb565 = |c: u16| {
        [
            (c >> 11) as u64 * 255 / 31,
            ((c >> 5) & 63) as u64 * 255 / 63,
            (c & 31) as u64 * 255 / 31,
        ]
    };
    let (block, colour_at) = match data_format {
        35 => (8, 0),       // BC1
        36 | 37 => (16, 8), // BC2, BC3
        10 => (4, 0),       // 8_8_8_8
        _ => return None,
    };
    for b in data
        .chunks_exact(block)
        .filter(|b| b.iter().any(|&x| x != 0))
    {
        let c = if block == 4 {
            [b[0] as u64, b[1] as u64, b[2] as u64]
        } else {
            let (a, z) = (
                rgb565(u16at(b, colour_at)?),
                rgb565(u16at(b, colour_at + 2)?),
            );
            std::array::from_fn(|k| (a[k] + z[k]) / 2)
        };
        for k in 0..3 {
            sum[k] += c[k];
        }
        n += 1;
    }
    (n > 0).then(|| std::array::from_fn(|k| (sum[k] / n) as u8))
}

// Neutral grey-browns, where a material has no colour of its own to read.
const STATIC_GREY: [u8; 3] = [116, 108, 100];
const TERRAIN_GREY: [u8; 3] = [128, 116, 100];

impl<T: Tags> Builder<'_, T> {
    /// The geometry's number, the same one for the same content.
    fn add(&mut self, g: Geometry) -> usize {
        let mut h = std::collections::hash_map::DefaultHasher::new();
        g.positions
            .iter()
            .chain(&g.normals)
            .for_each(|p| p.map(f32::to_bits).hash(&mut h));
        g.indices.hash(&mut h);
        let all = &mut self.scene.geometries;
        let next = all.len();
        let at = *self.content.entry(h.finish()).or_insert(next);
        if at != next && all[at] == g {
            return at;
        }
        all.push(g);
        next
    }

    /// The colour of a material: the mean of its first sRGB pixel-shader texture (array at +0x2B8).
    fn material(&mut self, tag: u32, terrain: bool) -> usize {
        if let Some(&c) = self.material.get(&(tag, terrain)) {
            return c;
        }
        let mut found = None;
        let textures: Vec<(u32, u32)> = self
            .tags
            .read(tag)
            .and_then(|d| {
                array(&d, 0x2B8, 8).map(|a| {
                    a.filter_map(|e| Some((u32at(e, 0)?, u32at(e, 4)?)))
                        .collect()
                })
            })
            .unwrap_or_default();
        let mut textures = textures;
        textures.sort_unstable();
        for (_, texture) in textures {
            let Some(format) = self.tags.read(texture).and_then(|h| u16at(&h, 6)) else {
                continue;
            };
            // number format 9 = sRGB: the colour textures, as opposed to normal and mask maps.
            if format >> 10 != 9 {
                continue;
            }
            let data_format = (format >> 4) & 0x3F;
            found = stream(self.tags, texture).and_then(|s| average(data_format, &s.data));
            if found.is_none() {
                *self.stats.grey_by_format.entry(data_format).or_default() += 1;
            }
            break;
        }
        let found = found.filter(|&c| is_colour(c));
        match found {
            Some(_) => self.stats.materials_from_texture += 1,
            None => self.stats.materials_grey += 1,
        }
        let rgb = found
            .unwrap_or(if terrain { TERRAIN_GREY } else { STATIC_GREY })
            .map(|c| c & 0xFC);
        let colours = &mut self.scene.colours;
        let c = *self.colour.entry(rgb).or_insert_with(|| {
            colours.push(rgb);
            colours.len() - 1
        });
        self.material.insert((tag, terrain), c);
        c
    }

    fn static_geometry(
        &mut self,
        v0: u32,
        v1: u32,
        ib: u32,
        offset: u32,
        count: u32,
    ) -> Option<usize> {
        let key = [v0, v1, ib, offset, count];
        if let Some(&g) = self.geometry.get(&key) {
            return g;
        }
        let built = self.decode_static(v0, v1, ib, offset as usize, count as usize);
        if built.is_none() {
            self.stats.unreadable += 1;
        }
        let g = built.map(|g| self.add(weld(g)));
        self.geometry.insert(key, g);
        g
    }

    fn decode_static(
        &mut self,
        v0: u32,
        v1: u32,
        ib: u32,
        offset: usize,
        count: usize,
    ) -> Option<Geometry> {
        let a = stream(self.tags, v0)?;
        let b = stream(self.tags, v1);
        let (list, _) = indices(&stream(self.tags, ib)?, offset, count)?;
        let (triangles, used) = compact(&list[..list.len() / 3 * 3]);
        let s0 = u16at(&a.header, 4)? as usize;
        if ![8, 12, 28, 32, 0x30].contains(&s0) || triangles.is_empty() {
            return None;
        }
        let mut positions = Vec::with_capacity(used.len());
        for &i in &used {
            let o = i * s0;
            let p = if s0 == 0x30 {
                [
                    f32at(&a.data, o)?,
                    f32at(&a.data, o + 4)?,
                    f32at(&a.data, o + 8)?,
                ]
            } else {
                [
                    snorm(&a.data, o)?,
                    snorm(&a.data, o + 2)?,
                    snorm(&a.data, o + 4)?,
                ]
            };
            if p.iter().any(|x| !x.is_finite()) {
                return None;
            }
            positions.push(p);
        }
        let s1 = b.as_ref().and_then(|b| u16at(&b.header, 4)).unwrap_or(0) as usize;
        let normals = normal_at(s0, s1, b.as_ref().map(|b| &b.data[..]).unwrap_or(&[])).and_then(
            |(which, at)| {
                let (data, stride) = if which == 0 {
                    (&a.data, s0)
                } else {
                    (&b.as_ref()?.data, s1)
                };
                let read = |i: &usize| -> Option<[f32; 3]> {
                    let o = i * stride + at;
                    if stride == 0x30 {
                        Some([f32at(data, o)?, f32at(data, o + 4)?, f32at(data, o + 8)?])
                    } else {
                        Some([snorm(data, o)?, snorm(data, o + 2)?, snorm(data, o + 4)?])
                    }
                };
                let out: Vec<[f32; 3]> = used.iter().map(read).collect::<Option<_>>()?;
                let unit = out
                    .iter()
                    .filter(|n| (n.iter().map(|x| x * x).sum::<f32>() - 1.0).abs() < 0.1)
                    .count();
                (unit * 10 >= out.len() * 9).then_some(out)
            },
        );
        let normals = normals.unwrap_or_else(|| {
            self.stats.normals_from_faces += 1;
            face_normals(&positions, &triangles)
        });
        Some(Geometry {
            positions,
            normals,
            indices: triangles,
        })
    }

    /// One static map (80801B75): +0x20 instance count, +0x24 transforms (64 bytes each, the first 48
    /// a row-major 3x4 matrix), static tables at +0x38, +0x50, +0x68, +0x80.
    fn static_map(&mut self, tag: u32, area: &str) -> Option<()> {
        let map = self.tags.read(tag)?;
        let transforms = self.tags.read(u32at(&map, 0x24)?)?;
        // (vertices, first transform, transforms) -> (parts at full detail, parts at low detail)
        let mut groups: BTreeMap<(u32, u16, u16), (Vec<Part>, Vec<Part>)> = BTreeMap::new();
        for field in [0x38, 0x50, 0x68, 0x80] {
            for table in tags_at(&map, field) {
                let Some(d) = self.tags.read(table) else {
                    self.stats.unreadable += 1;
                    continue;
                };
                let (Some(materials), Some(meshes), Some(infos)) = (
                    array(&d, 8, 8),
                    array(&d, 0x18, 0x18),
                    array(&d, 0x28, 0x18),
                ) else {
                    self.stats.unreadable += 1;
                    continue;
                };
                let materials: Vec<u32> = materials.filter_map(|m| u32at(m, 4)).collect();
                let meshes: Vec<&[u8]> = meshes.collect();
                let mut visible: HashMap<u32, bool> = HashMap::new();
                for info in infos {
                    let [count, material, index, first] =
                        [0, 4, 8, 10].map(|o| u16at(info, o).unwrap_or(0));
                    let (Some(&material), Some(m)) =
                        (materials.get(material as usize), meshes.get(index as usize))
                    else {
                        self.stats.unreadable += 1;
                        continue;
                    };
                    let detail = m[14];
                    if !(FULL_DETAIL.contains(&detail) || detail == LOW_DETAIL) || m[15] != 3 {
                        continue;
                    }
                    let tags = &mut self.tags;
                    if !*visible.entry(material).or_insert_with(|| {
                        tags.read(material).and_then(|d| u32at(&d, 8)) == Some(VISIBLE_PASS)
                    }) {
                        continue;
                    }
                    let word = |o| u32at(m, o).unwrap_or(0);
                    let Some(g) =
                        self.static_geometry(word(0), word(4), word(8), word(16), word(20))
                    else {
                        continue;
                    };
                    let part = (g, self.material(material, false));
                    let group = groups.entry((word(0), first, count)).or_default();
                    let parts = if detail == LOW_DETAIL {
                        &mut group.1
                    } else {
                        &mut group.0
                    };
                    if !parts.contains(&part) {
                        parts.push(part);
                    }
                }
            }
        }
        for ((_, first, count), (full, low)) in groups {
            if full.is_empty() {
                self.stats.groups_without_full_detail += 1;
                continue;
            }
            let meshes = &mut self.scene.meshes;
            let mesh = *self
                .mesh
                .entry((full.clone(), low.clone()))
                .or_insert_with(|| {
                    meshes.push(Mesh { full, low });
                    meshes.len() - 1
                });
            for i in first as usize..first as usize + count as usize {
                let Some(m) = matrix(&transforms, i * 0x40) else {
                    self.stats.unreadable += 1;
                    continue;
                };
                if self.seen.insert((mesh, m.map(f32::to_bits))) {
                    self.scene
                        .instances
                        .entry((area.to_string(), mesh))
                        .or_default()
                        .push(trs(&m));
                    self.stats.static_pieces += 1;
                }
            }
        }
        Some(())
    }

    /// One terrain (80801B2E): a vec4 offset at +0x30, position stream +0x68 (4 x i16), normal stream
    /// +0x6C (12 bytes), strip indices +0x70, parts +0x80 (12 bytes: material, u32 first index, u16
    /// count, u8 group, u8 detail; detail 0 is the full ground).
    fn terrain(&mut self, tag: u32, area: &str) -> Option<()> {
        let d = self.tags.read(tag)?;
        let offset: [f32; 4] = [
            f32at(&d, 0x30)?,
            f32at(&d, 0x34)?,
            f32at(&d, 0x38)?,
            f32at(&d, 0x3C)?,
        ];
        let v = stream(self.tags, u32at(&d, 0x68)?)?;
        let n = stream(self.tags, u32at(&d, 0x6C)?)?;
        let ib = stream(self.tags, u32at(&d, 0x70)?)?;
        if u16at(&v.header, 4)? != 8 || u16at(&n.header, 4)? != 12 {
            return None;
        }
        let mut by_material: BTreeMap<u32, Vec<u32>> = BTreeMap::new();
        for part in array(&d, 0x80, 12)? {
            if part[11] != 0 {
                continue;
            }
            let (list, restart) = indices(&ib, u32at(part, 4)? as usize, u16at(part, 8)? as usize)?;
            by_material
                .entry(u32at(part, 0)?)
                .or_default()
                .extend(strip(&list, restart));
        }
        let mut parts = Vec::new();
        for (material, list) in by_material {
            let (triangles, used) = compact(&list);
            if triangles.is_empty() {
                continue;
            }
            let mut g = Geometry {
                indices: triangles,
                ..Default::default()
            };
            for i in used {
                let r: [f32; 4] = {
                    let at = |k: usize| {
                        u16at(&v.data, i * 8 + 2 * k).map(|x| x as i16 as f32 + offset[k])
                    };
                    [at(0)?, at(1)?, at(2)?, at(3)?]
                };
                g.positions
                    .push([r[0] / 64.0, r[1] / 64.0, (r[3] * 65536.0 + r[2]) / 8192.0]);
                g.normals.push([
                    snorm(&n.data, i * 12)?,
                    snorm(&n.data, i * 12 + 2)?,
                    snorm(&n.data, i * 12 + 4)?,
                ]);
            }
            let g = self.add(weld(g));
            parts.push((g, self.material(material, true)));
        }
        if !parts.is_empty() {
            self.scene.meshes.push(Mesh {
                full: parts,
                low: Vec::new(),
            });
            let mesh = self.scene.meshes.len() - 1;
            let identity = Trs {
                t: [0.0; 3],
                r: [0.0, 0.0, 0.0, 1.0],
                s: [1.0; 3],
            };
            self.scene
                .instances
                .entry((area.to_string(), mesh))
                .or_default()
                .push(identity);
            self.stats.terrain_pieces += 1;
        }
        Some(())
    }
}

fn matrix(d: &[u8], at: usize) -> Option<[f32; 12]> {
    let mut m = [0.0; 12];
    for (k, v) in m.iter_mut().enumerate() {
        *v = f32at(d, at + 4 * k).filter(|v| v.is_finite())?;
    }
    Some(m)
}

/// A row-major 3x4 matrix (column vectors) as translation, rotation quaternion and scale.
pub fn trs(m: &[f32; 12]) -> Trs {
    let column = |j: usize| [m[j], m[4 + j], m[8 + j]];
    let mut c = [column(0), column(1), column(2)];
    let mut s: [f32; 3] =
        std::array::from_fn(|j| c[j].iter().map(|x| x * x).sum::<f32>().sqrt().max(1e-9));
    for j in 0..3 {
        c[j] = c[j].map(|x| x / s[j]);
    }
    let det = c[0][0] * (c[1][1] * c[2][2] - c[1][2] * c[2][1])
        - c[1][0] * (c[0][1] * c[2][2] - c[0][2] * c[2][1])
        + c[2][0] * (c[0][1] * c[1][2] - c[0][2] * c[1][1]);
    if det < 0.0 {
        s[0] = -s[0];
        c[0] = c[0].map(|x| -x);
    }
    // r[row][column] = c[column][row]
    let r = |row: usize, col: usize| c[col][row];
    let trace = r(0, 0) + r(1, 1) + r(2, 2);
    let q = if trace > 0.0 {
        let k = (trace + 1.0).sqrt() * 2.0;
        [
            (r(2, 1) - r(1, 2)) / k,
            (r(0, 2) - r(2, 0)) / k,
            (r(1, 0) - r(0, 1)) / k,
            k / 4.0,
        ]
    } else if r(0, 0) > r(1, 1) && r(0, 0) > r(2, 2) {
        let k = (1.0 + r(0, 0) - r(1, 1) - r(2, 2)).max(0.0).sqrt() * 2.0;
        [
            k / 4.0,
            (r(0, 1) + r(1, 0)) / k,
            (r(0, 2) + r(2, 0)) / k,
            (r(2, 1) - r(1, 2)) / k,
        ]
    } else if r(1, 1) > r(2, 2) {
        let k = (1.0 + r(1, 1) - r(0, 0) - r(2, 2)).max(0.0).sqrt() * 2.0;
        [
            (r(0, 1) + r(1, 0)) / k,
            k / 4.0,
            (r(1, 2) + r(2, 1)) / k,
            (r(0, 2) - r(2, 0)) / k,
        ]
    } else {
        let k = (1.0 + r(2, 2) - r(0, 0) - r(1, 1)).max(0.0).sqrt() * 2.0;
        [
            (r(0, 2) + r(2, 0)) / k,
            (r(1, 2) + r(2, 1)) / k,
            k / 4.0,
            (r(1, 0) - r(0, 1)) / k,
        ]
    };
    let len = q.iter().map(|x| x * x).sum::<f32>().sqrt().max(1e-9);
    Trs {
        t: [m[3], m[7], m[11]],
        r: q.map(|x| x / len),
        s,
    }
}

/// The scene of everything `placed` holds.
pub fn build(tags: &mut impl Tags, placed: &Placed) -> (Scene, Stats) {
    let mut b = Builder {
        tags,
        scene: Scene::default(),
        stats: Stats::default(),
        geometry: HashMap::new(),
        content: HashMap::new(),
        colour: HashMap::new(),
        material: HashMap::new(),
        mesh: HashMap::new(),
        seen: HashSet::new(),
    };
    for (&tag, sets) in &placed.statics {
        match b.static_map(tag, &area(sets)) {
            Some(()) => b.stats.static_maps += 1,
            None => b.stats.unreadable += 1,
        }
    }
    for (&tag, sets) in &placed.terrains {
        match b.terrain(tag, &area(sets)) {
            Some(()) => b.stats.terrains += 1,
            None => b.stats.unreadable += 1,
        }
    }
    b.stats.geometries = b.scene.geometries.len();
    b.stats.triangles_drawn = b
        .scene
        .instances
        .iter()
        .map(|((_, m), at)| {
            at.len()
                * b.scene.meshes[*m]
                    .full
                    .iter()
                    .map(|&(g, _)| b.scene.geometries[g].indices.len() / 3)
                    .sum::<usize>()
        })
        .sum();
    (b.scene, b.stats)
}

#[cfg(test)]
mod tests {
    #[test]
    fn mask_colours_are_not_drawn() {
        for mask in [[205, 72, 0], [165, 127, 3], [143, 80, 219], [121, 139, 58]] {
            assert!(!super::is_colour(mask), "{mask:?}");
        }
        for natural in [[160, 90, 55], [87, 89, 86], [125, 135, 150]] {
            assert!(super::is_colour(natural), "{natural:?}");
        }
    }

    use super::*;
    use crate::glb;

    /// Made-up tags: (bytes, class word).
    struct Fake(HashMap<u32, (Vec<u8>, u32)>);

    impl Tags for Fake {
        fn read(&mut self, tag: u32) -> Option<Vec<u8>> {
            self.0.get(&tag).map(|t| t.0.clone())
        }
        fn class(&self, tag: u32) -> Option<u32> {
            self.0.get(&tag).map(|t| t.1)
        }
    }

    fn put(d: &mut Vec<u8>, at: usize, bytes: &[u8]) {
        if d.len() < at + bytes.len() {
            d.resize(at + bytes.len(), 0);
        }
        d[at..at + bytes.len()].copy_from_slice(bytes);
    }

    /// Appends an array block's elements and points the field at `field` to them.
    fn block(d: &mut Vec<u8>, field: usize, count: usize, elements: &[u8]) {
        let header = d.len().max(field + 16).next_multiple_of(16);
        put(d, header + 16, elements);
        put(d, field, &(count as u64).to_le_bytes());
        put(d, field + 8, &((header - field - 8) as u64).to_le_bytes());
    }

    fn words(w: &[u32]) -> Vec<u8> {
        w.iter().flat_map(|w| w.to_le_bytes()).collect()
    }

    fn shorts(w: &[i16]) -> Vec<u8> {
        w.iter().flat_map(|w| w.to_le_bytes()).collect()
    }

    /// One triangle, placed twice (scaled by 2 and 4), with a brick-red BC1 texture.
    fn made_up() -> (Fake, Placed) {
        let mut t = HashMap::new();
        let mut map = vec![0; 0x90];
        put(&mut map, 0x20, &2u32.to_le_bytes());
        put(&mut map, 0x24, &2u32.to_le_bytes());
        block(&mut map, 0x50, 1, &words(&[3]));
        t.insert(1, (map, STATIC_MAP));
        let mut matrices = Vec::new();
        for (scale, x) in [(2.0f32, 10.0f32), (4.0, 20.0)] {
            let m = [
                scale, 0.0, 0.0, x, 0.0, scale, 0.0, 0.0, 0.0, 0.0, scale, 0.0, 0.0, 0.0, 0.0, 0.0,
            ];
            matrices.extend(m.iter().flat_map(|v| v.to_le_bytes()));
        }
        t.insert(2, (matrices, 0));
        let mut table = vec![0; 0x38];
        block(&mut table, 8, 1, &words(&[0, 4]));
        let mut mesh = words(&[5, 6, 7]);
        mesh.extend([0, 0, 1, 3]);
        mesh.extend(words(&[0, 3]));
        block(&mut table, 0x18, 1, &mesh);
        let mut info = vec![0; 0x18];
        put(&mut info, 0, &2u16.to_le_bytes());
        block(&mut table, 0x28, 1, &info);
        t.insert(3, (table, 0));
        let mut material = vec![0; 0x2C8];
        put(&mut material, 8, &1u32.to_le_bytes());
        block(&mut material, 0x2B8, 1, &words(&[0, 8]));
        t.insert(4, (material, 0));
        t.insert(5, (words(&[24, 8, 0]), 50));
        t.insert(
            50,
            (shorts(&[0, 0, 0, 0, 32767, 0, 0, 0, 0, 32767, 0, 0]), 0),
        );
        t.insert(6, (words(&[24, 8, 0]), 60));
        t.insert(60, (shorts(&[0, 0, 32767, 0].repeat(3)), 0));
        t.insert(7, (vec![0, 0], 70));
        t.insert(70, (shorts(&[0, 1, 2]), 0));
        let mut texture = vec![0; 0x30];
        put(&mut texture, 6, &((9u16 << 10) | (35 << 4)).to_le_bytes());
        t.insert(8, (texture, 80));
        t.insert(80, (shorts(&[0x9AC6u16 as i16, 0x9AC6u16 as i16, 0, 0]), 0));
        let placed = Placed {
            statics: BTreeMap::from([(1, BTreeSet::from([8]))]),
            terrains: BTreeMap::new(),
        };
        (Fake(t), placed)
    }

    /// The JSON and binary chunk of a GLB, after checking the container and every accessor's bounds.
    fn check(glb: &[u8]) -> serde_json::Value {
        assert_eq!(&glb[..4], b"glTF");
        assert_eq!(u32at(glb, 8).unwrap() as usize, glb.len());
        let json_len = u32at(glb, 12).unwrap() as usize;
        assert_eq!(json_len % 4, 0);
        let doc: serde_json::Value = serde_json::from_slice(&glb[20..20 + json_len]).unwrap();
        let bin = u32at(glb, 20 + json_len).unwrap() as u64;
        assert_eq!(doc["buffers"][0]["byteLength"].as_u64(), Some(bin));
        for a in doc["accessors"].as_array().unwrap() {
            let view = &doc["bufferViews"][a["bufferView"].as_u64().unwrap() as usize];
            let parts = match a["type"].as_str().unwrap() {
                "SCALAR" => 1,
                "VEC3" => 3,
                _ => 4,
            };
            let width = match a["componentType"].as_u64().unwrap() {
                5120 => 1,
                5122 | 5123 => 2,
                _ => 4,
            };
            let stride = view["byteStride"].as_u64().unwrap_or(parts * width);
            assert!(a["count"].as_u64().unwrap() * stride <= view["byteLength"].as_u64().unwrap());
            assert!(
                view["byteOffset"].as_u64().unwrap() + view["byteLength"].as_u64().unwrap() <= bin
            );
        }
        doc
    }

    #[test]
    fn a_made_up_static_becomes_an_instanced_coloured_mesh() {
        let (mut tags, placed) = made_up();
        let (mut scene, stats) = build(&mut tags, &placed);
        assert_eq!(
            (
                stats.static_pieces,
                stats.materials_from_texture,
                stats.unreadable,
                stats.normals_from_faces
            ),
            (2, 1, 0, 0)
        );
        assert_eq!(scene.colours, vec![[156, 88, 48]]);
        let doc = check(&glb::write(&scene, false).unwrap());
        assert_eq!(doc["nodes"][2]["name"], "set_8");
        assert_eq!(doc["meshes"].as_array().unwrap().len(), 1);
        assert_eq!(doc["nodes"][0]["name"], "z_up");
        // Too large: the small placement goes first, the far one after it.
        scene.instances.values_mut().next().unwrap()[0].s = [0.1; 3];
        let (out, done) = glb::write_within(&mut scene, 0, &[]).unwrap();
        check(&out);
        assert!(
            done.iter().any(|d| d == "left out 1 pieces under 0.5 m"),
            "{done:?}"
        );
    }

    #[test]
    fn the_mesh_frame_and_placement_give_back_the_world_position() {
        // A placement turned a quarter about z, scaled by 2, moved to (5, 0, 0): (1, 0, 0) -> (5, 2, 0).
        let t = trs(&[0.0, -2.0, 0.0, 5.0, 2.0, 0.0, 0.0, 0.0, 0.0, 0.0, 2.0, 0.0]);
        let p = glb::rotate(t.r, [t.s[0], 0.0, 0.0]);
        let world: [f32; 3] = std::array::from_fn(|k| p[k] + t.t[k]);
        assert!(
            world
                .iter()
                .zip([5.0, 2.0, 0.0])
                .all(|(a, b)| (a - b).abs() < 1e-4),
            "{world:?}"
        );
        // A mirrored matrix keeps a proper rotation and a negative scale.
        let m = trs(&[-1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0]);
        assert_eq!((m.s, m.r), ([-1.0, 1.0, 1.0], [0.0, 0.0, 0.0, 1.0]));
    }

    #[test]
    fn strips_restart_and_alternate_winding() {
        assert_eq!(
            strip(&[0, 1, 2, 3, 0xFFFF, 4, 5, 6], 0xFFFF),
            vec![0, 1, 2, 2, 1, 3, 4, 5, 6]
        );
    }

    #[test]
    fn a_broken_tag_is_counted_not_a_panic() {
        let (mut tags, placed) = made_up();
        tags.0.get_mut(&3).unwrap().0.truncate(20);
        let (scene, stats) = build(&mut tags, &placed);
        assert!(scene.instances.is_empty() && stats.unreadable == 1);
    }
}
