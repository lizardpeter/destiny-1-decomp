// SPDX-License-Identifier: GPL-2.0-or-later
// Reads Destiny 1 PS4 (build 56578) package files. No dependencies except an Oodle LZH decoder,
// which setOodle() is given (Blam Network's MIT "poodle", from the project's tiger checkout).
//
// A tag is 0x80800000 + (package id << 13) + entry. Every generation ("_0.pkg", "_1.pkg" ...) of a
// package repeats its whole tables and keeps only the blocks that changed, so the newest file is the
// one to read and older ones are opened for their blocks.
import { closeSync, existsSync, mkdirSync, openSync, readdirSync, readFileSync, readSync, statSync, writeFileSync } from "node:fs";
import { join, dirname, basename } from "node:path";

export const EMPTY = 0xffffffff, NO_NAME = 0x811c9dc5, BLOCK_MARK = 0x80800184;
export const BLOCK = 0x40000;
const HEADER = 0x140;

let oodle;
export function setOodle(fn) { oodle = fn; }

export const hex = n => "0x" + (n >>> 0).toString(16).padStart(8, "0");
export const packageOf = tag => ((tag >>> 0) - 0x80800000) >>> 13;
export const entryOf = tag => tag & 0x1fff;
export const tagOf = (pkg, entry) => (0x80800000 + pkg * 0x2000 + entry) >>> 0;

// FNV-1 (multiply, then xor): every name hash of the engine.
export function fnv1(text) {
    let h = NO_NAME;
    for (const b of Buffer.from(text, "utf8")) h = (Math.imul(h, 0x01000193) ^ b) >>> 0;
    return h >>> 0;
}

function readAt(fd, at, size) {
    const out = Buffer.allocUnsafe(size);
    let done = 0;
    while (done < size) {
        const n = readSync(fd, out, done, size - done, at + done);
        if (n <= 0) throw new Error(`file ends at ${at + done}, wanted ${size} bytes at ${at}`);
        done += n;
    }
    return out;
}

function header(b, path) {
    if (b.readUInt16LE(0) !== 24) throw new Error(`${basename(path)} is not a version 24 package`);
    return {
        id: b.readUInt16LE(4), patch: b.readUInt16LE(0x20), language: b.readUInt16LE(0x22),
        entries: b.readUInt32LE(0xb4), entryAt: b.readUInt32LE(0xb8),
        blocks: b.readUInt32LE(0xd0), blockAt: b.readUInt32LE(0xd4),
        named: b.readUInt32LE(0xec), namedAt: b.readUInt32LE(0xf0),
    };
}

// Open files, the least used closed first: the game has 2105 packages.
class Files {
    constructor(most) { this.most = most; this.map = new Map(); }
    get(path) {
        let fd = this.map.get(path);
        if (fd !== undefined) { this.map.delete(path); this.map.set(path, fd); return fd; }
        fd = openSync(path, "r");
        this.map.set(path, fd);
        if (this.map.size > this.most) { const [old, was] = this.map.entries().next().value; this.map.delete(old); closeSync(was); }
        return fd;
    }
    close(path) { const fd = this.map.get(path); if (fd !== undefined) { this.map.delete(path); closeSync(fd); } }
}
const files = new Files(240);

export class Package {
    constructor(path) {
        this.path = path;
        this.opened = new Set([path]);
        const fd = files.get(path), h = this.head = header(readAt(fd, 0, HEADER), path);
        this.entryTable = readAt(fd, h.entryAt, h.entries * 16);
        this.blockTable = readAt(fd, h.blockAt, h.blocks * 32);
    }

    // The file of one generation: the newest is this package's own.
    file(patch) {
        const path = patch === undefined || patch === this.head.patch ? this.path : this.path.replace(/_\d+\.pkg$/i, `_${patch}.pkg`);
        this.opened.add(path);
        return files.get(path);
    }

    get count() { return this.head.entries; }

    entry(i) {
        const t = this.entryTable, lo = t.readUInt32LE(16 * i + 8), hi = t.readUInt32LE(16 * i + 12);
        return {
            cls: t.readUInt32LE(16 * i), type: t.readUInt16LE(16 * i + 4), info: t.readUInt32LE(16 * i + 4),
            block: lo & 0x3fff, offset: ((lo >>> 14) & 0x3fff) << 4, size: ((lo >>> 28) | (hi << 4)) & 0x3fffffff,
        };
    }

    blockInfo(i) {
        const t = this.blockTable, at = 32 * i;
        return { offset: t.readUInt32LE(at), size: t.readUInt32LE(at + 4), patch: t.readUInt16LE(at + 8), flags: t.readUInt16LE(at + 10) };
    }

    readBlock(i, cache) {
        const key = `${this.head.id}:${this.head.language}:${i}`, hit = cache?.get(key);
        if (hit) return hit;
        const b = this.blockInfo(i), raw = readAt(this.file(b.patch), b.offset, b.size);
        let data = raw;
        if (b.flags & 1) {
            const out = oodle(raw, BLOCK);
            data = Buffer.from(out.buffer, out.byteOffset, out.byteLength);
        }
        cache?.set(key, data);
        return data;
    }

    readEntry(i, cache) {
        const e = this.entry(i), out = Buffer.allocUnsafe(e.size);
        let block = e.block, at = e.offset, done = 0;
        while (done < e.size) {
            const data = this.readBlock(block, cache), take = Math.min(data.length - at, e.size - done);
            if (take <= 0) throw new Error(`entry ${i} of ${basename(this.path)} runs past block ${block}`);
            data.copy(out, done, at, at + take);
            done += take;
            block += 1;
            at = 0;
        }
        return out;
    }

