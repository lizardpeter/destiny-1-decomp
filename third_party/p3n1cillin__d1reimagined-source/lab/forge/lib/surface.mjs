// SPDX-License-Identifier: GPL-2.0-or-later
// What a surface of the game looks like, without its light: the game's own small program for a material (its pixel
// shader) is translated to JavaScript and run over the material's own textures and numbers, texel by texel. What it
// writes to the first render target is the surface's colour. The view of the editor shows that picture on the level.
import { EMPTY, list } from "./pkg.mjs";
import { textureInfo, thumbnail } from "./texture.mjs";

// ---- reading the program (GCN, second generation, as far as the game uses it)

const VOP1 = { 1: "mov", 5: "fi", 6: "fu", 0x20: "fract", 0x21: "trunc", 0x22: "ceil", 0x23: "rndne", 0x24: "floor", 0x25: "exp2", 0x26: "log2", 0x27: "log2", 0x28: "rcp", 0x29: "rcp", 0x2a: "rcp", 0x2c: "rsq", 0x2d: "rsq", 0x2e: "rsq", 0x33: "sqrt", 0x35: "sin", 0x36: "cos" };
const VOP2 = { 0: "cndmask", 3: "add", 4: "sub", 5: "subrev", 6: "mac", 7: "mul", 8: "mul", 0xd: "min", 0xe: "max", 0xf: "min", 0x10: "max", 0x1f: "mac", 0x20: "madmk", 0x21: "madak", 0x2f: "pack" };
const VOP3 = { 0x140: "mad", 0x141: "mad", 0x144: "cubeid", 0x145: "cubesc", 0x146: "cubetc", 0x147: "cubema", 0x14b: "mad", 0x151: "min3", 0x154: "max3", 0x157: "med3" };
const LOADS = { 0: 1, 1: 2, 2: 4, 3: 8, 4: 16, 8: 1, 9: 2, 0xa: 4, 0xb: 8, 0xc: 16 }, CMP = ["0", "<", "==", "<=", ">", "!=", ">=", "o", "u", "nge", "ne", "ngt", "nle", "!==", "nlt", "1"];
const NUM = { 240: 0.5, 241: -0.5, 242: 1, 243: -1, 244: 2, 245: -2, 246: 4, 247: -4 };
const f32 = new Float32Array(1), u32 = new Uint32Array(f32.buffer), float = u => { u32[0] = u; return f32[0]; };

function decode(b) {
    const out = [], n = b.length >> 2, w = k => b.readUInt32LE(4 * k);
    for (let i = 0; i < n;) {
        const at = i, a = w(i++);
        let lit;
        const src = c => (c === 255 ? { n: float((lit ??= w(i++))) } : c >= 256 ? { v: c - 256 } : c < 104 || c === 106 || c === 107 || c === 126 ? { s: c } : c === 128 ? { n: 0 } : c <= 208 ? { n: 0 } : c in NUM ? { n: NUM[c] } : { n: 0 }), put = o => out.push({ at, ...o });
        if (!(a >>> 31)) {
            const op = (a >>> 25) & 63, d = (a >>> 17) & 255;
            if (op === 63) put({ k: "v", op: VOP1[(a >>> 9) & 255], d, src: [src(a & 511)] });
            else if (op === 62) put({ k: "cmp", code: d, d: 106, src: [src(a & 511), { v: (a >>> 9) & 255 }] });
            else { const s = [src(a & 511), { v: (a >>> 9) & 255 }], name = VOP2[op]; if (op === 0x20 || op === 0x21) s.push({ n: float((lit = w(i++))) }); put({ k: "v", op: name, d, src: s }); }
        } else if (a >>> 26 === 0x34) {
            const e = w(i++), op = (a >>> 17) & 511, s = [src(e & 511), src((e >>> 9) & 511), src((e >>> 18) & 511)], mod = { abs: (a >>> 8) & 7, neg: e >>> 29, omod: (e >>> 27) & 3, clamp: (a >>> 11) & 1 }, d = a & 255;
            if (op < 0x100) put({ k: "cmp", code: op, d, src: s.slice(0, 2), ...mod });
            else put({ k: "v", op: op < 0x140 ? VOP2[op - 0x100] : op < 0x180 ? VOP3[op] : VOP1[op - 0x180], d, src: op < 0x140 ? s : op < 0x180 ? s : s.slice(0, 1), ...mod });
        } else if (a >>> 26 === 0x32) put({ k: "interp", d: (a >>> 18) & 255, attr: ((a >>> 10) & 63) * 4 + ((a >>> 8) & 3) });
        else if (a >>> 26 === 0x3c) { const e = w(i++); put({ k: "image", op: (a >>> 18) & 127, mask: (a >>> 8) & 15, uv: e & 255, d: (e >>> 8) & 255, t: 4 * ((e >>> 16) & 31) }); }
        else if (a >>> 26 === 0x3e) { const e = w(i++); put({ k: "export", to: (a >>> 4) & 63, on: a & 15, packed: (a >>> 10) & 1, src: [e & 255, (e >>> 8) & 255, (e >>> 16) & 255, e >>> 24] }); }
        else if (a >>> 27 === 0x18) { const op = (a >>> 22) & 31; put({ k: "load", buffer: op >= 8, n: LOADS[op] ?? 0, d: (a >>> 15) & 127, base: 2 * ((a >>> 9) & 63), off: (a >>> 8) & 1 ? a & 255 : null }); }
        else if (a >>> 23 === 0x17f) { const op = (a >>> 16) & 127; if (op === 1) break; if (op === 2 || (op >= 4 && op <= 9)) put({ k: "jump", op, to: i + ((a << 16) >> 16) }); }
        else if (a >>> 23 === 0x17d) put({ k: "s1", op: (a >>> 8) & 255, d: (a >>> 16) & 127, src: [src(a & 255)] });
        else if (a >>> 23 === 0x17e) put({ k: "sc", op: (a >>> 16) & 127, src: [src(a & 255), src((a >>> 8) & 255)] });
        else if (a >>> 28 === 0xb) put({ k: "sk", op: (a >>> 23) & 31, d: (a >>> 16) & 127, n: (a << 16) >> 16 });
        else if (a >>> 30 === 2) put({ k: "s2", op: (a >>> 23) & 127, d: (a >>> 16) & 127, src: [src(a & 255), src((a >>> 8) & 255)] });
    }
    return out;
}

