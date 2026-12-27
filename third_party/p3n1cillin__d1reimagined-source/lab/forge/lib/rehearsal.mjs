// SPDX-License-Identifier: GPL-2.0-or-later
// The test run: plays a creation from start to end without the game, in a few seconds. The scripts run in the project's
// own script host through the same relay as in the game; only the game is made up: a Guardian who walks to where the
// story wants them, and squads that stand for a while and then fall. It shows whether the story holds together, not
// how it feels.
import { Relay } from "./relay.mjs";

const HZ = 10, PACE = 6.5, FALL = 1.1;      // metres a second; seconds between two kills
const away = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], (a[2] - b[2]) / 2);

// Sidecar and env as for the relay. start: where the player comes in. falls: let everybody die once in every part, to see
// that it starts over. deaths: the player dies every so many seconds. Returns { ok, seconds, events: [{ at, ...}], trouble, quiet }.
export async function rehearse({ Sidecar, env, plan, creation, start, world, falls = false, deaths = 0, limit = 5400, progress = () => {} }) {
    const events = [], out = [], thing = id => creation.things.find(t => t.id === id), squads = new Map();
    let tick = 0, at = [...start], buttons = 0, ended = false, finished = false, step, stuck = 0, fatal, part = 0, back = [...start];
    const fallen = new Set();
    const now = () => tick / HZ, note = e => { events.push({ at: Math.round(now() * 10) / 10, ...e }); if (e.type === "step") { step = e.id; stuck = tick; } if (e.type === "end") finished = true; if (e.compile) fatal = true; if (e.type === "part") part = e.n; if (e.type === "checkpoint") back = [...(thing(e.id)?.position ?? back)]; };
    const relay = new Relay({ Sidecar, env, plan, logLua: true, write: m => out.push(m), tell: note, player: () => ({ position: at, buttons, actions: 0, at: now() }) });
    const send = async m => { await relay.line(JSON.stringify(m)); await hear(); };
    const owner = new Map(plan.squads.flatMap(s => s.rows.map(r => [`${r.bundle}:${r.index}`, s.id])));

    // What the game would do with what it is told.
    async function hear() {
        for (const m of out.splice(0)) {
            if (m.type === "error") { note({ type: "trouble", text: m.text }); if (m.fatal) fatal = true; }
            if (m.type === "ended") ended = true;
            if (m.type === "rows_cleared") for (const i of m.items) squads.delete(`${i.bundle}:${i.typeIndex}`);
            if (m.type !== "rows") continue;
            for (const c of m.changes) if (c.kind === "squad") {
                const k = `${c.item.bundle}:${c.item.typeIndex}`, asked = (c.state.roster ?? [c.state.bodies ?? 0]).reduce((n, v) => n + v, 0);
                let q = squads.get(k);
                if (!q) squads.set(k, (q = { item: c.item, id: owner.get(k), asked: 0, up: 0, due: 0, next: 0, said: undefined }));
                if (asked > q.asked) { q.due += asked - q.asked; q.next = tick + HZ; }
                if (asked < q.asked) { q.up = 0; q.due = 0; }
                q.asked = asked;
            }
        }
    }
    const standing = () => [...squads.values()].filter(q => q.up > 0);

    // Where the Guardian wants to be now.
    const wish = () => {
        const s = creation.steps.find(x => x.id === step), want = s?.kind === "reach" ? thing(s.zone) : s?.kind === "use" ? thing(s.device) : undefined, foe = standing()[0];
        if (foe && (!want || away(at, want.position) > 40)) return { to: thing(foe.id)?.position ?? at, near: 14, fight: true };
        return want ? { to: want.position, near: 0.4, use: s.kind === "use" } : { to: at, near: 1 };
    };

    await send({ type: "hello", proto: 1, build: "56578", activity: world, log: "lua" });
    if (!relay.side.session || fatal) return { ok: false, seconds: 0, events, trouble: events.filter(e => e.type === "trouble").map(e => e.text), quiet: { rules: [], squads: [] } };
    await send({ type: "players", players: [{ key: "1", slot: 0, team: 0, ready: false }] });
    await send({ type: "start" });
    await send({ type: "player_spawned", key: "1" });
    while (!ended && !fatal && tick < limit * HZ) {
        tick++;
        const w = wish(), d = away(at, w.to);
        if (d > w.near) { const go = Math.min(1, PACE / HZ / Math.max(d, 0.01)); at = at.map((v, k) => v + (w.to[k] - v) * go); }
        buttons = w.use && d < 1.5 ? 0x8000 : 0;
        for (const q of squads.values()) {
            if (q.due && tick >= q.next) { q.up += q.due; q.due = 0; q.next = tick + 2 * HZ; }
            else if (q.up && tick >= q.next && (standing()[0] === q || Math.random() < 0.3) && away(at, thing(q.id)?.position ?? at) < 60) { q.up--; q.next = tick + Math.round(FALL * HZ * (0.6 + Math.random() * 0.8)); await send({ type: "incident", name: "any_kill", key: "1" }); }
            if (q.said !== q.up) { q.said = q.up; await send({ type: "squad_alive", bundle: q.item.bundle, type_index: q.item.typeIndex, count: q.up }); }
        }
        if (deaths && tick % (deaths * HZ) === 0) { await send({ type: "player_died", key: "1" }); await send({ type: "player_spawned", key: "1" }); }
        if (falls && !fallen.has(part) && tick - stuck > 6 * HZ && standing().length) {
            fallen.add(part);
            await send({ type: "player_died", key: "1" });
            squads.clear();
            await send({ type: "hard_wipe" });
            at = [...back];
            await send({ type: "player_spawned", key: "1" });
        }
        await send({ type: "tick", now: tick });
        if (tick % 200 === 0) { progress(now(), step); if (tick - stuck > 600 * HZ) { const s = creation.steps.find(x => x.id === step); note({ type: "trouble", step, text: `"${s?.title ?? "The story"}" did not end in ten minutes.` }); if (!relay.skip()) break; stuck = tick; } }
    }
    const heard = new Set(events.filter(e => e.type === "rule").map(e => e.id)), brought = new Set(events.filter(e => e.type === "bring").map(e => e.id));
    return { ok: finished && ended && !events.some(e => e.type === "trouble"), finished, seconds: Math.round(now()), events, trouble: events.filter(e => e.type === "trouble").map(e => e.text),
        quiet: { rules: creation.rules.filter(r => r.then.length && !heard.has(r.id)).map(r => r.id), squads: creation.things.filter(t => t.type === "squad" && !brought.has(t.id)).map(t => t.id) } };
}
