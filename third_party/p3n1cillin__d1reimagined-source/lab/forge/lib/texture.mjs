// SPDX-License-Identifier: GPL-2.0-or-later
// Small pictures of the game's own textures, for the editor's view of a level: one mip of a PS4 texture,
// put back in rows (it is stored in 8 x 8 blocks along a Z curve) and decoded to RGBA.
import { EMPTY } from "./pkg.mjs";

const BC1 = 0x23, BC2 = 0x24, BC3 = 0x25, BC4 = 0x26, BC5 = 0x27, BC7 = 0x29, RGBA8 = 0x0a;
const BYTES = { [BC1]: 8, [BC2]: 16, [BC3]: 16, [BC4]: 8, [BC5]: 16, [BC7]: 16 };
const MORTON = Array.from({ length: 64 }, (_, t) => {
    let x = 0, y = 0;
    for (let b = 0; b < 3; b++) { x |= ((t >> (2 * b)) & 1) << b; y |= ((t >> (2 * b + 1)) & 1) << b; }
    return [x, y];
});

export function textureInfo(set, tag) {
    const d = set.tag(tag), info = set.info(tag);
    if (!d || !info || d.length < 0x34) return undefined;
    const raw = d.readUInt16LE(6);
    return { tag, format: (raw >> 4) & 0x3f, srgb: (raw >> 8) >= 0x24 && (raw >> 8) <= 0x26, width: d.readUInt16LE(0x28), height: d.readUInt16LE(0x2a),
        depth: d.readUInt16LE(0x2c), faces: d.readUInt16LE(0x2e), data: info.cls };
}

function mipSizes(w, h, unit) {
    const out = [];
    for (;;) {
        const bw = Math.max(8, Math.ceil(Math.max(1, Math.ceil(w / 4)) / 8) * 8), bh = Math.max(8, Math.ceil(Math.max(1, Math.ceil(h / 4)) / 8) * 8);
        out.push({ w, h, bw, bh, size: bw * bh * unit });
        if (w === 1 && h === 1) break;
        w = Math.max(1, w >> 1); h = Math.max(1, h >> 1);
    }
    return out;
}

function rgb565(v) { return [((v >> 11) * 527 + 23) >> 6, (((v >> 5) & 63) * 259 + 33) >> 6, ((v & 31) * 527 + 23) >> 6]; }

function colourBlock(d, at, out, x0, y0, w, h, four) {
    const a = d.readUInt16LE(at), b = d.readUInt16LE(at + 2), bits = d.readUInt32LE(at + 4), p = [rgb565(a), rgb565(b)];
    if (a > b || four) { p.push(p[0].map((v, i) => (2 * v + p[1][i]) / 3), p[0].map((v, i) => (v + 2 * p[1][i]) / 3)); }
    else { p.push(p[0].map((v, i) => (v + p[1][i]) / 2), [0, 0, 0, 0]); }
    for (let i = 0; i < 16; i++) {
        const x = x0 + (i & 3), y = y0 + (i >> 2);
        if (x >= w || y >= h) continue;
        const c = p[(bits >>> (2 * i)) & 3], o = 4 * (y * w + x);
        out[o] = c[0]; out[o + 1] = c[1]; out[o + 2] = c[2];
        if (!four) out[o + 3] = c.length === 4 ? 0 : 255;
    }
}

function alphaBlock(d, at, out, x0, y0, w, h, channel) {
    const a = d[at], b = d[at + 1], p = [a, b];
    if (a > b) for (let i = 1; i < 7; i++) p.push(((7 - i) * a + i * b) / 7);
    else { for (let i = 1; i < 5; i++) p.push(((5 - i) * a + i * b) / 5); p.push(0, 255); }
    const lo = d.readUIntLE(at + 2, 3), hi = d.readUIntLE(at + 5, 3);
    for (let i = 0; i < 16; i++) {
        const x = x0 + (i & 3), y = y0 + (i >> 2);
        if (x < w && y < h) out[4 * (y * w + x) + channel] = p[((i < 8 ? lo : hi) >> (3 * (i & 7))) & 7];
    }
}

// The largest stored mip no bigger than `most` texels a side: { width, height, rgba }.
export function thumbnail(set, tag, most = 64) {
    const t = textureInfo(set, tag), unit = t && BYTES[t.format];
    if (!t || !unit || t.format === BC7 || t.faces > 1 || t.depth > 1 || t.data === EMPTY) return undefined;
    const d = set.tag(t.data);
    if (!d) return undefined;
    // The data under a header leaves its largest mip out where that is kept apart (most textures), so fit the size.
    const all = mipSizes(t.width, t.height, unit);
    let first = 0;
    while (first < all.length && all.slice(first).reduce((n, m) => n + m.size, 0) > d.length) first++;
    let at = 0, mip;
    for (const m of all.slice(first)) { if (Math.max(m.w, m.h) <= most) { mip = m; break; } at += m.size; }
    if (!mip || at + mip.size > d.length) return undefined;
    const { w, h, bw, bh } = mip, rgba = new Uint8Array(4 * w * h).fill(255);
    for (let ty = 0; ty < bh; ty += 8) for (let tx = 0; tx < bw; tx += 8) for (let i = 0; i < 64; i++, at += unit) {
        const x = 4 * (tx + MORTON[i][0]), y = 4 * (ty + MORTON[i][1]);
        if (x >= w || y >= h) continue;
        if (t.format === BC1) colourBlock(d, at, rgba, x, y, w, h, false);
        else if (t.format === BC3) { colourBlock(d, at + 8, rgba, x, y, w, h, true); alphaBlock(d, at, rgba, x, y, w, h, 3); }
        else if (t.format === BC2) colourBlock(d, at + 8, rgba, x, y, w, h, true);
        else if (t.format === BC4) { alphaBlock(d, at, rgba, x, y, w, h, 0); }
        else if (t.format === BC5) { alphaBlock(d, at, rgba, x, y, w, h, 0); alphaBlock(d, at + 8, rgba, x, y, w, h, 1); }
    }
    return { width: w, height: h, rgba };
}

// A square copy (nearest texel), for a stack of same-sized pictures.
export function square(t, size) {
    if (t.width === size && t.height === size) return t.rgba;
    const out = new Uint8Array(4 * size * size);
    for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) {
        const from = 4 * (Math.floor((y * t.height) / size) * t.width + Math.floor((x * t.width) / size));
        out.set(t.rgba.subarray(from, from + 4), 4 * (y * size + x));
    }
    return out;
}
