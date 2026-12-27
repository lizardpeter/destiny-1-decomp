// SPDX-License-Identifier: GPL-2.0-or-later
// The first screen: what you made, and where to build next. The place you point at is shown live behind the lists.
import { add, dialog, fill, get, h, icon, listed, menu, plural, post, tell } from "./dom.js";
import { KINDS, newCreation } from "../shared/format.mjs";

// What a new game mode can be: a word for the choice, and what it means for the place.
const SIDES = { together: { name: "Together", about: "Guardians against the game: points, waves, lives" }, versus: { name: "Against each other", about: "Players against players on a Crucible map" } };

const PLANETS = ["Earth", "Moon", "Venus", "Mars", "Dreadnaught", "Plaguelands", "Phobos", "Mercury", "The Reef", "Iron Temple", "The Tower"];
const SHOWN = { raid: "raid", strike: "strike", story: "story mission", patrol: "patrol", arena: "arena", social: "social space", crucible: "Crucible", other: "world" };
const trim = s => (s ?? "").trim();

// The areas of the game, each with the versions of it one can build in: a raid's, a strike's, a mission's.
export function areasOf(catalog) {
    const areas = new Map();
    for (const w of catalog.worlds) {
        if (!w.planet || !w.static) continue;
        for (const s of w.slices) {
            if (!s.has) continue;
            const crucible = w.kind === "crucible", key = `${w.static}:${s.bubble}${crucible ? ":pvp" : ""}`;
            if (crucible && (/^ambient_|_carbon$/.test(w.world) || !w.activities.length)) continue;
            if (!areas.has(key)) areas.set(key, { key, planet: w.planet, name: null, bubble: s.bubble, versions: [] });
            const a = areas.get(key);
            a.name ??= crucible ? trim(w.title) : trim(s.name) || null;
            a.versions.push({ world: w.world, slice: s.slice, title: trim(w.title) || w.world, kind: w.kind, squads: s.squads, objects: s.objects, races: s.races, enemies: s.enemies, public: s.public, playable: Boolean(w.story) && s.phases > 0, phases: s.phases });
        }
    }
    for (const a of areas.values()) {
        a.name ??= "Unnamed area";
        // One line a title and cast: the copies of a mission for its higher levels say nothing new.
        const seen = new Set();
        a.versions = a.versions.sort((x, y) => y.squads - x.squads || x.world.length - y.world.length).filter(v => { const k = `${v.title}:${v.squads}`; return !seen.has(k) && seen.add(k); });
    }
    return [...areas.values()];
}

export class Home {
    constructor(host, view, { open, catalog }) {
        this.host = host; this.view = view; this.open = open; this.wantCatalog = catalog;
        this.state = { screen: "list", kind: "mission", side: "together", planet: "Venus", area: null, version: null, find: "" };
        this.el = h("div.home");
        host.append(this.el);
        this.caption = h("div.caption");
        host.append(this.caption);
    }
    hide() { this.el.remove(); this.caption.remove(); this.view.spin = null; }

    async show() {
        this.creations = await get("creations").catch(e => { tell(e.message, "bad"); return []; });
        this.draw();
        this.catalog = await this.wantCatalog();
        this.areas = areasOf(this.catalog);
        this.draw();
        if (!this.state.area) this.point(this.areas.find(a => a.name === "Campus 9") ?? this.areas[0], { quiet: true });
    }

    draw() {
        fill(this.el, this.state.screen === "list" ? this.list() : this.chooser());
        if (this.state.screen === "new" && this.quiet) { this.quiet = false; if (!this.busy) this.drawCaption(); }
    }

    // ---- what is there

