// SPDX-License-Identifier: GPL-2.0-or-later
// The game's English texts, by hash: a "localized strings" tag is a sorted list of hashes and a data tag per language.
import { EMPTY, list, pointer } from "./pkg.mjs";

export const STRINGS = 0x8080035a, GLOBALS = 0x80800550;

// One text of a language's data tag (`defs`: its list at 0x48), its pieces put together; "" where it cannot be read.
export function textAt(d, defs, i) {
    const at = defs.at + 0x10 * i, n = Number(d.readBigInt64LE(at + 8)), first = at + Number(d.readBigInt64LE(at));
    let text = "";
    for (let p = 0; p < n; p++) {
        const part = first + 0x20 * p, chars = part + 8 + Number(d.readBigInt64LE(part + 8)), length = d.readUInt16LE(part + 0x14), shift = d.readUInt16LE(part + 0x18);
        if (chars < 0 || chars + length > d.length) return "";
        const raw = Buffer.from(d.subarray(chars, chars + length));
        if (shift) for (let k = 0; k < raw.length; k++) raw[k] = (raw[k] + shift) & 0xff;
        const wide = raw.toString("utf8");
        text += wide.includes("\ufffd") ? raw.toString("latin1") : wide;
    }
    return text;
}

// Map(hash -> text) of one localized strings tag.
export function strings(set, tag) {
    const d = set.tag(tag), out = new Map();
    if (!d || set.info(tag).cls !== STRINGS) return out;
    const hashes = list(d, 8), dataTag = d.readUInt32LE(0x18), s = dataTag !== EMPTY ? set.tag(dataTag) : undefined, defs = s && list(s, 0x48);
    for (let i = 0; i < Math.min(hashes?.count ?? 0, defs?.count ?? 0); i++) {
        const text = textAt(s, defs, i);
        if (text) out.set(hashes.at + 4 * i < d.length ? d.readUInt32LE(hashes.at + 4 * i) : 0, text);
    }
    return out;
}

// The names of characters (and the texts activities share), as the game itself shows them.
export function globalStrings(set) {
    const out = { characters: new Map(), activities: new Map() };
    for (const tag of set.ofClass(GLOBALS)) {
        const d = set.tag(tag);
        if (!d || d.length < 0xec) continue;
        for (const [k, at] of [["activities", 0x68], ["characters", 0xe8]]) for (const [h, t] of strings(set, d.readUInt32LE(at))) if (!out[k].has(h)) out[k].set(h, t);
    }
    return out;
}