// ---- translating it

// Where the program finds its textures and numbers: the header lists them (their count is its fourth byte) as { type,
// slot, register }; registers from 16 on are in a table of their own.
function inputs(head) {
    const out = { eud: undefined, table: undefined, at: new Map() };
    for (let i = 0; i < head[3] && 0x40 + 4 * i <= head.length; i++) {
        const o = 0x3c + 4 * i, type = head[o], slot = head[o + 1], reg = head[o + 2];
        if (type === 0x1b) out.eud = reg;
        else if (type === 0x13) out.table = reg;
        else if (type <= 2) out.at.set(reg, { type: ["texture", "sampler", "buffer"][type], slot });
    }
    return out;
}

const V = i => `v${i}`, S = i => `s${i}`;
function translate(head, code) {
    const all = decode(code), io = inputs(head), what = new Map(), body = [], vs = new Set(), ss = new Set(), targets = new Set(all.filter(x => x.k === "jump").map(x => x.to)), slots = new Set(), taint = new Map(), uv = new Map();
    for (const [reg, x] of io.at) if (reg < 16) what.set(reg, x);
    if (io.eud !== undefined) what.set(io.eud, { type: "eud" });
    if (io.table !== undefined) what.set(io.table, { type: "table" });
    // Which of the values that come with a corner are texture places: what reaches the coordinates of a lookup as it is.
    for (const x of all) {
        if (x.k === "interp") taint.set(x.d, new Set([x.attr]));
        else if (x.k === "image" && x.op >= 0x20) { [0, 1].forEach(k => { const t = taint.get(x.uv + k); if (t?.size === 1) { const [a] = t; if (!uv.has(a)) uv.set(a, k); } }); for (let i = 0; i < 4; i++) taint.delete(x.d + i); }
        else if (x.k === "v") { const t = new Set(); for (const s of [...x.src, ...(x.op === "mac" ? [{ v: x.d }] : [])]) if (s.v !== undefined) for (const a of taint.get(s.v) ?? []) t.add(a); taint.set(x.d, t); }
    }
    // A surface looked up from three sides (all three of a place are texture places) has weights that add up to one.
    const sides = new Map(); for (const a of uv.keys()) sides.set(a >> 2, (sides.get(a >> 2) ?? 0) + 1);
    const three = [...sides.values()].some(n => n > 2);
    const val = (s, i, m = {}) => { let t = s.v !== undefined ? (vs.add(s.v), V(s.v)) : s.s !== undefined ? (ss.add(s.s), S(s.s)) : `(${Number.isFinite(s.n) ? s.n : 0})`; if ((m.abs >> i) & 1) t = `Math.abs(${t})`; if ((m.neg >> i) & 1) t = `(-${t})`; return t; };
    const set = (d, e, m = {}) => { vs.add(d); if (m.omod) e = `(${e})*${[1, 2, 4, 0.5][m.omod]}`; if (m.clamp) e = `sat(${e})`; body.push(`if(ex)${V(d)}=${e};`); };
    for (const x of all) {
        if (targets.has(x.at)) body.push(`case ${x.at}:`);
        const s = (x.src ?? []).map((q, i) => (x.k === "export" ? q : val(q, i, x)));
        if (x.k === "interp") set(x.d, uv.has(x.attr) ? (uv.get(x.attr) ? "tv" : "tu") : `a[${x.attr}]`);
        else if (x.k === "v") {
            const [a, b, c] = s, cube = /^cube/.test(x.op ?? "");
            const e = { mov: a, fi: a, fu: a, fract: `(${a}-Math.floor(${a}))`, trunc: `Math.trunc(${a})`, ceil: `Math.ceil(${a})`, rndne: `Math.round(${a})`, floor: `Math.floor(${a})`, exp2: `2**(${a})`, log2: `lg(${a})`, rcp: `rc(${a})`, rsq: `rq(${a})`, sqrt: `Math.sqrt(Math.max(0,${a}))`, sin: `Math.sin(${a}*6.2831853)`, cos: `Math.cos(${a}*6.2831853)`,
                add: `${a}+${b}`, sub: `${a}-${b}`, subrev: `${b}-${a}`, mul: `${a}*${b}`, min: `Math.min(${a},${b})`, max: `Math.max(${a},${b})`, mac: `${a}*${b}+${V(x.d)}`, madmk: `${a}*${c}+${b}`, madak: `${a}*${b}+${c}`, pack: `[${a},${b}]`,
                cndmask: `(${c ?? (ss.add(106), S(106))})?${b}:${a}`, mad: `${a}*${b}+${c}`, min3: `Math.min(${a},${b},${c})`, max3: `Math.max(${a},${b},${c})`, med3: `Math.max(Math.min(${a},${b}),Math.min(Math.max(${a},${b}),${c}))` }[x.op];
            if (x.op === "cndmask" && x.src.length < 3) ss.add(106);
            set(x.d, cube ? "1" : e ?? "0", x);
        } else if (x.k === "cmp") {
            ss.add(x.d);
            const op = CMP[x.code & 15], [a, b] = s, e = op === "0" ? "0" : op === "1" ? "1" : op === "o" ? "1" : op === "u" ? "0" : /^n[a-z]/.test(op) ? `!(${a}${{ nge: ">=", ne: "!=", ngt: ">", nle: "<=", nlt: "<" }[op]}${b})` : `${a}${op === "!==" ? "!=" : op}${b}`;
            body.push(`${S(x.d)}=ex&&(${x.code < 0x20 ? e : "0"})?1:0;`);
            if (x.code & 0x10) body.push(`ex=${S(x.d)};`);
        } else if (x.k === "load") {
            const from = what.get(x.base);
            for (let i = 0; i < x.n; i++) what.delete(x.d + i);
            if (x.buffer) { for (let i = 0; i < x.n; i++) { ss.add(x.d + i); body.push(`${S(x.d + i)}=${from?.type === "buffer" && from.slot === 0 && x.off !== null ? `num(${x.off + i})` : "0"};`); } }
            else if (from?.type === "eud") { const t = io.at.get(16 + (x.off ?? 0)); if (t) what.set(x.d, t); }
            else if (from?.type === "table") what.set(x.d, { type: "texture", slot: (x.off ?? 0) >> 3 });
        } else if (x.k === "image") {
            const t = what.get(x.t), slot = t?.type === "texture" ? t.slot : -1;
            slots.add(slot);
            vs.add(x.uv); vs.add(x.uv + 1);
            const real = [0x20, 0x21, 0x22, 0x24, 0x25, 0x27].includes(x.op);
            body.push(real ? `if(ex)look(${slot},${V(x.uv)},${V(x.uv + 1)});` : `if(ex)q.fill(0);`);
            for (let i = 0, k = x.d; i < 4; i++) if ((x.mask >> i) & 1) { vs.add(k); body.push(`if(ex)${V(k)}=q[${i}];`); k++; }
        } else if (x.k === "export") { if (x.to === 0) { x.src.forEach(v => vs.add(v)); body.push(x.packed ? `if(${V(x.src[0])}.length){o[0]=${V(x.src[0])}[0];o[1]=${V(x.src[0])}[1];}if(${V(x.src[1])}.length){o[2]=${V(x.src[1])}[0];o[3]=${V(x.src[1])}[1];}` : x.src.map((v, i) => ((x.on >> i) & 1 ? `o[${i}]=${V(v)};` : "")).join("")); } }
        else if (x.k === "jump") { ss.add(106); body.push(`${{ 2: "", 4: "if(!scc)", 5: "if(scc)", 6: `if(!${S(106)})`, 7: `if(${S(106)})`, 8: "if(!ex)", 9: "if(ex)" }[x.op]}{pc=${x.to};continue;}`); }
        else if (x.k === "s1") {
            // Of a mask register only the first half is kept: one texel has one bit.
            const d = x.d === 126 ? "ex" : (ss.add(x.d), S(x.d)), a = x.src[0].s === 126 ? "ex" : s[0];
            if (x.d === 127 || x.d === 107) continue;
            if (x.op === 3 || x.op === 4) { body.push(`${d}=${a};`); if (what.has(x.src[0].s)) what.set(x.d, what.get(x.src[0].s)); else what.delete(x.d); }
            else if (x.op === 0x24) body.push(`${d}=ex;ex=ex&&${a}?1:0;scc=ex;`);
            else if (x.op === 7 || x.op === 8) body.push(`${d}=${a}?0:1;`);
            else if (x.op !== 9 && x.op !== 10) body.push(`${d}=0;`);
        } else if (x.k === "s2") {
            const name = r => (r.s === 126 ? "ex" : val(r, 0)), d = x.d === 126 ? "ex" : (ss.add(x.d), S(x.d)), [a, b] = x.src.map(name);
            const e = { 0xe: `${a}&&${b}?1:0`, 0xf: `${a}&&${b}?1:0`, 0x10: `${a}||${b}?1:0`, 0x11: `${a}||${b}?1:0`, 0x12: `!${a}!==!${b}?1:0`, 0x13: `!${a}!==!${b}?1:0`, 0x14: `${a}&&!${b}?1:0`, 0x15: `${a}&&!${b}?1:0`, 0x18: `${a}||!${b}?1:0`, 0x19: `${a}||!${b}?1:0`, 0xa: `scc?${a}:${b}`, 0xb: `scc?${a}:${b}` }[x.op];
            if (e) { body.push(`${d}=${e};`); if (x.op >= 0xe) body.push(`scc=${d}?1:0;`); }
        } else if (x.k === "sk") { ss.add(x.d); body.push(`${S(x.d)}=${x.n};`); }
        else if (x.k === "sc") body.push(`scc=0;`);
    }
    const regs = [...[...vs].map(V), ...[...ss].filter(i => i !== 126).map(S)];
    const run = new Function("num", "look", "q", "a", "sat", "rc", "rq", "lg", `"use strict";return (tu,tv,o)=>{let ex=1,scc=0,pc=-1,n=0${regs.map(r => `,${r}=0`).join("")};for(;;){if(++n>99)return;switch(pc){case -1:${body.join("")}}return;}};`);
    return { run, slots, three, size: all.length };
}

