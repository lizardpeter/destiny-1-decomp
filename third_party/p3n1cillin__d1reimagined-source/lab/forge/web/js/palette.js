// SPDX-License-Identifier: GPL-2.0-or-later
// What can be placed, on the left: the enemies and props this area brings along, zones, markers, devices, starts.
import { fill, get, h, icon, plural, tell } from "./dom.js";
import { LETTERS, LIMITS, THINGS, quaternion, sidesOf, thingsOf } from "../shared/format.mjs";
import { ITEMS } from "../shared/items.mjs";
import { areasOf } from "./home.js";

const RACE_ORDER = ["Fallen", "Hive", "Vex", "Cabal", "Taken", "Other"];
const BIG = /captain|servitor|knight|wizard|ogre|minotaur|hydra|cyclops|centurion|colossus|walker|shrieker|goliath|gladiator|skiff|tank|harvester|cloud|ship|boss|priest|mind|kell|primus|valus|ultra/i;
export const enemyName = e => e.name + (e.weapon ? "" : "");
export const propWord = p => ({ fixed: "stands fixed", loose: "can be pushed", breakable: "breaks", zone: "zone" })[p.kind] ?? "";
const size = b => [0, 1, 2].map(k => Math.max(0.1, b[3 + k] - b[k]));
export const sizeText = b => size(b).map(v => (v < 10 ? v.toFixed(1) : Math.round(v))).join(" x ") + " m";

