// SPDX-License-Identifier: GPL-2.0-or-later
//! A scene of instanced meshes as binary glTF: metres, z up below a root node that turns it to
//! glTF's y up, `KHR_mesh_quantization` positions and normals, `EXT_mesh_gpu_instancing` placements.

use std::collections::{BTreeMap, HashMap};

use serde_json::{json, Value};

#[derive(Default, Clone, PartialEq)]
pub struct Geometry {
    pub positions: Vec<[f32; 3]>,
    pub normals: Vec<[f32; 3]>,
    pub indices: Vec<u32>,
}

/// One primitive of a mesh: a geometry and its material colour.
pub type Part = (usize, usize);

pub struct Mesh {
    pub full: Vec<Part>,
    /// The game's lower detail level of the same piece, used when the file is too large.
    pub low: Vec<Part>,
}

#[derive(Clone, Copy)]
pub struct Trs {
    pub t: [f32; 3],
    pub r: [f32; 4],
    pub s: [f32; 3],
}

#[derive(Default)]
pub struct Scene {
    pub geometries: Vec<Geometry>,
    /// sRGB colours.
    pub colours: Vec<[u8; 3]>,
    pub meshes: Vec<Mesh>,
    /// (area name, mesh) -> placements.
    pub instances: BTreeMap<(String, usize), Vec<Trs>>,
}

pub fn rotate(q: [f32; 4], v: [f32; 3]) -> [f32; 3] {
    let [x, y, z, w] = q;
    let t = [
        2.0 * (y * v[2] - z * v[1]),
        2.0 * (z * v[0] - x * v[2]),
        2.0 * (x * v[1] - y * v[0]),
    ];
    [
        v[0] + w * t[0] + y * t[2] - z * t[1],
        v[1] + w * t[1] + z * t[0] - x * t[2],
        v[2] + w * t[2] + x * t[1] - y * t[0],
    ]
}

/// Centre and half extent of the positions of a mesh's parts.
fn frame(scene: &Scene, parts: &[Part]) -> ([f32; 3], [f32; 3]) {
    let (mut lo, mut hi) = ([f32::MAX; 3], [f32::MIN; 3]);
    for &(g, _) in parts {
        for p in &scene.geometries[g].positions {
            for k in 0..3 {
                lo[k] = lo[k].min(p[k]);
                hi[k] = hi[k].max(p[k]);
            }
        }
    }
    let centre = std::array::from_fn(|k| (lo[k] + hi[k]) / 2.0);
    let half = std::array::from_fn(|k| ((hi[k] - lo[k]) / 2.0).max(1e-4));
    (centre, half)
}

#[derive(Default)]
struct Buffers {
    bin: Vec<u8>,
    views: Vec<Value>,
    accessors: Vec<Value>,
}

impl Buffers {
    #[allow(clippy::too_many_arguments)]
    fn push(
        &mut self,
        data: &[u8],
        stride: Option<usize>,
        component: u32,
        count: usize,
        kind: &str,
        normalized: bool,
        range: Option<Value>,
    ) -> usize {
        while self.bin.len() % 4 != 0 {
            self.bin.push(0);
        }
        let mut view = json!({"buffer": 0, "byteOffset": self.bin.len(), "byteLength": data.len()});
        if let Some(s) = stride {
            view["byteStride"] = json!(s);
        }
        self.bin.extend_from_slice(data);
        self.views.push(view);
        let mut a = json!({"bufferView": self.views.len() - 1, "componentType": component, "count": count, "type": kind});
        if normalized {
            a["normalized"] = json!(true);
        }
        if let Some(Value::Array(mm)) = range {
            a["min"] = mm[0].clone();
            a["max"] = mm[1].clone();
        }
        self.accessors.push(a);
        self.accessors.len() - 1
    }
}

const BYTE: u32 = 5120;
const SHORT: u32 = 5122;
const U16: u32 = 5123;
const U32: u32 = 5125;
const F32: u32 = 5126;

fn snorm(v: f32) -> i16 {
    (v.clamp(-1.0, 1.0) * 32767.0).round() as i16
}

fn linear(c: u8) -> f32 {
    let c = c as f32 / 255.0;
    if c <= 0.04045 {
        c / 12.92
    } else {
        ((c + 0.055) / 1.055).powf(2.4)
    }
}

