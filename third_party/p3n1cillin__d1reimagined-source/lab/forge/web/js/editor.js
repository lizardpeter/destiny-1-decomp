// SPDX-License-Identifier: GPL-2.0-or-later
// The editor: the level in the middle, what can be placed on the left, what is picked on the right, the story below.
import { add, dialog, fill, get, h, icon, listed, menu, plural, post, tell } from "./dom.js";
import { Store } from "./store.js";
import { Palette } from "./palette.js";
import { Inspector } from "./inspector.js";
import { Story } from "./story.js";
import { middle, saveFile } from "./home.js";
import { KINDS, THINGS, bodies, check, clone, forget, formation, newCreation, newId, quaternion, sidesOf, thing, versus, yawOf } from "../shared/format.mjs";

export class Editor {
    constructor(host, view, { doc, catalog, leave, sample }) {
        this.host = host; this.view = view; this.catalog = catalog; this.leave = leave;
        this.store = new Store(doc, { sample });
        this.area = doc.areas[0].slice;
        this.places = {};
        this.picked = new Set();
        this.palette = new Palette(this);
        this.inspector = new Inspector(this);
        this.story = new Story(this);
        this.bar = h("header.bar");
        this.hint = h("div.hint", { hidden: true });
        this.stage = h("div.stage-tools");
        host.append(...(this.parts = [this.bar, this.palette.el, this.inspector.el, this.story.el, this.stage, this.hint]));
        document.body.classList.add("editing");
        this.off = this.store.listen(what => this.changed(what));
        this.keys = e => this.key(e);
        addEventListener("keydown", this.keys);
        this.warn = e => { if (["waiting", "saving"].includes(this.store.state)) e.preventDefault(); };
        addEventListener("beforeunload", this.warn);
        window.forge = this;        // for a look from the browser's console
    }
    get doc() { return this.store.doc; }
    get place() { return this.places[this.area]; }
    get here() { return this.doc.things.filter(t => t.area === this.area); }
    get crucible() { return versus(this.doc); }

    async close() {
        await this.store.save();
        this.off();
        removeEventListener("keydown", this.keys);
        removeEventListener("beforeunload", this.warn);
        this.view.stopPlacing(); this.view.setThings([]); this.view.setLevelRows(null, false); this.view.setFightAreas(null, false);
        this.parts.forEach(p => p.remove());
        document.body.classList.remove("editing");
        this.leave();
    }

    // ---- the area on show

    async start() { this.drawBar(); this.story.draw(); this.inspector.draw(); await this.enter(this.area, true); }

    async enter(slice, first) {
        this.area = slice;
        this.busy(`Reading ${this.areaName()} from your game...`);
        try {
            const at = { world: this.doc.world, slice };
            this.places[slice] ??= await get("place", at);
            const bytes = await get("level", at);
            if (this.area !== slice) return;
            this.view.spin = null;
            this.view.setLevel(bytes);
            this.applyLook();
        } catch (e) { this.busy(null); tell(e.message, "bad", 9000); return; }
        this.busy(null);
        this.palette.draw();
        this.settle();
        this.view.sides = Object.fromEntries(sidesOf(this.doc).map(s => [s.team, s.name]));
        this.view.setThings(this.here);
        this.view.setLevelRows(this.place, this.view.show.level);
        this.view.setFightAreas(this.place, this.view.show.areas);
        const start = this.here.find(t => t.type === "start") ?? this.here[0];
        this.view.showPlace(start ? start.position : middle(this.place), start ? 20 : 42);
        this.pick([]);
        this.drawBar(); this.drawTools(); this.story.draw();
        if (first && !this.doc.things.length) this.welcome();
    }
    areaName(slice = this.area) { return this.doc.areas.find(a => a.slice === slice)?.name?.trim() ?? "the area"; }
    busy(text) { this.hint.hidden = !text; this.hint.classList.toggle("busy", Boolean(text)); if (text) fill(this.hint, text); }
    say(text) { if (text) { this.hint.hidden = false; this.hint.classList.remove("busy"); fill(this.hint, text); } else if (!this.hint.classList.contains("busy")) this.hint.hidden = true; }

    welcome() {
        tell(this.crucible ? "Click the map to look at its rules on the right. Then place where the teams begin, cover, ammo or a relic." : "Start with where your Guardians arrive, then place your first enemies.", "", 9000);
    }

    // ---- changes

    changed(what) {
        if (what === "state") return this.drawState();
        this.settle();
        this.view.sides = Object.fromEntries(sidesOf(this.doc).map(s => [s.team, s.name]));
        this.view.setThings(this.here);
        if (what === "swap") { this.picked = new Set([...this.picked].filter(id => thing(this.doc, id))); this.view.select(this.picked); if (!this.doc.areas.some(a => a.slice === this.area)) this.enter(this.doc.areas[0].slice); }
        else this.view.refreshFrames();
        this.drawBar();
        this.story.draw();
        if (what !== "quiet") this.inspector.draw(); else this.inspector.refresh?.();
    }

