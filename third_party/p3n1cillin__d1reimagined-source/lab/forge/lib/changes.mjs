// SPDX-License-Identifier: GPL-2.0-or-later
// Tags that are different for one play session. They are written into copies of the package files that hold them (the
// newest generation of each, which are small), in a folder beside the game that the emulator reads first. The game's
// own files are only ever read.
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { basename, join } from "node:path";
import { BLOCK, entryOf, hex, packageOf } from "./pkg.mjs";

const PAGE = 0x800, sha1 = b => createHash("sha1").update(b).digest();
const up = (n, to) => Math.ceil(n / to) * to;

export class Changes {
    constructor(set) { this.set = set; this.tags = new Map(); }

    get size() { return this.tags.size; }
    // A tag's bytes as they stand now.
    tag(t) { return this.tags.get(t >>> 0) ?? this.set.tag(t); }
    info(t) { const i = this.set.info(t), d = this.tags.get(t >>> 0); return i && d ? { ...i, size: d.length } : i; }
    // A copy to write into. It counts as changed from here on.
    edit(t) { const d = this.tags.get(t >>> 0) ?? Buffer.from(this.set.tag(t) ?? missing(t)); this.tags.set(t >>> 0, d); return d; }
    // Other bytes for a tag the game has. A new tag would never be loaded, so there is no way to add one.
    put(t, bytes) { if (!this.set.info(t)?.size) missing(t); this.tags.set(t >>> 0, bytes); }

    // Writes the package files into `dir`: [{ name, package, tags, size }].
    write(dir) {
        const byPackage = new Map(), out = [];
        for (const [t, d] of this.tags) { const id = packageOf(t); if (!byPackage.has(id)) byPackage.set(id, new Map()); byPackage.get(id).set(entryOf(t), d); }
        if (byPackage.size) mkdirSync(dir, { recursive: true });
        for (const [id, changed] of byPackage) {
            const p = this.set.package(id), name = basename(p.path), bytes = rebuilt(p, changed);
            writeFileSync(join(dir, name), bytes);
            out.push({ name, package: id, tags: changed.size, size: bytes.length });
        }
        return out;
    }
}
const missing = t => { throw new Error(`${hex(t)} is not in the game.`); };

// A package file with some of its entries replaced: the same header and tables, the blocks this generation already had
// and new blocks for the new bytes. Blocks of older generations stay where they are, in the game's own files.
export function rebuilt(p, changed) {
    const raw = readFileSync(p.path), h = p.head;
    if (h.namedAt > h.entryAt && h.named) throw new Error(`${basename(p.path)} is laid out in a way this version cannot write.`);
    const entries = Buffer.from(raw.subarray(h.entryAt, h.entryAt + 16 * h.entries)), fresh = [];
    let open = [], fill = 0;
    const close = () => { if (fill) fresh.push(Buffer.concat(open, fill)); open = []; fill = 0; };
    const place = (i, size) => entries.writeBigUInt64LE(BigInt(h.blocks + fresh.length) | (BigInt(fill >>> 4) << 14n) | (BigInt(size) << 28n), 16 * i + 8);
    for (const [i, d] of [...changed].sort((a, b) => a[0] - b[0])) {
        const room = up(d.length, 16);
        if (fill + room > BLOCK) close();
        place(i, d.length);
        if (room > BLOCK) { for (let at = 0; at < d.length; at += BLOCK) fresh.push(Buffer.from(d.subarray(at, at + BLOCK))); continue; }
        open.push(d, Buffer.alloc(room - d.length));
        fill += room;
    }
    close();

    const count = h.blocks + fresh.length, blockAt = up(h.entryAt + entries.length, PAGE), dataAt = up(blockAt + 32 * count, PAGE), table = Buffer.alloc(32 * count), data = [];
    raw.copy(table, 0, h.blockAt, h.blockAt + 32 * h.blocks);
    let at = dataAt;
    const add = b => { const from = at, size = up(b.length, PAGE); data.push(b, Buffer.alloc(size - b.length)); at += size; return from; };
    for (let i = 0; i < h.blocks; i++) { const b = p.blockInfo(i); if (b.patch === h.patch) table.writeUInt32LE(add(raw.subarray(b.offset, b.offset + b.size)), 32 * i); }
    fresh.forEach((b, k) => {
        const rec = 32 * (h.blocks + k);
        table.writeUInt32LE(add(b), rec);
        table.writeUInt32LE(b.length, rec + 4);
        table.writeUInt16LE(h.patch, rec + 8);
        sha1(b).copy(table, rec + 12);
    });
    const front = Buffer.alloc(dataAt);
    raw.copy(front, 0, 0, h.entryAt);
    entries.copy(front, h.entryAt);
    table.copy(front, blockAt);
    sha1(entries).copy(front, 0xbc);
    front.writeUInt32LE(count, 0xd0);
    front.writeUInt32LE(blockAt, 0xd4);
    sha1(table).copy(front, 0xd8);
    front.writeUInt32LE(at, 0x13c);
    return Buffer.concat([front, ...data], at);
}