    list() {
        const mine = this.creations.filter(c => !c.sample), order = Object.keys(KINDS), samples = this.creations.filter(c => c.sample).sort((a, b) => order.indexOf(a.kind) - order.indexOf(b.kind) || a.title.localeCompare(b.title));
        const card = c => c.broken ? h("li.creation", {}, h("div", {}, h("b", {}, c.id), h("small", {}, "This file cannot be read.")))
            : h("li.creation", {}, h("button.creation-open", { onclick: () => this.open(c.id, c.sample) }, h("b", {}, c.title), h("small", {}, `${KINDS[c.kind]?.name ?? c.kind} in ${listed(c.areas.map(a => trim(a.name)))}`)),
                h("button.quiet", { "aria-label": `More for ${c.title}`, onclick: e => menu(e.currentTarget, c.sample ? [{ text: "Make a copy to change", icon: "copy", do: () => this.copy(c) }] : [{ text: "Make a copy", icon: "copy", do: () => this.copy(c) }, { text: "Save as a file to share", icon: "save", do: () => this.share(c) }, { text: "Delete", icon: "trash", do: () => this.remove(c) }]) }, icon("more")));
        return [
            h("h1", {}, "Forge"),
            h("p.lead", {}, "Build your own missions, raids, Crucible maps and game modes in Destiny's real levels."),
            h("div.kinds", {}, Object.entries(KINDS).map(([k, v]) => h("button.kind", { onclick: () => this.begin(k) }, h("b", {}, `New ${v.name.toLowerCase().replace("crucible", "Crucible")}`), h("small", {}, v.about)))),
            mine.length ? [h("h2", {}, "Your creations"), h("ul.creations", {}, mine.map(card))] : null,
            samples.length ? [h("h2", {}, "Samples to look at"), h("ul.creations", {}, samples.map(card))] : null,
            h("button.quiet.wide", { onclick: () => this.import() }, icon("open"), "Open a file someone shared"),
        ];
    }

    get pvp() { return this.state.kind === "crucible" || (this.state.kind === "mode" && this.state.side === "versus"); }
    begin(kind) {
        const s = this.state;
        s.screen = "new"; s.kind = kind; s.find = "";
        const pvp = this.pvp;
        s.planet = pvp ? "Crucible" : s.planet === "Crucible" ? "Venus" : s.planet;
        this.draw();
        if (this.areas && (s.area?.planet === "Crucible") !== pvp) this.point(this.areas.find(a => (pvp ? a.name === "Rusted Lands" && a.planet === "Crucible" : a.name === "Campus 9")));
    }

    // ---- where to build

    chooser() {
        const { kind, planet, find, side } = this.state, crucible = this.pvp;
        const ok = a => (crucible ? a.planet === "Crucible" : a.planet !== "Crucible" && a.versions.some(v => v.playable && !v.public && v.squads > 0));
        const all = (this.areas ?? []).filter(ok), planets = PLANETS.filter(p => all.some(a => a.planet === p));
        const shown = all.filter(a => (find ? `${a.name} ${a.versions.map(v => v.title).join(" ")}`.toLowerCase().includes(find.toLowerCase()) : crucible || a.planet === planet)).sort((a, b) => a.name.localeCompare(b.name));
        const best = a => Math.max(...a.versions.filter(v => crucible || (!v.public && v.playable)).map(v => v.squads), 0);
        return [
            h("button.quiet.back", { onclick: () => { this.state.screen = "list"; this.draw(); } }, icon("back"), "Back"),
            h("h1", {}, `Where does your ${{ crucible: "map", mode: "game mode" }[kind] ?? kind} take place?`),
            kind === "mode" ? h("fieldset.choices", {}, h("legend", {}, "Who plays against whom?"), Object.entries(SIDES).map(([k, v]) => h("label", {}, h("input", { type: "radio", name: "side", checked: side === k, onchange: () => { this.state.side = k; this.begin("mode"); } }), h("span", {}, h("b", {}, v.name), h("small", {}, v.about))))) : null,
            h("label.find", {}, icon("search"), h("input", { type: "search", placeholder: crucible ? "Find a map" : "Find a place or a mission", value: find, oninput: e => { this.state.find = e.target.value; const at = e.target.selectionStart; this.draw(); const i = this.el.querySelector(".find input"); i.focus(); i.setSelectionRange(at, at); } })),
            !this.areas ? h("p.dim", {}, "Reading your game...") : null,
            !crucible && !find ? h("nav.planets", {}, planets.map(p => h("button", { "aria-pressed": String(p === planet), onclick: () => { this.state.planet = p; this.draw(); } }, p))) : null,
            h("ul.areas", {}, shown.map(a => h("li", {}, h("button", { "aria-current": String(this.state.area?.key === a.key), onclick: () => this.point(a) }, h("b", {}, a.name), h("small", {}, crucible ? "" : `${find ? a.planet + ", " : ""}room for ${plural(best(a), "squad")}`))))),
            this.areas && !shown.length ? h("p.dim", {}, `Nothing is called "${find}".`) : null,
        ];
    }

    async point(area, { quiet } = {}) {
        if (!area) return;
        const crucible = area.planet === "Crucible";
        this.state.area = area;
        this.versions = area.versions.filter(v => crucible || (!v.public && v.playable && v.squads > 0));
        this.state.version = this.versions[0] ?? area.versions[0];
        this.quiet = quiet;
        if (!quiet) this.draw();
        await this.preview();
    }

