// SPDX-License-Identifier: GPL-2.0-or-later
// One area's level as the editor's browser page loads it: "FGL1", the size of a JSON head, the head, then the
// arrays the head points into (offsets count from the end of the head, padded to 8). See web/level.js for the reader.
//   mesh     { v, n, i, m, w, material, at, count, normals, uvs }  v: n vertices of 16 bytes (4 x i16 place, 2 x i16 uv, 4 x i8 normal)
//            i: m corners (w: 4 when 32-bit, else 2); at: count instances of 15 floats (3 rows of 4, then the uv scale and shift)
//   terrain  { v, n, i, m, w, material }                           v: n places of 3 floats
import { TEXELS } from "./geometry.mjs";

export function writeLevel(level, extra = {}) {
    const parts = [];
    let size = 0;
    const put = bytes => { const at = size, b = Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength), pad = (8 - (b.length % 8)) % 8; parts.push(b); if (pad) parts.push(Buffer.alloc(pad)); size += b.length + pad; return at; };
    const corners = (index, n) => (n <= 0x10000 ? { i: put(Uint16Array.from(index)), m: index.length, w: 2 } : { i: put(index), m: index.length, w: 4 });
    const head = { ...extra, texels: TEXELS, layers: level.layers.length, materials: level.materials.map(m => [m.layer, ...m.colour]) };
    head.statics = level.statics.map(s => ({ v: put(s.bytes), n: s.bytes.length / 16, ...corners(s.index, s.bytes.length / 16), material: s.material,
        at: put(Float32Array.from(s.instances.flat())), count: s.instances.length, normals: s.normals ? 1 : 0, uvs: s.uvs ? 1 : 0 }));
    head.terrain = level.terrain.map(t => ({ v: put(t.position), n: t.position.length / 3, ...corners(t.index, t.position.length / 3), material: t.material }));
    head.picture = put(Buffer.concat(level.layers.map(l => Buffer.from(l.buffer, l.byteOffset, l.byteLength))));
    const json = Buffer.from(JSON.stringify(head), "utf8"), pad = (8 - ((8 + json.length) % 8)) % 8, start = Buffer.alloc(8);
    start.write("FGL1", 0, "latin1");
    start.writeUInt32LE(json.length + pad, 4);
    return Buffer.concat([start, json, Buffer.alloc(pad, 0x20), ...parts]);
}
