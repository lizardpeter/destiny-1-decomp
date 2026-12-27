// SPDX-License-Identifier: GPL-2.0-or-later
// Stands between the project's activity host and its script host while a creation runs. Everything the two say to each
// other passes through unchanged, except for the rows Forge made up itself (story.mjs): the relay counts for those, from
// where the player stands and what they press, and the game never hears of them. It also writes down what happens, for
// the captions over the game and for the editor.
import { inZone } from "../web/shared/format.mjs";
import { fnv1 } from "./pkg.mjs";
import { OWN_ROWS, STAGE } from "./story.mjs";

const SQUARE = 0x8000, MOUSE = 1 << 12;
const own = item => item && (item.typeIndex >= OWN_ROWS || item.bundle === STAGE);

export class Relay {
    // sidecar: the project's Sidecar class. plan: story.mjs. write: a message for the host. tell: what happened, for people.
    // player(): { position: [x, y, z], buttons, actions, at } or undefined, at in seconds of any steady clock.
    constructor({ Sidecar, env, plan, write, tell = () => {}, player = () => undefined, logLua = true }) {
        Object.assign(this, { plan, write, tell, player });
        this.side = new Sidecar({ env, logLua, write: m => this.fromScripts(m) });
        this.reset();
    }

    reset() {
        this.counts = new Map();    // our monitors: what each one counts now
        this.told = new Map();      // and what the scripts were told
        this.wanted = new Map();    // spots something waits for -> how many wait there
        this.hidden = new Set((this.plan.spots ?? []).filter(s => s.hidden).map(s => s.id));
        this.held = this.near = undefined;
        this.deaths = 0;
        this.ticks = 0;
        this.over = false;
        this.back = this.life = undefined;
    }
    get now() { return this.side.session?.runtime?.now ?? 0; }

    // One line from the host. False once the stream should end.
    async line(text) {
        let m;
        try { m = JSON.parse(text); } catch { return this.side.line(text); }
        if (m.type === "hello") this.reset();
        if (!await this.side.line(text)) return false;
        if (m.type === "player_died") { this.deaths++; this.score(); }
        if (m.type === "hard_wipe") { this.afresh(); this.tell({ type: "wipe" }); }
        if (m.type === "tick") for (const [i, n] of this.watch()) await this.side.line(JSON.stringify({ type: "player_monitor", bundle: this.plan.root, type_index: i, count: n }));
        return true;
    }

    // A part begins (again): nothing was used or skipped in it yet, and everything is told once more.
    afresh() { this.deaths = 0; this.counts.clear(); this.told.clear(); this.wanted.clear(); this.held = undefined; this.leaveSpot(); }
    leaveSpot() { if (this.near) this.tell({ type: "away", id: this.near }); this.near = undefined; }

    // What our monitors count now, as far as the scripts do not know it yet: [[index, count]].
    watch() {
        const p = this.player(), s = p?.position, used = s && this.use(p);
        for (const t of this.plan.triggers) {
            if (t.kind === "zone" && s) this.counts.set(t.index, inZone(t, s) ? 1 : 0);
            if (t.kind === "deaths") this.counts.set(t.index, this.deaths);
            if (t.kind === "use" && used === t.thing) this.counts.set(t.index, (this.counts.get(t.index) ?? 0) + 1);
        }
        // Now and then all of it again: a part that has just begun may have missed it.
        if (++this.ticks % 20 === 0) for (const [i, n] of this.counts) if (n) this.told.delete(i);
        const out = [...this.counts].filter(([i, n]) => n !== (this.told.get(i) ?? 0));
        for (const [i, n] of out) this.told.set(i, n);
        return out;
    }

    // The spot whose button was held long enough now. Only a spot that something waits for answers.
    use(p) {
        const s = p.position, spot = (this.plan.spots ?? []).find(x => this.wanted.get(x.id) && !this.hidden.has(x.id) && Math.hypot(s[0] - x.position[0], s[1] - x.position[1], s[2] - x.position[2]) <= x.reach + 0.6);
        if (this.near !== spot?.id) { this.leaveSpot(); if (spot) this.tell({ type: "near", id: spot.id, prompt: spot.prompt, hold: spot.hold }); this.near = spot?.id; this.held = undefined; }
        if (!spot || !((p.buttons & SQUARE) || (p.actions & MOUSE))) { if (this.held && spot) this.tell({ type: "letgo", id: spot.id }); this.held = undefined; return undefined; }
        if (this.held === undefined) { this.held = p.at; this.tell({ type: "hold", id: spot.id }); }
        if (this.held === null || p.at - this.held < spot.hold) return undefined;
        this.held = null;       // let go before it counts again
        this.tell({ type: "used", id: spot.id });
        return spot.id;
    }

    // Lets the story go on where a step does not answer. False where nothing runs.
    skip() {
        const t = this.plan.triggers.filter(x => x.kind === "skip")[this.part ?? 0];
        if (!t || this.over) return false;
        this.counts.set(t.index, (this.counts.get(t.index) ?? 0) + 1);
        return true;
    }