/// The GLB bytes of the scene. `low` picks every mesh's lower detail level where it has one.
pub fn write(scene: &Scene, low: bool) -> anyhow::Result<Vec<u8>> {
    let mut b = Buffers::default();
    let mut meshes: Vec<Value> = Vec::new();
    let mut mesh_of: HashMap<usize, usize> = HashMap::new();
    let mut shared: HashMap<(usize, [u32; 6]), (usize, usize)> = HashMap::new();
    let mut indices: HashMap<usize, usize> = HashMap::new();
    let mut materials: Vec<Value> = Vec::new();
    let mut material_of: HashMap<usize, usize> = HashMap::new();
    let mut areas: BTreeMap<&str, Vec<usize>> = BTreeMap::new();
    let mut nodes: Vec<Value> = vec![Value::Null];

    for ((area, m), placed) in &scene.instances {
        if placed.is_empty() {
            continue;
        }
        let mesh = &scene.meshes[*m];
        let parts = if low && !mesh.low.is_empty() {
            &mesh.low
        } else {
            &mesh.full
        };
        let (centre, half) = frame(scene, parts);
        let index = *mesh_of.entry(*m).or_insert_with(|| {
            let mut primitives = Vec::new();
            for &(g, c) in parts {
                let geo = &scene.geometries[g];
                let key = (g, std::array::from_fn(|k| if k < 3 { centre[k].to_bits() } else { half[k - 3].to_bits() }));
                let (position, normal) = *shared.entry(key).or_insert_with(|| {
                    let (mut p, mut n) = (Vec::new(), Vec::new());
                    let (mut lo, mut hi) = ([i16::MAX; 3], [i16::MIN; 3]);
                    for v in &geo.positions {
                        for k in 0..3 {
                            let q = snorm((v[k] - centre[k]) / half[k]);
                            lo[k] = lo[k].min(q);
                            hi[k] = hi[k].max(q);
                            p.extend(q.to_le_bytes());
                        }
                        p.extend([0, 0]);
                    }
                    for v in &geo.normals {
                        // the instance scales by `half`; a normal goes by the inverse, so undo it here
                        let s: [f32; 3] = std::array::from_fn(|k| v[k] * half[k]);
                        let len = s.iter().map(|x| x * x).sum::<f32>().sqrt().max(1e-12);
                        for k in 0..3 {
                            n.push(((s[k] / len).clamp(-1.0, 1.0) * 127.0).round() as i8 as u8);
                        }
                        n.push(0);
                    }
                    let count = geo.positions.len();
                    let position = b.push(&p, Some(8), SHORT, count, "VEC3", true, Some(json!([lo, hi])));
                    let normal = b.push(&n, Some(4), BYTE, count, "VEC3", true, None);
                    (position, normal)
                });
                let index = *indices.entry(g).or_insert_with(|| {
                    let small = geo.positions.len() < 0xFFFF;
                    let data: Vec<u8> = if small {
                        geo.indices.iter().flat_map(|&i| (i as u16).to_le_bytes()).collect()
                    } else {
                        geo.indices.iter().flat_map(|&i| i.to_le_bytes()).collect()
                    };
                    b.push(&data, None, if small { U16 } else { U32 }, geo.indices.len(), "SCALAR", false, None)
                });
                let material = *material_of.entry(c).or_insert_with(|| {
                    let [r, g, bl] = scene.colours[c];
                    materials.push(json!({"doubleSided": true, "pbrMetallicRoughness": {
                        "baseColorFactor": [linear(r), linear(g), linear(bl), 1.0],
                        "metallicFactor": 0.0, "roughnessFactor": 1.0}}));
                    materials.len() - 1
                });
                primitives.push(json!({"attributes": {"POSITION": position, "NORMAL": normal}, "indices": index, "material": material}));
            }
            meshes.push(json!({"primitives": primitives}));
            meshes.len() - 1
        });
        let (mut t, mut r, mut s) = (Vec::new(), Vec::new(), Vec::new());
        for i in placed {
            let offset = rotate(i.r, std::array::from_fn(|k| i.s[k] * centre[k]));
            for k in 0..3 {
                t.extend((i.t[k] + offset[k]).to_le_bytes());
                s.extend((i.s[k] * half[k]).to_le_bytes());
            }
            for k in 0..4 {
                r.extend(snorm(i.r[k]).to_le_bytes());
            }
        }
        let t = b.push(&t, None, F32, placed.len(), "VEC3", false, None);
        let r = b.push(&r, None, SHORT, placed.len(), "VEC4", true, None);
        let s = b.push(&s, None, F32, placed.len(), "VEC3", false, None);
        areas.entry(area).or_default().push(nodes.len());
        nodes.push(json!({"mesh": index, "extensions": {"EXT_mesh_gpu_instancing": {"attributes": {"TRANSLATION": t, "ROTATION": r, "SCALE": s}}}}));
    }
    anyhow::ensure!(!meshes.is_empty(), "no geometry found");

    let mut roots = Vec::new();
    for (name, children) in areas {
        roots.push(nodes.len());
        nodes.push(json!({"name": name, "children": children}));
    }
    let half = std::f32::consts::FRAC_1_SQRT_2;
    nodes[0] = json!({"name": "z_up", "rotation": [-half, 0.0, 0.0, half], "children": roots});

    while b.bin.len() % 4 != 0 {
        b.bin.push(0);
    }
    let doc = json!({
        "asset": {"version": "2.0", "generator": "d1-world-geometry"},
        "extensionsUsed": ["KHR_mesh_quantization", "EXT_mesh_gpu_instancing"],
        "extensionsRequired": ["KHR_mesh_quantization", "EXT_mesh_gpu_instancing"],
        "scene": 0, "scenes": [{"nodes": [0]}],
        "nodes": nodes, "meshes": meshes, "materials": materials,
        "accessors": b.accessors, "bufferViews": b.views, "buffers": [{"byteLength": b.bin.len()}],
    });
    let mut text = serde_json::to_vec(&doc)?;
    while text.len() % 4 != 0 {
        text.push(b' ');
    }
    let total = u32::try_from(12 + 8 + text.len() + 8 + b.bin.len())?;
    let mut out = Vec::with_capacity(total as usize);
    for word in [0x4654_6C67, 2, total, text.len() as u32, 0x4E4F_534A] {
        out.extend(word.to_le_bytes());
    }
    out.extend(&text);
    out.extend((b.bin.len() as u32).to_le_bytes());
    out.extend(0x004E_4942u32.to_le_bytes());
    out.extend(&b.bin);
    Ok(out)
}