    // Every body of a squad stands on the ground under it, also on slopes and stairs. The heights go into the creation,
    // because only the editor knows the level's floor.
    settle() {
        if (!this.view.level) return;
        this.stood ??= new Map();
        for (const t of this.here) {
            if (t.type !== "squad" || t.points?.length) { if (t.ground) delete t.ground; continue; }
            const sign = JSON.stringify([this.area, t.position, t.yaw, t.spread, bodies(t)]);
            if (this.stood.get(t.id) === sign && t.ground) continue;
            this.stood.set(t.id, sign);
            t.ground = formation({ ...t, ground: null }).map(p => { const f = this.view.level.floor(p[0], p[1], p[2], 1.6, 6); return r(f ? f.point.z : p[2]); });
        }
    }

    pick(ids, { more } = {}) {
        const list = [ids].flat().filter(Boolean);
        if (more) for (const id of list) { if (this.picked.has(id)) this.picked.delete(id); else this.picked.add(id); }
        else this.picked = new Set(list);
        if (this.picked.size) this.story.current = null;
        this.view.select(this.picked);
        this.inspector.draw();
        this.story.draw();
    }
    goTo(id) { const t = thing(this.doc, id); if (!t) return; if (t.area !== this.area) return this.enter(t.area).then(() => { this.pick(id); this.view.focusOn(id); }); this.pick(id); this.view.focusOn(id); }

    // Starts placing: make(position, yaw) gives the new thing without id and area.
    placeNew(make, { stay = false, after } = {}) {
        this.pick([]);
        this.after = after; this.stay = stay;
        this.view.startPlacing({ make: (p, yaw) => ({ area: this.area, ...make(p, yaw) }), stay });
        this.say(h("span", {}, "Click to place it. ", h("kbd", {}, "R"), " turns it, ", h("kbd", {}, "Shift"), " places several, ", h("kbd", {}, "Esc"), " stops."));
    }
    placed(position, yaw, again) {
        const p = this.view.placing;
        if (!p) return;
        const t = { id: newId(p.make(position, yaw).type[0]), area: this.area, ...p.make(position, yaw) };
        if (t.type === "start" && !t.checkpoint) { const old = this.doc.things.find(x => x.type === "start" && !x.checkpoint); if (old) this.store.change(d => { d.things = d.things.filter(x => x.id !== old.id); }); }
        this.store.change(d => { d.things.push(t); });
        const after = this.after;
        if (!again) this.stopPlacing();
        if (!again) this.pick(t.id);
        after?.(t);
    }
    stopPlacing() { this.view.stopPlacing(); this.say(null); this.after = null; this.palette.unmark(); }

    move(id, change) {
        const t = thing(this.doc, id);
        if (!t) return;
        this.store.change(d => {
            const x = thing(d, id);
            // Points set by hand go along with their squad; the other picked things go along with this one.
            if (change.position) {
                const by = change.position.map((v, k) => v - x.position[k]);
                if (x.points) x.points = x.points.map(p => [p[0] + by[0], p[1] + by[1], p[2] + by[2], p[3]].map(r));
                if (this.picked.has(id)) for (const o of this.picked) if (o !== id) { const y = thing(d, o); if (y) { y.position = y.position.map((v, k) => r(v + by[k])); if (y.points) y.points = y.points.map(p => [r(p[0] + by[0]), r(p[1] + by[1]), r(p[2] + by[2]), p[3]]); } }
            }
            Object.assign(x, change);
        }, { merge: `move:${id}`, quiet: true });
    }

    remove(ids = [...this.picked]) {
        if (!ids.length) return;
        this.store.change(d => { d.things = d.things.filter(t => !ids.includes(t.id)); for (const id of ids) forget(d, id); });
        this.pick([]);
    }
    duplicate() {
        if (!this.picked.size) return;
        const made = [];
        this.store.change(d => { for (const id of this.picked) { const t = clone(thing(d, id)); if (t.type === "start" && !t.checkpoint) t.checkpoint = true; t.id = newId(t.type[0]); t.position = [r(t.position[0] + 2), r(t.position[1] + 2), t.position[2]]; if (t.points) t.points = t.points.map(p => [p[0] + 2, p[1] + 2, p[2], p[3]]); d.things.push(t); made.push(t.id); } });
        this.pick(made);
    }
    turn(by) {
        if (this.view.placing) return this.view.turnPlacing(by);
        if (!this.picked.size) return;
        this.store.change(d => { for (const id of this.picked) { const t = thing(d, id); if (t.rotation) t.rotation = times(quaternion((by * Math.PI) / 180), t.rotation).map(v => Math.round(v * 1e5) / 1e5); else if (t.yaw !== undefined) t.yaw = (((t.yaw + by) % 360) + 360) % 360; } }, { merge: "turn" });
        this.view.select(this.picked);
    }