    namedTags() {
        const h = this.head;
        if (!h.named) return [];
        const t = readAt(this.file(), h.namedAt, h.named * 68), out = [];
        for (let i = 0; i < h.named; i++) {
            const at = 68 * i, end = t.indexOf(0, at + 8);
            out.push({ tag: t.readUInt32LE(at), cls: t.readUInt32LE(at + 4), name: t.toString("latin1", at + 8, Math.min(end < 0 ? at + 68 : end, at + 68)) });
        }
        return out;
    }

    close() {
        for (const path of this.opened) files.close(path);
        this.opened.clear();
    }
}

class Recent {
    constructor(size) { this.size = size; this.map = new Map(); }
    get(k) {
        const v = this.map.get(k);
        if (v !== undefined) { this.map.delete(k); this.map.set(k, v); }
        return v;
    }
    set(k, v) {
        this.map.set(k, v);
        if (this.map.size > this.size) this.map.delete(this.map.keys().next().value);
    }
}

// All packages of a folder. Reading 2105 headers takes a while on a cold disk, so the list is kept in
// `index` (a file outside the game) and trusted while the folder's file list is the same.
export class PackageSet {
    constructor(dir, { index, blocks = 48 } = {}) {
        this.dir = dir;
        this.cache = new Recent(blocks);
        this.open = new Map();
        const names = readdirSync(dir).filter(n => /_\d+\.pkg$/i.test(n)).sort();
        const stamp = names.length + ":" + fnv1(names.join("|"));
        let known;
        if (index && existsSync(index)) {
            try { known = JSON.parse(readFileSync(index, "utf8")); } catch { known = undefined; }
        }
        if (known?.stamp !== stamp) {
            known = { stamp, packages: {} };
            for (const name of names) {
                const path = join(dir, name), fd = openSync(path, "r");
                let h;
                try { h = header(readAt(fd, 0, HEADER), path); } finally { closeSync(fd); }
                if (h.language > 1) continue;       // 0 none, 1 English
                const have = known.packages[h.id];
                if (!have || h.patch >= have.patch) known.packages[h.id] = { name, patch: h.patch };
            }
            if (index) {
                mkdirSync(dirname(index), { recursive: true });
                writeFileSync(index, JSON.stringify(known));
            }
        }
        this.packages = known.packages;
        this.stamp = stamp;
    }

    ids() { return Object.keys(this.packages).map(Number).sort((a, b) => a - b); }
    has(id) { return Object.hasOwn(this.packages, id); }

    package(id) {
        let p = this.open.get(id);
        if (!p && this.has(id)) {
            p = new Package(join(this.dir, this.packages[id].name));
            this.open.set(id, p);
        }
        return p;
    }

    info(tag) {
        const p = tag >>> 0 >= 0x80800000 && tag !== EMPTY ? this.package(packageOf(tag)) : undefined, i = entryOf(tag);
        return p && i < p.count ? p.entry(i) : undefined;
    }

    // A tag's bytes, or undefined where there is none.
    tag(tag) {
        const p = tag >>> 0 >= 0x80800000 && tag !== EMPTY ? this.package(packageOf(tag)) : undefined, i = entryOf(tag);
        if (!p || i >= p.count || !p.entry(i).size) return undefined;
        return p.readEntry(i, this.cache);
    }

    *ofClass(cls, ids = this.ids()) {
        for (const id of ids) {
            const p = this.package(id);
            for (let i = 0; i < p.count; i++) if (p.entryTable.readUInt32LE(16 * i) === cls >>> 0) yield tagOf(id, i);
        }
    }

    close() { for (const p of this.open.values()) p.close(); this.open.clear(); }
}

// ---- the shapes tags are made of ----

const i64 = (d, at) => Number(d.readBigInt64LE(at));

// A list field { u64 count, i64 offset from itself }: { count, at (first element), cls } or undefined.
export function list(d, at) {
    if (at + 16 > d.length) return undefined;
    const count = i64(d, at);
    if (count <= 0) return undefined;
    const head = at + 8 + i64(d, at + 8);
    if (head < 4 || head + 16 > d.length || d.readUInt32LE(head - 4) !== BLOCK_MARK) return undefined;
    return { count, at: head + 16, cls: d.readUInt32LE(head + 8), head };
}

// A struct field { i64 offset from itself }: { at, cls } or undefined.
export function pointer(d, at) {
    const rel = i64(d, at);
    if (!rel) return undefined;
    const to = at + rel;
    return to >= 4 && to < d.length ? { at: to, cls: d.readUInt32LE(to - 4) } : undefined;
}

export function string(d, at) {
    const rel = i64(d, at);
    if (!rel) return "";
    const from = at + rel, end = d.indexOf(0, from);
    return d.toString("latin1", from, end < 0 ? d.length : end);
}

export const floats = (d, at, n) => Array.from({ length: n }, (_, i) => d.readFloatLE(at + 4 * i));
export const rowRef = (d, at) => {
    const bundle = d.readUInt32LE(at);
    return bundle === NO_NAME || bundle === EMPTY || !bundle ? undefined : { bundle, type: d.readUInt8(at + 4), index: d.readUInt16LE(at + 6) };
};
