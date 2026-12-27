// SPDX-License-Identifier: GPL-2.0-or-later
// Who of you and the bots carries a thing, and who used one. The raid's scripts ask it ("who took this Relic": only he may put it down), and none of the
// bots has a console of his own that would report what he uses. So:
// - a thing the client reports taken is that bot's who was sent for it and stands at it (bot-poses.json "fetch"), unless you stand nearer; the
//   scripts know a bot by the key the lab gives him, 0xCB0B00000000000N (its bytes in the order they go over the wire)
// - what a bot used (he stood before it and held the button: bot-poses.json "uses") is reported as his console would: an interaction with no name
import { existsSync, readFileSync } from "node:fs";

const REACH = 12;                                                      // m from the place a thing lies at (a bot takes it in a leap and is on)
export const botKey = (i) => `${Number(i).toString(16).padStart(2, "0")}00000000000bcb`;
export const botOf = (key) => (/^[0-9a-f]{2}0{10}0bcb$/.test(String(key)) ? Number.parseInt(String(key).slice(0, 2), 16) : undefined);
const far = (a, b) => (a && b ? Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) : Infinity);

export function makeHands({ note = () => {}, since = Date.now() / 1000 } = {}) {
    const names = new Map(), owner = new Map();                       // "bundle:index" -> the object's name; -> the bot that has it
    let places = {}, world, said = since;                             // (uses older than this session are nobody's)
    return {
        load(name, exportFile, placesFile) {
            names.clear(); owner.clear(); world = name; places = {};
            if (!existsSync(exportFile) || !existsSync(placesFile)) return;
            places = JSON.parse(readFileSync(placesFile, "utf8")).objects ?? {};
            for (const b of JSON.parse(readFileSync(exportFile, "utf8")).bundles ?? []) for (const r of b.rows ?? []) {
                const at = `${b.bundle >>> 0}:${r.typeIndex}`;
                if (r.typeId === 4) names.set(at, r.name);
            }
        },
        // What the scripts take away or make anew is in nobody's hands (the client says nothing of it then).
        rows(msg) {
            for (const c of msg.changes ?? []) {
                const at = c.item && `${c.item.bundle >>> 0}:${c.item.typeIndex}`;
                if (c.kind === "object" && at && !c.state?.present) owner.delete(at);
            }
        },
        // The client's report about a thing in somebody's hands: whose key goes on with it.
        held(msg, poses) {
            const at = `${msg.bundle >>> 0}:${msg.type_index}`, name = names.get(at);
            if (!msg.held) { owner.delete(at); return msg; }
            if (!name || !poses || (poses.world && poses.world !== world)) return msg;
            let bot = owner.get(at);
            if (bot === undefined) {
                const spot = places[name];
                const sent = Object.entries(poses.fetch ?? {}).filter(([, n]) => n === name).map(([i]) => [far(poses.poses?.[i], spot), i]).sort((a, b) => a[0] - b[0])[0];
                if (!sent || (spot && (sent[0] > REACH || far(poses.you, spot) < sent[0]))) return msg;
                owner.set(at, bot = sent[1]);
                note(`# hands: ${name} is bot ${bot}'s`);
            }
            return { ...msg, key: botKey(bot) };
        },
        // Once a tick: what the bots used since the last one.
        uses(poses) {
            if (!poses || (poses.world && poses.world !== world)) return [];
            const now = (poses.uses ?? []).filter(([t]) => t > said);
            if (now.length) said = Math.max(...now.map(([t]) => t));
            return now.map(([, bot, name]) => { note(`# hands: bot ${bot} uses ${name}`); return { type: "interaction", names: [], key: botKey(bot) }; });
        },
    };
}