    // ---- keys

    key(e) {
        if (/^(input|textarea|select)$/i.test(e.target?.tagName ?? "") || document.querySelector("dialog[open]")) return;
        const c = e.ctrlKey || e.metaKey, k = e.key.toLowerCase(), eat = f => { e.preventDefault(); f(); };
        if (c && k === "z") return eat(() => (e.shiftKey ? this.store.redo() : this.store.undo()));
        if (c && k === "y") return eat(() => this.store.redo());
        if (c && k === "d") return eat(() => this.duplicate());
        if (c && k === "s") return eat(() => this.store.save());
        if (c) return;
        if (k === "escape") return this.view.placing ? this.stopPlacing() : this.pick([]);
        if (k === "delete" || k === "backspace") return eat(() => this.remove());
        if (k === "r") return this.turn(e.shiftKey ? -15 : 15);
        if (k === "f" && this.picked.size) return this.view.focusOn([...this.picked][0]);
        if (k === "t") return this.view.plan();
        if (k === "g") { this.view.snap.grid = this.view.snap.grid ? 0 : 0.5; this.drawTools(); return this.view.select(this.picked); }
        const m = { 1: "translate", 2: "rotate", 3: "scale" }[k];
        if (m) { this.view.setGizmo(m); this.drawTools(); }
    }

    // ---- the bar on top

    drawBar() {
        const d = this.doc, s = this.store;
        const title = this.bar.querySelector(".title-input");
        if (title && document.activeElement === title) { this.drawState(); return; }
        const problems = check(d, this.places), stops = problems.filter(p => p.level === "stop").length;
        fill(this.bar,
            h("button.quiet", { onclick: () => this.close(), "aria-label": "Back to your creations" }, icon("back"), "Forge"),
            h("input.title-input", { value: d.title, "aria-label": "Title", maxLength: 60, size: Math.max(12, d.title.length), oninput: e => { e.target.size = Math.max(12, e.target.value.length); this.store.change(x => { x.title = e.target.value; }, { merge: "title", quiet: true }); } }),
            h("span.dim", {}, this.areaName()),
            h("span.push"),
            h("span.saved", {}),
            h("button.quiet", { disabled: !s.past.length, "aria-label": "Undo", title: "Undo (Ctrl+Z)", onclick: () => s.undo() }, icon("undo")),
            h("button.quiet", { disabled: !s.future.length, "aria-label": "Redo", title: "Redo (Ctrl+Y)", onclick: () => s.redo() }, icon("redo")),
            h("button.quiet", { onclick: e => menu(e.currentTarget, [{ text: "Save as a file to share", about: "Places and rules only, nothing of the game itself", icon: "save", do: () => saveFile(this.doc) }, { text: "Author and description", icon: "say", do: () => this.details() }, { text: "Keys and mouse", icon: "keys", do: () => this.help() }]), "aria-label": "More" }, icon("more")),
            h("button.button", { onclick: () => this.inspector.problems(problems) }, stops ? h("span.badge", {}, stops) : icon("check"), "Check"),
            this.crucible ? null : h("button.button", { onclick: () => this.testRun() }, "Test run"),
            h("button.button.main", { onclick: () => this.playNow() }, icon("play"), this.session?.phase === "running" ? "Playing" : "Play"));
        this.drawState();
    }
    drawState() {
        const el = this.bar.querySelector(".saved");
        if (el) { el.textContent = { saved: "Saved", waiting: "Saving...", saving: "Saving...", failed: "Not saved", sample: "Sample, not saved" }[this.store.state]; el.title = this.store.error ?? ""; el.classList.toggle("bad", this.store.state === "failed"); }
    }

    // A sample becomes the maker's own: a copy with everything changed so far, saved by itself from here on.
    async adopt() {
        const d = this.doc;
        d.id = newCreation(d.kind, d.world, d.areas[0], d.title).id;
        this.store.sample = false;
        await this.store.save();
        history.replaceState(null, "", `#${d.id}`);
        this.drawBar(); this.inspector.draw();
        tell(this.store.state === "saved" ? "It is yours now and saves by itself." : this.store.error, this.store.state === "saved" ? "" : "bad");
    }