export class Palette {
    constructor(editor) {
        this.editor = editor;
        this.el = h("aside.palette", { "aria-label": "What you can place" });
        this.tab = editor.crucible ? "spawn" : "squad";
        this.find = "";
        this.pictures = new Map();
        this.queue = [];
        this.seen = new IntersectionObserver(l => { for (const x of l) if (x.isIntersecting) { this.seen.unobserve(x.target); this.queue.push(x.target); this.#work(); } }, { rootMargin: "200px" });
    }
    tabs() { return this.editor.crucible ? ["spawn", "prop", "relic", "ammo", "capture"] : ["squad", "prop", "zone", "device", "relic", "start", "marker"]; }

    draw() {
        const { editor } = this, rail = h("nav.rail", {}, this.tabs().map(t => { const n = editor.here.filter(x => x.type === t).length; return h("button", { "aria-pressed": String(t === this.tab), onclick: () => { this.tab = t; this.find = ""; this.draw(); } }, icon(t, 22), h("span", {}, THINGS[t].name), n ? h("i", {}, n) : null); }));
        this.list = h("div.shelf");
        fill(this.el, rail, this.list);
        this.fillShelf();
    }
    fillShelf() { const f = this[`_${this.tab}`]; fill(this.list, h("h2", {}, THINGS[this.tab].name), f ? f.call(this) : null); }
    unmark() { this.el.querySelectorAll("[data-on]").forEach(b => b.removeAttribute("data-on")); }

    #place(button, make, more) { this.unmark(); button.dataset.on = "1"; this.editor.placeNew(make, more); }
    #simple(items) { return h("div.simple", {}, items.map(i => h("button.row", { onclick: e => this.#place(e.currentTarget, i.make, i) }, h("span.swatch", { style: { "--c": i.colour ?? "var(--bone)" } }), h("span", {}, h("b", {}, i.text), i.about && h("small", {}, i.about))))); }
    #search(what) { return h("label.find", {}, icon("search"), h("input", { type: "search", placeholder: what, value: this.find, oninput: e => { this.find = e.target.value; clearTimeout(this.later); this.later = setTimeout(() => { const at = e.target.selectionStart; this.fillShelf(); const i = this.list.querySelector(".find input"); i?.focus(); i?.setSelectionRange(at, at); }, 160); } })); }

    tile({ template, title, about, on, sized }) {
        const img = h("div.shot", { "data-template": template }), box = sized && this.editor.view.boxes.get(template);
        if (sized) title = box ? sizeText(box) : "";
        if (this.pictures.has(template)) img.style.backgroundImage = `url(${this.pictures.get(template)})`; else this.seen.observe(img);
        return h("button.tile", { onclick: on, title: title ? (about ? `${title}, ${about}` : title) : about }, img, h("b", { "data-size": sized ? "1" : undefined }, title), about ? h("small", {}, about) : null);
    }
    async #work() {
        if (this.working) return;
        this.working = true;
        while (this.queue.length) {
            const el = this.queue.pop(), t = Number(el.dataset.template);
            if (!el.isConnected) continue;
            if (!this.pictures.has(t)) { const url = await this.editor.view.picture(t).catch(() => null); if (url) this.pictures.set(t, url); }
            // The game's lists only know a cube around a prop; its real size comes with its model.
            const box = this.editor.view.boxes.get(t), text = el.parentNode.querySelector("[data-size]");
            if (box && text) text.textContent = sizeText(box);
            if (this.pictures.has(t)) el.style.backgroundImage = `url(${this.pictures.get(t)})`; else el.classList.add("none");
            await new Promise(f => setTimeout(f));
        }
        this.working = false;
    }

    // ---- enemies

    enemies() {
        const all = this.wide ? this.editor.catalog?.enemies ?? {} : this.editor.place?.enemies ?? {}, words = this.find.toLowerCase().split(/\s+/).filter(Boolean);
        // Of a boss who is in the game several times, the one whose fight is best known comes first and stands for all.
        const first = new Map(); if (this.wide) for (const x of Object.values(all)) if (x.boss && x.model && x.at && !(first.get(x.name)?.uses >= x.uses)) first.set(x.name, x);
        return Object.values(all).filter(x => x.model && !/^(cloud|unknown)$/i.test(x.name) && (!this.wide || (x.at && (!x.boss || first.get(x.name) === x)))).filter(x => { const t = `${x.name} ${x.weapon ?? ""} ${x.faction ?? ""} ${x.race ?? ""}`.toLowerCase(); return words.every(w => t.includes(w)); }).sort((a, b) => a.rank - b.rank || b.uses - a.uses);
    }
    #scope() { return h("div.scope", { role: "group", "aria-label": "Where from" }, [[false, "This area"], [true, "Whole game"]].map(([w, t]) => h("button", { "aria-pressed": String(Boolean(this.wide) === w), onclick: () => { this.wide = w; this.fillShelf(); } }, t))); }
    _squad() {
        const all = this.enemies(), most = this.wide ? 24 : 400, groups = [["Bosses", all.filter(e => e.boss)], ...RACE_ORDER.map(r => [r, all.filter(e => !e.boss && (e.race ?? "Other") === r)])].filter(([, l]) => l.length);
        const rows = this.editor.place?.room?.squads ?? 0, used = this.editor.here.filter(t => t.type === "squad").reduce((n, t) => n + t.members.length, 0);
        return [h("p.dim", {}, `This area has room for ${plural(rows, "squad")}; every kind of enemy in a squad takes one. ${used} taken.`), this.#scope(), this.#search("Find an enemy"),
            this.wide ? h("p.dim", {}, "Enemies from elsewhere bring their models and sounds along, so the area takes longer to load.") : null,
            this.wide && !this.editor.catalog ? h("p.dim", {}, "Reading your game...") : null,
            groups.map(([r, l]) => [h("h3", {}, r), r === "Bosses" ? h("p.dim", {}, "A boss brings his body and his attacks, not the rest of his fight. Some have shields that only their own raid takes down.") : null, h("div.tiles", {}, l.slice(0, r === "Bosses" ? 99 : most).map(e => this.tile({ template: e.template, title: e.name, about: e.boss ? e.race : e.weapon ?? (e.rank ? "stronger" : ""), on: ev => this.#place(ev.currentTarget, this.newSquad(e)) }))), r !== "Bosses" && l.length > most ? h("p.dim", {}, `And ${l.length - most} more. Type a name or a weapon to find them.`) : null]),
            this.editor.place && !groups.length && (!this.wide || this.editor.catalog) ? h("p.dim", {}, this.find ? `No enemy is called "${this.find}".` : "This area brings no enemies of its own. Take some from the whole game.") : null];
    }
    newSquad(e) {
        const count = e.boss || BIG.test(e.name) ? 1 : /thrall|shank|goblin/i.test(e.name) ? 5 : 3, n = thingsOf(this.editor.doc, "squad").length + 1;
        return (position, yaw) => ({ type: "squad", name: e.boss ? e.name : `${e.name} squad ${n}`, position, yaw, spread: BIG.test(e.name) ? 3 : 2, behaviour: "fight", members: [{ enemy: e.key, name: e.name, weapon: e.weapon ?? undefined, count }] });
    }

    // ---- props

    _prop() {
        const from = this.from, own = ((from ? from.place : this.editor.place)?.props ?? []).filter(p => p.kind !== "zone"), order = { fixed: 0, breakable: 1, loose: 2 };
        const big = p => Math.max(...size(p.box)), list = own.sort((a, b) => order[a.kind] - order[b.kind] || big(b) - big(a)).filter(p => big(p) < 60 && big(p) > 0.25);
        const make = p => (position, yaw) => { const box = this.editor.view.boxes.get(p.template) ?? p.box; return { type: "prop", template: p.template, kind: p.kind, box, ...(from ? { from: [from.world, from.slice] } : {}), name: "", position: [position[0], position[1], Math.round((position[2] - box[2]) * 1000) / 1000], rotation: quaternion((yaw * Math.PI) / 180), scale: 1 }; };
        return [h("p.dim", {}, "Cover, crates, rocks and machines, from here or from any other place of the game."), this.#places(), from?.busy ? h("p.dim", {}, `Reading ${from.name} from your game...`) : null,
            h("div.tiles", {}, list.map(p => this.tile({ template: p.template, sized: true, about: propWord(p), on: e => this.#place(e.currentTarget, make(p)) })))];
    }
    // The other places whose props can be taken along.
    #places() {
        const all = (this.areas ??= this.editor.catalog && areasOf(this.editor.catalog)) || [], planets = [...new Set(all.map(a => a.planet))];
        return h("label.field", {}, "Taken from", h("select", { onchange: e => this.#takeFrom(all.find(a => a.key === e.target.value)) }, h("option", { value: "" }, "This area"),
            planets.map(p => h("optgroup", { label: p }, all.filter(a => a.planet === p).sort((a, b) => a.name.localeCompare(b.name)).map(a => h("option", { value: a.key, selected: a.key === this.from?.key }, a.name))))));
    }
    async #takeFrom(area) {
        const v = area?.versions[0], from = area && { key: area.key, name: area.name, world: v.world, slice: v.slice, busy: true };
        this.from = from;
        this.fillShelf();
        if (!from) return;
        try { from.place = await get("place", { world: v.world, slice: v.slice }); } catch (e) { tell(e.message, "bad"); this.from = null; }
        from.busy = false;
        if (this.tab === "prop") this.fillShelf();
    }

    // ---- the rest

    _zone() {
        const n = thingsOf(this.editor.doc, "zone").length + 1;
        return [h("p.dim", {}, "A zone notices Guardians. Steps and rules use it: go here, when someone enters, bring in a squad."), this.#simple([
            { text: "Box", about: "For rooms, bridges and doors", colour: "#7cc0e8", make: (position, yaw) => ({ type: "zone", name: `Zone ${n}`, shape: "box", size: [8, 8, 4], position, yaw }) },
            { text: "Circle", about: "For plates and meeting points", colour: "#7cc0e8", make: (position, yaw) => ({ type: "zone", name: `Zone ${n}`, shape: "cylinder", size: [8, 8, 4], position, yaw }) }])];
    }
    _marker() { const n = thingsOf(this.editor.doc, "marker").length + 1; return [h("p.dim", {}, "A named spot, for yourself while you plan."), this.#simple([{ text: "Marker", colour: "#9fd08f", make: position => ({ type: "marker", name: `Marker ${n}`, position, yaw: 0 }) }])]; }
    _device() {
        const n = thingsOf(this.editor.doc, "device").length + 1;
        return [h("p.dim", {}, "A spot where a Guardian holds a button: a console, a lever, a banner. Put a prop there for the looks. A step or a rule waits for it."), this.#simple([
            { text: "A spot to use", about: "You write what it says on screen", colour: "#9fd08f", make: (position, yaw) => ({ type: "device", name: `Device ${n}`, prompt: "Hold to use", reach: 2.5, hold: 1, position, yaw }) }])];
    }
    _relic() {
        const used = this.editor.here.filter(t => t.type === "relic").length, most = this.editor.crucible ? LIMITS.mapRelics : Math.min(LIMITS.relics, this.editor.place?.room?.items ?? 0), n = thingsOf(this.editor.doc, "relic").length + 1;
        return [h("p.dim", {}, `Taken from all over the game. This place has room for ${most}, ${used} placed.`), h("div.tiles", {}, Object.entries(ITEMS).map(([k, i]) => this.tile({ template: i.template, title: i.name, about: i.short, on: e => this.#place(e.currentTarget, (position, yaw) => ({ type: "relic", item: k, name: n > 1 && this.editor.here.some(t => t.item === k) ? `${i.name} ${n}` : i.name, position, yaw })) })))];
    }
    _start() {
        const has = this.editor.doc.things.some(t => t.type === "start" && !t.checkpoint), n = this.editor.doc.things.filter(t => t.checkpoint).length + 1;
        return [h("p.dim", {}, "Where Guardians arrive, and where they come back after everyone fell."), this.#simple([
            { text: has ? "Move the start here" : "Start", about: "One for the whole creation", colour: "#c3a4e6", make: (position, yaw) => ({ type: "start", name: "Start", position, yaw }) },
            { text: "Checkpoint", about: "A step or a rule turns it on", colour: "#c3a4e6", make: (position, yaw) => ({ type: "start", checkpoint: true, name: `Checkpoint ${n}`, position, yaw }) }])];
    }

    // ---- Crucible

    _spawn() {
        const make = team => (position, yaw) => ({ type: "spawn", team, name: "", position, yaw }), m = this.editor.place?.match, [a, b] = sidesOf(this.editor.doc);
        return [h("p.dim", {}, `Where the teams begin, and where players come back. What you leave out stays as the map has it (${m?.points.length ?? 0} places to come back).`), this.#simple([
            ...(a ? [{ text: `${a.name} begins here`, about: a.players === 1 ? "One player" : "Up to six places; players spread around them", colour: "#5b9bd8", make: make(1), stay: true }, { text: `${b.name} begins here`, about: b.players === 1 ? "One player" : "The other side", colour: "#d2604a", make: make(2), stay: true }] : []),
            { text: "Players come back here", about: "For everybody. Place eight or more", colour: "#e9e6df", make: make(0), stay: true }])];
    }
    _capture() {
        const used = new Set(this.editor.here.filter(t => t.type === "capture").map(t => t.letter));
        return [h("p.dim", {}, "The three zones of Control. The ones you do not place stay where the map has them. Whether taking them counts depends on how far Project Tiger is with Control."), this.#simple(LETTERS.map(letter => ({ text: `Zone ${letter}`, about: used.has(letter) ? "Placed. Placing it again moves it" : "", make: (position, yaw) => ({ type: "capture", letter, name: "", position, yaw }), after: t => this.editor.store.change(d => { d.things = d.things.filter(x => x.type !== "capture" || x.letter !== letter || x.id === t.id); }) })))];
    }
    _ammo() {
        const count = re => (this.editor.place?.objects ?? []).filter(o => re.test(o.name)).length;
        return [h("p.dim", {}, `The map's own crates, put where you want them: up to ${count(/special_ammo\[\d\]$/)} special and ${count(/neutral_heavy_spawner$|heavy_ammo_spawner\[\d\]$/)} heavy.`), this.#simple([
            { text: "Special ammo", colour: "#7fb56a", make: (position, yaw) => ({ type: "ammo", ammo: "special", name: "", position, yaw }) }, { text: "Heavy ammo", colour: "#8f6fc4", make: (position, yaw) => ({ type: "ammo", ammo: "heavy", name: "", position, yaw }) }])];
    }
}
