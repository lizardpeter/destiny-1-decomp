// SPDX-License-Identifier: GPL-2.0-or-later
// A template (an "entity": an enemy, a crate, a chest, a capture zone) as its tag describes it: the parts it is made
// of, the name the game gives it and its model.
import { EMPTY, NO_NAME, floats, list, pointer } from "./pkg.mjs";

export const ENTITY = 0x80800734, RESOURCE = 0x80800861;
export const PART = { model: 0x80801a80, physics: 0x80801a79, skeleton: 0x808006bd, name: 0x808013e3, title: 0x8080209b, children: 0x80802663 };

export function entity(set, tag) {
    const d = set.tag(tag);
    if (!d || set.info(tag).cls !== ENTITY) return undefined;
    const l = list(d, 0x20), parts = [];
    for (let i = 0; i < (l?.count ?? 0); i++) {
        const t = d.readUInt32LE(l.at + 0xc * i), info = t !== EMPTY && t !== 0 ? set.info(t) : undefined;
        if (!info) continue;
        if (info.cls !== RESOURCE) { parts.push({ tag: t, cls: info.cls }); continue; }
        const r = set.tag(t);
        if (!r || r.length < 0x20) continue;
        parts.push({ tag: t, cls: info.cls, d: r, kind: pointer(r, 0x10), data: pointer(r, 0x18) });
    }
    return { tag, parts };
}

// The hashes of the names it may go by, the best first: its own title, then the kind of character it is.
export function nameHashes(set, e) {
    const title = [], general = [], good = h => h && h !== EMPTY && h !== NO_NAME;
    for (const p of e.parts) {
        if (p.kind?.cls === PART.title && p.data) { const h = p.d.readUInt32LE(p.data.at + 0x114); if (good(h)) title.push(h); }
        if (p.kind?.cls === PART.name && p.data) { const t = set.tag(p.d.readUInt32LE(p.data.at + 0x278)), h = t && t.length >= 0x10 ? t.readUInt32LE(0xc) : 0; if (good(h)) general.push(h); }
    }
    return [...title, ...general];
}
export const modelTag = e => { for (const k of [PART.model, PART.physics]) for (const p of e.parts) if (p.kind?.cls === k && p.data) { const t = p.d.readUInt32LE(p.data.at + 0x15c); if (t !== EMPTY && t !== 0) return { tag: t, part: p }; } return undefined; };