    details() {
        const a = h("input", { value: this.doc.author ?? "", maxLength: 40 }), t = h("textarea", { rows: 4, maxLength: 400 }, this.doc.about ?? "");
        dialog("About this creation", [h("label.field", {}, "Made by", a), h("label.field", {}, "Description", t)], [{ text: "Cancel" }, { text: "Save", main: true, do: () => { this.store.change(d => { d.author = a.value.trim(); d.about = t.value.trim(); }); } }]);
    }
    help() {
        const row = (k, t) => h("tr", {}, h("th", {}, k), h("td", {}, t));
        dialog("Keys and mouse", h("table.keys", {}, row("Left mouse", "Pick and drag things. On empty space: look around"), row("Right mouse", "Look around"), row("Middle mouse, or Shift and right", "Slide sideways"), row("Wheel", "Move to what is under the mouse"), row("W A S D, Q E", "Fly. Shift is faster"), row("Double click, or F", "Go to a thing"), row("T", "Look straight down"), row("1  2  3", "Move, turn, size"), row("R", "Turn by 15 degrees"), row("G", "Half-metre grid on or off"), row("Ctrl D", "Copy"), row("Delete", "Take away"), row("Ctrl Z, Ctrl Y", "Back and forward again")), [{ text: "Close", main: true }]);
    }

    // ---- how the level is shown

    applyLook() { const s = this.lookState ??= { look: 1, cut: null, two: false }; this.view.setLook(s.look); this.view.setCut(s.cut); this.view.setTwoSided(s.two); }
    drawTools() {
        const s = this.lookState ??= { look: 1, cut: null, two: false }, v = this.view, box = v.level?.box, g = v.gizmoMode;
        const things = this.place ? [...this.place.squads.map(x => x.at), ...this.here.map(t => t.position)].filter(Boolean).map(p => p[2]) : [], lo = Math.floor(Math.min(...things, 0)) - 4, hi = Math.ceil(Math.max(...things, 0)) + 24;
        fill(this.stage,
            h("div.tool-group", { role: "group", "aria-label": "What the arrows do" }, [["translate", "move", "Move (1)"], ["rotate", "turn", "Turn (2)"], ["scale", "size", "Size (3)"]].map(([m, i, t]) => h("button", { "aria-pressed": String(g === m), title: t, "aria-label": t, onclick: () => { v.setGizmo(m); this.drawTools(); } }, icon(i)))),
            h("button.tool", { "aria-pressed": String(Boolean(v.snap.grid)), title: "Half-metre grid (G)", onclick: () => { v.snap.grid = v.snap.grid ? 0 : 0.5; v.select(this.picked); this.drawTools(); } }, "Grid"),
            h("button.tool", { onclick: () => v.plan(), title: "Look straight down (T)" }, "From above"),
            h("button.tool", { onclick: e => menu(e.currentTarget, [
                { text: s.look === 1 ? "Plain shapes" : "Real surfaces", about: s.look === 1 ? "Grey, easier to read" : "The game's own pictures", icon: "look", do: () => { s.look = s.look === 1 ? 2 : 1; this.applyLook(); } },
                { text: s.two ? "Walls open from outside" : "Walls closed from outside", about: s.two ? "Look into rooms from any side" : "Shows both sides of every wall", icon: "prop", do: () => { s.two = !s.two; this.applyLook(); } },
                { text: `${v.show.level ? "Hide" : "Show"} the ${this.crucible ? "map" : "level"}'s own ${this.crucible ? "spots" : "squads"}`, about: this.crucible ? "Where its teams begin and come back, its zones and crates" : "Where the game itself puts enemies and triggers here", icon: "squad", do: () => { v.show.level = !v.show.level; v.setLevelRows(this.place, v.show.level); } },
                ...(this.crucible ? [] : [{ text: v.show.areas ? "Hide fight areas" : "Show fight areas", about: "Ground the game's enemies know their way around", icon: "zone", do: () => { v.show.areas = !v.show.areas; v.setFightAreas(this.place, v.show.areas); } }]),
                { text: v.show.labels ? "Hide names" : "Show names", icon: "say", do: () => { v.show.labels = !v.show.labels; v.redraw(); } },
            ]) }, "Show"),
            h("label.cut", { title: "Hides everything above a height, for rooms with a roof" }, "Cut above", h("input", { type: "range", min: lo, max: hi, step: 0.5, value: s.cut ?? hi, oninput: e => { const z = Number(e.target.value); s.cut = z >= hi ? null : z; v.setCut(s.cut); } })));
    }

    // ---- test and play: session.js has the windows

    async testRun() { const { testWindow } = await import("./session.js"); testWindow(this); }
    async playNow() { const { playWindow } = await import("./session.js"); playWindow(this); }
}

const r = v => (v === undefined ? v : Math.round(v * 1000) / 1000);
const times = (a, b) => [a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]];