    async preview() {
        const v = this.state.version, mark = (this.mark = {});
        this.drawCaption("Reading the level from your game...");
        try {
            const place = await get("place", { world: v.world, slice: v.slice }), bytes = await get("level", { world: v.world, slice: v.slice });
            if (this.mark !== mark || !this.el.isConnected) return;
            this.place = place;
            this.view.setThings([]);
            this.view.setLevel(bytes);
            const at = middle(place), wide = Math.max(34, Math.min(95, place.squads.length ? spread(place, at) * 1.2 : 58));
            this.view.spin = { at, distance: wide, height: wide * 0.52, angle: this.view.spin?.angle ?? 0.6, speed: matchMedia("(prefers-reduced-motion: reduce)").matches ? 0 : 0.045 };
            this.view.redraw();
            this.drawCaption();
        } catch (e) { if (this.mark === mark) this.drawCaption(e.message); }
    }

    drawCaption(busy) {
        this.busy = busy;
        const { area, version: v, kind } = this.state, crucible = area?.planet === "Crucible", chosen = this.state.screen === "new" && !this.quiet;
        fill(this.caption, area && h("div", {},
            h("p.where", {}, crucible ? "Crucible" : area.planet), h("h2", {}, area.name),
            busy ? h("p.dim", {}, busy) : null,
            chosen && !crucible && this.versions.length ? h("fieldset.versions", {}, h("legend", {}, "Whose cast do you want?"), this.versions.slice(0, 6).map(x => h("label", {}, h("input", { type: "radio", name: "version", checked: x === v, onchange: () => { this.state.version = x; this.preview(); } }),
                h("span", {}, h("b", {}, listed(x.races) || "Mixed"), h("small", {}, `from the ${SHOWN[x.kind] ?? "mission"} ${x.title}, room for ${plural(x.squads, "squad")}`))))) : null,
            chosen ? h("button.button.main.big", { disabled: Boolean(busy), onclick: () => this.build() }, "Build here") : null));
    }

    async build() {
        const { area, version: v, kind } = this.state, c = newCreation(kind, v.world, { slice: v.slice, name: area.name }, kind === "crucible" ? `My ${area.name}` : kind === "mode" ? "Untitled game mode" : `Untitled ${kind}`, { versus: this.pvp });
        try { await post("creation", c); this.open(c.id, false, true); } catch (e) { tell(e.message, "bad"); }
    }

    async copy(c) { const d = await get("creation", { id: c.id, sample: c.sample ? 1 : 0 }); d.title = c.sample ? d.title : `${d.title} (copy)`; d.id = newCreation(d.kind, d.world, d.areas[0], d.title).id; await post("creation", d); this.open(d.id); }
    async share(c) { saveFile(await get("creation", { id: c.id })); }
    remove(c) { dialog(`Delete "${c.title}"?`, h("p", {}, "It moves to the folder creations\\deleted, so it can be brought back by hand."), [{ text: "Keep it" }, { text: "Delete", main: true, do: async () => { await post("creation/delete", { id: c.id }); this.creations = await get("creations"); this.draw(); } }]); }
    import() { openFile(async d => { d.id = newCreation(d.kind, d.world, d.areas[0], d.title).id; await post("creation", d); this.open(d.id); }); }
}

export function middle(place) {
    const at = place.squads.filter(s => s.at && s.slice >= 0).map(s => s.at);
    const own = at.length ? at : place.objects.flatMap(o => o.places.map(p => p.position)).concat(place.spawns.map(s => s.position));
    if (!own.length) return [0, 0, 0];
    return [0, 1, 2].map(k => own.map(a => a[k]).sort((a, b) => a - b)[own.length >> 1]);
}
const spread = (place, at) => { const d = place.squads.filter(s => s.at).map(s => Math.hypot(s.at[0] - at[0], s.at[1] - at[1])).sort((a, b) => a - b); return d[Math.floor(d.length * 0.8)] ?? 40; };

export function saveFile(doc) {
    const a = h("a", { href: URL.createObjectURL(new Blob([JSON.stringify(doc, null, 1)], { type: "application/json" })), download: `${doc.id}.forge.json` });
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 5000);
}
export function openFile(done) {
    const i = h("input", { type: "file", accept: ".json" });
    i.addEventListener("change", async () => {
        try { const d = JSON.parse(await i.files[0].text()); if (d.forge !== 1 || !Array.isArray(d.areas) || !Array.isArray(d.things)) throw new Error("That file is not a Forge creation."); await done(d); } catch (e) { tell(e instanceof SyntaxError ? "That file is not a Forge creation." : e.message, "bad"); }
    });
    i.click();
}