    fromScripts(m) {
        if (m.type === "trace") return;
        if (m.type === "loaded") { for (const text of this.explain(m.compile_errors ?? [])) this.tell({ type: "trouble", compile: true, text }); m = { ...m, bundles: m.bundles?.filter(b => (b.bundle ?? b) !== STAGE) }; }
        else if (m.type === "ready") { if (m.unresolved?.length) this.tell({ type: "trouble", text: `Not found in the game: ${m.unresolved.map(u => u.path ?? u.name ?? JSON.stringify(u)).join(", ")}` }); }
        else if (m.type === "phase") { m = { ...m, region: this.plan.slice }; this.part = m.index; this.afresh(); this.tell({ type: "part", n: m.index + 1 }); }
        else if (m.type === "rows") {
            const pass = m.changes.filter(c => !own(c.item));
            if (!pass.length) return;
            m = { ...m, changes: pass.map(c => c.kind === "lifetime" ? this.lifetime(c) : c.kind === "object" ? this.carry(c) : c) };
        } else if (m.type === "rows_cleared") {
            m = { ...m, items: m.items.filter(i => !own(i)) };
        } else if (m.type === "activity_complete") this.tell({ type: "complete" });
        else if (m.type === "error") this.tell({ type: "trouble", text: m.text });
        else if (m.type === "log") {
            const text = m.text ?? "", said = /^lua print FORGE (\w+) ?(.*)$/.exec(text);
            if (said) { this.said(said[1], said[2]); return; }
            if (/thread .*failed/i.test(text)) this.tell({ type: "trouble", text });
            else if (!m.missing && !m.stub && !text.startsWith("lua print ")) { this.log?.(text); return; }
        }
        this.write(m);
    }

    // Compile errors ("file:line: file:line: what"), on the maker's own lines where their script is meant.
    explain(errors) {
        const all = errors.map(e => typeof e === "string" ? e : e.message ?? JSON.stringify(e)).map(text => { const m = /^(\S+?):(\d+): (?:\S+?:\d+: )?(.*)$/s.exec(text), own = this.plan.own, line = m && own?.files.includes(m[1]) ? m[2] - own.from : 0; return line > 0 && line <= own.lines ? { own: true, text: `Line ${line} of your script: ${m[3]}` } : { text }; });
        return (all.some(e => e.own) ? all.filter(e => e.own) : all).map(e => e.text);
    }

    // The line at the top of the screen in a game mode: points and lives.
    score() {
        const m = this.plan.mode;
        if (!m) return;
        const left = m.lives ? Math.max(0, m.lives - this.deaths) : undefined, points = m.score ? `${this.points ?? 0} / ${m.score}` : this.points ? String(this.points) : "";
        this.tell({ type: "score", points: this.points ?? 0, lives: left, text: points || (left === undefined ? "" : `${left} ${left === 1 ? "life" : "lives"} left`), note: points && left !== undefined ? `${left} ${left === 1 ? "life" : "lives"} left` : "" });
    }

    // An object somebody can carry says so with a command of its own, which older script hosts leave out.
    carry(change) {
        const { item, state } = change;
        return state && !state.commands && this.plan.carry?.includes(`${item.bundle}:${item.typeIndex}`) ? { ...change, state: { ...state, commands: [{ carry: true }] } } : change;
    }

    // The lifetime also says where the players come back: at the last checkpoint.
    lifetime(change) {
        this.life = change;
        return this.back ? { ...change, state: { ...change.state, respawnPoint: this.back } } : change;
    }
    comeBackAt(id) {
        const p = this.plan.checkpoints?.[id];
        if (!p || !this.plan.respawn) return;
        this.back = { sliceSet: this.plan.slice, name: fnv1(p.name) };
        if (this.life) { const { initial, ...change } = this.life; this.write({ type: "rows", changes: [this.lifetime(change)] }); }
    }

    said(word, what) {
        if (word === "say") this.tell({ type: "say", id: what, lines: this.plan.lines[what] ?? [] });
        else if (word === "want") this.wanted.set(what, (this.wanted.get(what) ?? 0) + 1);
        else if (word === "leave") { const n = (this.wanted.get(what) ?? 1) - 1; if (n > 0) this.wanted.set(what, n); else this.wanted.delete(what); }
        else if (word === "show") { this.hidden.delete(what); this.tell({ type: "show", id: what }); }
        else if (word === "hide") { this.hidden.add(what); this.tell({ type: "hide", id: what }); }
        else if (word === "step") { const s = this.plan.steps.find(x => x.id === what); this.tell({ type: "step", id: what, title: s?.title ?? "", kind: s?.kind, shown: s?.shown }); }
        else if (word === "score") { this.points = Number(what) || 0; this.score(); }
        else if (word === "tell") { const at = what.indexOf(": "), text = what.slice(at + 2).slice(0, 240); this.tell({ type: "say", id: "script", lines: [{ who: what.slice(0, Math.max(0, at)), text, seconds: Math.max(2, Math.min(12, 1 + text.length / 15)) }] }); }
        else if (word === "big") this.tell({ type: "big", text: what.slice(0, 80), seconds: 4 });
        else if (word === "won" || word === "lost_it") this.tell({ type: "big", id: word === "won" ? "won" : "lost", text: word === "won" ? "Victory" : "Defeat", note: this.plan.mode?.score ? `${this.points ?? 0} points` : "", seconds: 6 });
        else if (word === "clock") this.tell({ type: "clock", seconds: Number(what) || 0 });
        else { if (word === "checkpoint") this.comeBackAt(what); this.tell({ type: word, id: what || undefined }); }
        if (word === "end") this.over = true;
    }
}
