// SPDX-License-Identifier: GPL-2.0-or-later
// Other words for texts the game has: names of weapons, enemies, places, modes, anything it shows. A creation says which text
// becomes which ({ from, to }); every place of the game with that text (spaces at its ends aside) gets the new one, in the copies its session is
// started with (changes.mjs). Nothing else of the item, the enemy or the place changes. English only, as everything Forge reads.
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { EMPTY, list, packageOf } from "./pkg.mjs";
import { replaceable, textBytes } from "./content.mjs";
import { STRINGS, textAt } from "./strings.mjs";

const VERSION = 2;
// What the client reads before anything else, in packages the game never patches: tens of megabytes each, for the words of its first screens.
const FIXED = /_unp(?:atchable|\d+)_\d+\.pkg$/i;

// Map(text -> [[tag of the English texts, place in it]]) of all that can be replaced: texts in one piece. The others are put together
// from pieces with a number or a button between them, and would lose those.
export function findTexts(set) {
    const out = new Map(), seen = new Set();
    for (const t of set.ofClass(STRINGS)) {
        const box = set.tag(t), english = box?.length >= 0x1c ? box.readUInt32LE(0x18) : EMPTY;
        if (english === EMPTY || seen.has(english) || FIXED.test(set.packages[packageOf(english)]?.name ?? "")) continue;
        seen.add(english);
        const d = set.tag(english), defs = d && list(d, 0x48);
        if (!defs) continue;
        for (const i of replaceable(d)) {
            if (Number(d.readBigInt64LE(defs.at + 0x10 * i + 8)) !== 1) continue;
            const text = textAt(d, defs, i).trim();
            if (!text) continue;
            if (!out.has(text)) out.set(text, []);
            out.get(text).push([english, i]);
        }
    }
    return out;
}

// The same, kept in the cache on this PC (a second or two to make).
let kept;
export function texts(set, cache) {
    const stamp = `${VERSION}:${set.stamp}`, path = join(cache, "texts.json");
    if (kept?.stamp === stamp) return kept.map;
    let rows;
    if (existsSync(path)) { try { const c = JSON.parse(readFileSync(path, "utf8")); if (c.stamp === stamp) rows = c.rows; } catch { /* made again */ } }
    if (!rows) { rows = [...findTexts(set)]; mkdirSync(cache, { recursive: true }); writeFileSync(path, JSON.stringify({ stamp, rows })); }
    kept = { stamp, map: new Map(rows) };
    return kept.map;
}

// The texts with these letters in them, the likeliest first: [{ text, places }].
export function search(map, words, most = 40) {
    const q = words.trim().toLowerCase(), hits = [];
    if (q.length < 2) return [];
    for (const [text, at] of map) {
        const t = text.toLowerCase(), k = t.indexOf(q);
        if (k >= 0) hits.push([t === q ? 0 : k === 0 ? 1 : /\W/.test(t[k - 1]) ? 2 : 3, text.length, text, at.length]);
    }
    return hits.sort((a, b) => a[0] - b[0] || a[1] - b[1] || (a[2] < b[2] ? -1 : 1)).slice(0, most).map(([, , text, places]) => ({ text, places }));
}

// Puts the new words of a creation in. Says how many places got one, and which texts this game does not have.
export function putNames(ch, names, map) {
    const edits = new Map(), missing = [];
    let places = 0;
    for (const { from, to } of names ?? []) {
        if (!from || !to?.trim() || from === to) continue;
        const at = map.get(from.trim());
        if (!at) { missing.push(from); continue; }
        for (const [tag, i] of at) { if (!edits.has(tag)) edits.set(tag, new Map()); edits.get(tag).set(i, [from.trim(), to.trim()]); }
    }
    for (const [tag, wanted] of edits) {
        // The words of the creation's own objectives may stand here already: those stay.
        const d = ch.tag(tag), defs = list(d, 0x48), own = new Map([...wanted].filter(([i, [from]]) => textAt(d, defs, i).trim() === from).map(([i, [, to]]) => [i, to]));
        if (own.size) ch.put(tag, textBytes(d, own));
        places += own.size;
    }
    return { places, missing };
}