// ---- running it

const LINEAR = Float32Array.from({ length: 256 }, (_, i) => { const c = i / 255; return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4; });
const encode = c => { const v = Math.max(0, Math.min(1, c)); return Math.round(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * v ** (1 / 2.4) - 0.055)); };
const sat = x => (x > 0 ? (x < 1 ? x : 1) : 0), rc = x => (x ? 1 / x : 0), rq = x => (x > 0 ? 1 / Math.sqrt(x) : 0), lg = x => (x > 0 ? Math.log2(x) : -126);

export class Surfaces {
    constructor(set) { this.set = set; this.programs = new Map(); this.pictures = new Map(); }

    program(tag) {
        if (!this.programs.has(tag)) {
            const { set } = this, head = set.tag(tag), info = set.info(tag), code = info && set.tag(info.cls);
            let p;
            try { if (head?.length >= 0x40 && code) p = translate(head, code); } catch { /* something this reader does not know */ }
            this.programs.set(tag, p);
        }
        return this.programs.get(tag);
    }
    // A texture as numbers between 0 and 1, the way the program sees them.
    picture(tag, size) {
        if (!this.pictures.has(tag)) {
            const { set } = this, t = textureInfo(set, tag);
            let p;
            const m = t && thumbnail(set, tag, size);
            if (m) {
                const d = new Float32Array(m.rgba.length), one = t.format === 0x26, two = t.format === 0x27;
                for (let i = 0; i < d.length; i += 4) for (let k = 0; k < 4; k++) { const v = m.rgba[i + (one && k < 3 ? 0 : k)]; d[i + k] = k < 3 && t.srgb ? LINEAR[v] : two && k > 1 ? 1 : v / 255; }
                p = { w: m.width, h: m.height, d };
            } else if (t && t.format === 0x0a && t.data !== EMPTY) {
                // Small plain pictures (reflections, noise): their middle colour does.
                const b = set.tag(t.data), n = Math.min(b?.length ?? 0, 4 * t.width * t.height) & ~3, sum = [0, 0, 0, 0];
                for (let i = 0; i < n; i += 4) for (let k = 0; k < 4; k++) sum[k] += k < 3 && t.srgb ? LINEAR[b[i + k]] : b[i + k] / 255;
                p = { w: 1, h: 1, d: Float32Array.from(n ? sum.map(v => (4 * v) / n) : [0, 0, 0, 1]) };
            }
            this.pictures.set(tag, p);
        }
        return this.pictures.get(tag);
    }
    // The colour of a material: { rgba: size x size x 4 bytes (alpha 0 in its holes), colour: the middle one, holes: how
    // much of it is cut out }, or nothing where its program cannot be followed.
    bake(material, size) {
        const { set } = this, d = set.tag(material);
        if (!d || d.length < 0x310) return undefined;
        const p = this.program(d.readUInt32LE(0x2a8));
        if (!p) return undefined;
        const l = list(d, 0x2b8), n = list(d, 0x300), textures = new Map();
        for (let i = 0; i < (l?.count ?? 0); i++) textures.set(d.readUInt32LE(l.at + 8 * i), this.picture(d.readUInt32LE(l.at + 8 * i + 4), size));
        const numbers = new Float32Array(4 * (n?.count ?? 0));
        for (let i = 0; i < numbers.length; i++) numbers[i] = d.readFloatLE(n.at + 4 * i);
        const q = [0, 0, 0, 0], corner = new Float32Array(256).fill(p.three ? 1 / 3 : 1);
        const look = (slot, u, v) => {
            const t = textures.get(slot);
            if (!t) { q[0] = q[1] = q[2] = 0.5; q[3] = 1; return; }
            // Between four texels, over the edges of the picture as well.
            const { w, h, d } = t, x = (u - Math.floor(u)) * w - 0.5, y = (v - Math.floor(v)) * h - 0.5, x0 = Math.floor(x), y0 = Math.floor(y), fx = x - x0, fy = y - y0;
            const l = x0 < 0 ? w - 1 : x0, r = x0 + 1 >= w ? 0 : x0 + 1, o = (y0 < 0 ? h - 1 : y0) * w, n = (y0 + 1 >= h ? 0 : y0 + 1) * w;
            const a = 4 * (o + l) || 0, b = 4 * (o + r) || 0, c = 4 * (n + l) || 0, e = 4 * (n + r) || 0, A = (1 - fx) * (1 - fy), B = fx * (1 - fy), C = (1 - fx) * fy, E = fx * fy;
            if (!(A >= 0)) { q[0] = d[0]; q[1] = d[1]; q[2] = d[2]; q[3] = d[3]; return; }
            q[0] = d[a] * A + d[b] * B + d[c] * C + d[e] * E; q[1] = d[a + 1] * A + d[b + 1] * B + d[c + 1] * C + d[e + 1] * E;
            q[2] = d[a + 2] * A + d[b + 2] * B + d[c + 2] * C + d[e + 2] * E; q[3] = d[a + 3] * A + d[b + 3] * B + d[c + 3] * C + d[e + 3] * E;
        };
        const run = p.run(i => numbers[i] ?? 0, look, q, corner, sat, rc, rq, lg), out = new Uint8Array(4 * size * size), o = [NaN, NaN, NaN, 1];
        const fine = x => x >= 0 || x < 0, sum = [0, 0, 0];
        let there = 0;
        for (let y = 0, at = 0; y < size; y++) for (let x = 0; x < size; x++, at += 4) {
            o[0] = o[1] = o[2] = NaN;
            run((x + 0.5) / size, (y + 0.5) / size, o);
            if (!fine(o[0]) || !fine(o[1]) || !fine(o[2])) continue;        // a hole: leaves, nets and grates leave texels out
            there++;
            for (let k = 0; k < 3; k++) sum[k] += out[at + k] = encode(o[k]);
            out[at + 3] = 255;
        }
        if (there < 0.03 * size * size) return undefined;
        const middle = sum.map(v => Math.round(v / there));
        // Its own light, or nothing but light: such a program writes black here, or white through and through.
        if (Math.max(...middle) < 10 || Math.min(...middle) > 244) return undefined;
        if (there < size * size) for (let at = 0; at < out.length; at += 4) if (!out[at + 3]) for (let k = 0; k < 3; k++) out[at + k] = middle[k];
        return { rgba: out, colour: middle, holes: 1 - there / (size * size) };
    }
}