/// World size of a placement: the longest side of its box.
fn size(half: [f32; 3], i: &Trs) -> f32 {
    (0..3)
        .map(|k| 2.0 * half[k] * i.s[k].abs())
        .fold(0.0, f32::max)
}

/// The GLB within `limit` bytes: lower detail levels first, then without pieces under half a metre,
/// then without the farthest ones. Returns the bytes and what had to be done.
pub fn write_within(
    scene: &mut Scene,
    limit: usize,
    near: &[[f32; 3]],
) -> anyhow::Result<(Vec<u8>, Vec<String>)> {
    let mut done = Vec::new();
    let mut out = write(scene, false)?;
    if out.len() <= limit {
        return Ok((out, done));
    }
    done.push(format!("lower detail levels ({} bytes before)", out.len()));
    out = write(scene, true)?;
    if out.len() <= limit {
        return Ok((out, done));
    }
    let halves: Vec<[f32; 3]> = scene
        .meshes
        .iter()
        .map(|m| frame(scene, &m.full).1)
        .collect();
    let mut dropped = 0;
    for ((_, m), placed) in scene.instances.iter_mut() {
        let before = placed.len();
        placed.retain(|i| size(halves[*m], i) >= 0.5);
        dropped += before - placed.len();
    }
    done.push(format!("left out {dropped} pieces under 0.5 m"));
    out = write(scene, true)?;
    // "Far" is from the walk map (its points, in 32 m cells), or from the middle of all placements
    // without one; a piece is where its mesh's centre lands, less its own size.
    let frames: Vec<([f32; 3], [f32; 3])> =
        scene.meshes.iter().map(|m| frame(scene, &m.full)).collect();
    let place = |m: usize, i: &Trs| {
        let o = rotate(i.r, std::array::from_fn(|k| i.s[k] * frames[m].0[k]));
        [i.t[0] + o[0], i.t[1] + o[1], i.t[2] + o[2]]
    };
    let cell = |v: f32| (v / 32.0).floor() as i32;
    let mut walked: Vec<(i32, i32)> = near.iter().map(|p| (cell(p[0]), cell(p[1]))).collect();
    walked.sort_unstable();
    walked.dedup();
    let mut from: Vec<[f32; 2]> = walked
        .iter()
        .map(|&(x, y)| [x as f32 * 32.0 + 16.0, y as f32 * 32.0 + 16.0])
        .collect();
    let of = if from.is_empty() {
        "the middle"
    } else {
        "the walk map"
    };
    if from.is_empty() {
        let mut axes: [Vec<f32>; 2] = Default::default();
        for ((_, m), placed) in &scene.instances {
            for i in placed {
                let p = place(*m, i);
                axes[0].push(p[0]);
                axes[1].push(p[1]);
            }
        }
        from.push(std::array::from_fn(|k| {
            axes[k].sort_by(f32::total_cmp);
            axes[k].get(axes[k].len() / 2).copied().unwrap_or(0.0)
        }));
    }
    let distance = |m: usize, i: &Trs| {
        let p = place(m, i);
        // a walked cell is 32 m across; `middle` is a point
        let half = if near.is_empty() { 0.0 } else { 16.0 };
        let out = |a: f32, b: f32| ((a - b).abs() - half).max(0.0).powi(2);
        let d = from
            .iter()
            .map(|f| out(p[0], f[0]) + out(p[1], f[1]))
            .fold(f32::MAX, f32::min);
        d.sqrt() - size(frames[m].1, i) / 2.0
    };
    let mut all: Vec<f32> = scene
        .instances
        .iter()
        .flat_map(|((_, m), placed)| placed.iter().map(move |i| (*m, i)))
        .map(|(m, i)| distance(m, i))
        .collect();
    all.sort_by(f32::total_cmp);
    let mut keep = all.len();
    while out.len() > limit && keep > 1 {
        keep = keep * 9 / 10;
        let radius = all[keep - 1];
        for ((_, m), placed) in scene.instances.iter_mut() {
            placed.retain(|i| distance(*m, i) <= radius);
        }
        done.retain(|d| !d.starts_with("left out the"));
        let gone = all.len() - scene.instances.values().map(Vec::len).sum::<usize>();
        done.push(format!("left out the {gone} pieces farthest from {of}"));
        out = write(scene, true)?;
    }
    Ok((out, done))
}
