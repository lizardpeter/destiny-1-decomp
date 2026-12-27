// SPDX-License-Identifier: GPL-2.0-or-later
// Reads along in a file that grows: every call of the returned function gives the whole lines added since the last one.
import { closeSync, existsSync, openSync, readSync, statSync } from "node:fs";

export function follow(path) {
    let at = 0, rest = Buffer.alloc(0);
    const chunk = Buffer.alloc(65536);
    return () => {
        if (!existsSync(path)) return [];
        const parts = [rest];
        try {
            const size = statSync(path).size;
            if (size < at) { at = 0; parts.length = 0; }
            if (size === at) return [];
            if (size - at > 4e6) { at = size - 65536; parts.length = 0; }       // far behind: only the end matters
            const f = openSync(path, "r");
            try { while (at < size) { const n = readSync(f, chunk, 0, chunk.length, at); if (!n) break; at += n; parts.push(Buffer.from(chunk.subarray(0, n))); } } finally { closeSync(f); }
        } catch { return []; }
        const all = Buffer.concat(parts), end = all.lastIndexOf(10) + 1;
        rest = Buffer.from(all.subarray(end));
        return end ? all.toString("utf8", 0, end - 1).split("\n") : [];
    };
}

// Where the player of this PC is and what they press, from the emulator's own play trace:
// S t frame ft btn lx ly rx ry l2 r2 act mdx mdy x y z yaw (t in ms, btn and act in hex, "-" for what it does not know)
export function player(path) {
    const trace = follow(path);
    let last, seen = 0, looked = 0;
    return () => {
        if (Date.now() - looked >= 60) {
            looked = Date.now();
            for (const l of trace()) {
                if (l[0] !== "S") continue;
                const f = l.trim().split(/\s+/), at = f.slice(14, 17).map(Number);
                if (at.length === 3 && at.every(Number.isFinite)) { last = { position: at, yaw: Number(f[17]) || 0, buttons: parseInt(f[4], 16) || 0, actions: parseInt(f[11], 16) || 0, at: (Number(f[1]) || 0) / 1000 }; seen = Date.now(); }
            }
        }
        return Date.now() - seen < 4000 ? last : undefined;
    };
}
