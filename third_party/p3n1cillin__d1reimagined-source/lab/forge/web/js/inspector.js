// SPDX-License-Identifier: GPL-2.0-or-later
// The right side: everything about what is picked, or about the step or rule that is open, or what still stands in the way.
import { add, dialog, fill, get, h, icon, listed, menu, plural } from "./dom.js";
import { ACTIONS, BEHAVIOURS, EVENTS, LEVELS, LIMITS, MODES, POINTS, STEPS, TEAMS, THINGS, newMatch, sidesOf, versus, bodies, check, formation, newId, thing, thingsOf, usesOf } from "../shared/format.mjs";
import { ITEMS } from "../shared/items.mjs";
import { propWord, sizeText } from "./palette.js";

export class Inspector {
    constructor(editor) { this.editor = editor; this.el = h("aside.inspect", { "aria-label": "Details" }); }
    get doc() { return this.editor.doc; }
    set(fn, merge) { this.editor.store.change(fn, { merge, quiet: Boolean(merge) }); }

    draw() {
        const { story, picked } = this.editor, focus = document.activeElement?.closest?.(".inspect") ? document.activeElement.dataset.key : null;
        if (this.list && !picked.size && !story.current) return this.problems();
        this.list = false;
        const ids = [...picked], body = story.current ? story.details() : ids.length === 1 ? this.thing(thing(this.doc, ids[0])) : ids.length ? this.several(ids) : this.nothing();
        fill(this.el, body);
        if (focus) this.el.querySelector(`[data-key="${CSS.escape(focus)}"]`)?.focus();
    }
    // While something is dragged only the numbers follow.
    refresh() {
        const id = [...this.editor.picked][0], t = this.editor.picked.size === 1 && thing(this.doc, id);
        if (t) this.el.querySelectorAll("[data-pos]").forEach(i => { if (document.activeElement !== i) i.value = t.position[Number(i.dataset.pos)]; });
    }

    // ---- parts

    text(label, value, put, more = {}) { return h("label.field", {}, label, h(more.long ? "textarea" : "input", { value: more.long ? undefined : value ?? "", rows: more.long, "data-key": label, maxLength: more.most ?? 80, placeholder: more.hint, oninput: e => put(e.target.value) }, more.long ? value ?? "" : undefined)); }
    number(label, value, put, { min, max, step = 1, unit, pos } = {}) { return h("label.field.small", {}, label, h("span.unit", { "data-unit": unit }, h("input", { type: "number", value: value ?? 0, min, max, step, "data-key": label, "data-pos": pos, onchange: e => { const v = Number(e.target.value); if (Number.isFinite(v)) put(Math.max(min ?? -Infinity, Math.min(max ?? Infinity, v))); } }))); }
    choice(label, value, options, put) { return h("label.field", {}, label, h("select", { "data-key": label, onchange: e => put(e.target.value || null) }, options.map(([v, t]) => h("option", { value: v ?? "", selected: (v ?? null) === (value ?? null) }, t)))); }
    slider(label, value, put, { min, max, step, unit, none }) { const say = v => (none && !Number(v) ? none : `${v} ${unit ?? ""}`), out = h("output", {}, say(value)); return h("label.field", {}, h("span.line", {}, label, out), h("input", { type: "range", min, max, step, value, "data-key": label, oninput: e => { out.textContent = say(e.target.value); put(Number(e.target.value)); } })); }
    which(type, value, put, label, none = "Choose one") { return this.choice(label, value, [[null, none], ...thingsOf(this.doc, type).map(t => [t.id, t.name || THINGS[type].one])], put); }
    place(t) { return h("div.three", {}, ["X", "Y", "Z"].map((a, k) => this.number(a, t.position[k], v => this.editor.move(t.id, { position: t.position.map((p, i) => (i === k ? v : p)) }), { step: 0.1, pos: k }))); }
    foot(t) {
        const e = this.editor;
        return h("div.foot", {}, h("button.quiet", { onclick: () => e.view.focusOn(t.id) }, icon("look"), "Go to"), h("button.quiet", { onclick: () => e.duplicate() }, icon("copy"), "Copy"), h("button.quiet", { onclick: () => e.remove() }, icon("trash"), "Take away"));
    }
    uses(t) {
        const u = usesOf(this.doc, t.id);
        if (!u.length) return null;
        return h("div.uses", {}, h("h3", {}, "In the story"), u.map(x => { const s = x.step && this.doc.steps.find(s => s.id === x.step), r = x.rule && this.doc.rules.find(q => q.id === x.rule); return h("button.link", { onclick: () => this.editor.story.open(x) }, s ? s.title || STEPS[s.kind].name : r ? this.editor.story.when(r) : "A rule"); }));
    }

    // ---- nothing, one, several

    nothing() {
        const d = this.doc;
        if (this.editor.store.sample) return [h("h2", {}, "A sample"), h("p", {}, d.about), h("button.button", { onclick: () => this.editor.adopt() }, icon("copy"), "Make a copy to change"), h("hr"), this.whole(d)];
        return this.whole(d);
    }
    whole(d) { return [versus(d) ? this.match(d) : d.kind === "mode" ? this.rules(d) : this.tale(d), this.names(d)]; }
    tale(d) {
        const n = type => thingsOf(d, type).length, squads = thingsOf(d, "squad");
        return [h("h2", {}, "Nothing is picked"), h("p.dim", {}, "Click something in the level, open a step below, or place something from the left."),
            h("dl.count", {}, [["Enemies", squads.reduce((k, t) => k + bodies(t), 0)], ["Squads", squads.length], ["Props", n("prop")], ["Zones", n("zone")], ["Steps", d.steps.length], ["Rules", d.rules.length]].map(([a, b]) => h("div", {}, h("dt", {}, a), h("dd", {}, b)))), this.strength(d)];
    }
    strength(d) { return [this.choice("How strong the enemies are", d.level ?? "normal", Object.entries(LEVELS), v => this.set(x => { if (v === "normal") delete x.level; else x.level = v; })), h("p.dim", {}, "The game has most places at several strengths. Forge plays yours at the one you pick.")]; }
    // Names and other texts the game has, called something else in this creation.
    names(d) {
        const own = d.names ?? [];
        return h("div.uses", {}, h("h3", {}, "Names of the game"), own.length ? null : h("p.dim", {}, "Call a weapon, an enemy or a place something else, in this creation only."),
            own.map((n, i) => h("div.line", {}, this.text(n.from.trim(), n.to, v => this.set(x => { x.names[i].to = v; }, `names:${n.from}`), { most: LIMITS.name, hint: "The new name" }),
                h("button.quiet", { "aria-label": `Give ${n.from.trim()} its own name back`, title: "Give it its own name back", onclick: () => this.set(x => { x.names.splice(i, 1); if (!x.names.length) delete x.names; }) }, icon("trash")))),
            h("button.button", { disabled: own.length >= LIMITS.names, onclick: () => this.rename() }, icon("plus"), "Change a name"));
    }
    rename() {
        const found = h("ul.problems", {}), say = h("p.dim", { role: "status" }, "Type a name as the game writes it, or a part of it.");
        let later, last = 0;
        const pick = text => {
            box.close();
            if (!(this.doc.names ?? []).some(n => n.from === text)) this.set(x => { (x.names ??= []).push({ from: text, to: "" }); });
            this.el.querySelector(`[data-key="${CSS.escape(text.trim())}"]`)?.focus();
        };
        const look = async q => {
            const mine = ++last;
            if (q.trim().length < 2) { fill(found); return; }
            say.textContent = "Looking through the game's texts";
            try {
                const hits = await get("texts", { find: q });
                if (mine !== last) return;
                say.textContent = hits.length ? "Which one? A name that stands in several places changes in all of them." : "The game has no such text.";
                fill(found, hits.map(t => h("li", {}, h("button.link", { onclick: () => pick(t.text) }, t.text.length > 140 ? `${t.text.slice(0, 140)}...` : t.text), t.places > 1 ? h("span.dim", {}, ` in ${t.places} places`) : null)));
            } catch (e) { if (mine === last) say.textContent = e.message; }
        };
        const box = dialog("Change a name", [h("label.field", {}, "What is it called now?", h("input", { type: "search", oninput: e => { clearTimeout(later); later = setTimeout(() => look(e.target.value), 250); } })), say, found], [{ text: "Close" }]);
        box.querySelector("input")?.focus();
    }
    // The rules of a match, and of a game mode against the game.
    match(d) {
        const m = d.match, mode = MODES[m.mode] ?? MODES.clash, put = (fn, merge) => this.set(x => fn(x.match), merge && `match:${merge}`);
        return [h("h2", {}, "The match"), this.choice("Played as", m.mode, Object.entries(MODES).map(([k, v]) => [k, v.name]), v => this.set(x => { const sides = x.match.sides; x.match = newMatch(v); if (sides) x.match.sides = sides; })), h("p.dim", {}, mode.about),
            mode.rounds ? this.slider("Rounds a side has to win", m.rounds || mode.rounds, v => put(x => { x.rounds = v; }, "rounds"), { min: 1, max: 10, step: 1 })
                : this.number("Points to win", m.score, v => put(x => { x.score = v; }), { min: 0, max: 100000, step: mode.score > 1000 ? 500 : 1 }),
            this.number(mode.rounds ? "Longest round" : "Longest match", m.minutes, v => put(x => { x.minutes = v; }), { min: mode.rounds ? 1 : 0, max: 60, unit: "min" }),
            mode.rounds ? h("p.dim", {}, "A round ends when everyone on a side has fallen. When its time runs out, the side with more players standing gets it.") : null,
            h("h3", {}, "Points"), mode.rounds ? h("p.dim", {}, "These are each player's own. The rounds decide who wins.") : null, Object.entries(POINTS).filter(([k]) => k !== "zone" || mode.zones).map(([k, t]) => this.number(t, m.points?.[k] ?? 0, v => put(x => { (x.points ??= {})[k] = v; }), { min: -1000, max: 10000, step: 10 })),
            sidesOf(d).length ? [h("h3", {}, "The two sides"), h("p.dim", {}, "One against all, hunters and hunted: give each side a name and a job. Everybody picks their side in the game's lobby."), sidesOf(d).map(s => this.side(s))] : null,
            h("p.dim.push-down", {}, "Pick something in the map to change it.")];
    }
    side({ team, lobby, name, players, words }) {
        const put = (fn, merge) => { this.set(x => fn(((x.match.sides ??= {})[team] ??= {})), merge && `side${team}:${merge}`); if (this.editor.palette.tab === "spawn") this.editor.palette.fillShelf(); }, own = this.doc.match.sides?.[team]?.name ?? "";
        return h("div.side", { "data-team": team }, h("b", {}, lobby), this.text(`${lobby} plays as`, own, v => put(x => { x.name = v; }, "name"), { most: 24, hint: lobby }),
            this.choice("How many", String(players || 0), [["0", "As many as want to"], ...[1, 2, 3, 4, 5, 6].map(n => [String(n), plural(n, "player")])], v => put(x => { x.players = Number(v) || 0; })),
            this.text("What they are told at the start", words, v => put(x => { x.words = v; }, "words"), { long: 2, most: 120, hint: "Take the sword. Nobody leaves the pit." }));
    }
    rules(d) {
        const m = d.match, put = (fn, merge) => this.set(x => fn(x.match), merge && `match:${merge}`), worth = d.things.some(t => t.worth > 0);
        return [h("h2", {}, "The rules"), this.number("Points to win", m.score, v => put(x => { x.score = v; }), { min: 0, max: 100000 }), h("p.dim", {}, m.score ? (worth ? "Squads say what each of their enemies is worth. Rules can give points too." : "Nothing gives points yet. Pick a squad and say what it is worth, or add a rule.") : "0: points do not win it."),
            this.number("Time", m.minutes, v => put(x => { x.minutes = v; }), { min: 0, max: 120, unit: "min" }),
            m.minutes ? this.choice("When the time is up", m.end ?? "lose", [["lose", "It is lost"], ["win", "It is won"]], v => put(x => { x.end = v; })) : null,
            this.number("Lives for everybody together", m.lives, v => put(x => { x.lives = v; }), { min: 0, max: 100 }), m.lives ? null : h("p.dim", {}, "0: as many as it takes."),
            d.steps.length ? h("p.dim", {}, "It is also won when the last step ends.") : null, this.strength(d), h("p.dim.push-down", {}, "Pick something in the level to change it.")];
    }
    several(ids) {
        const types = ids.map(id => thing(this.doc, id)?.type), squads = ids.filter((id, i) => types[i] === "squad");
        return [h("h2", {}, `${ids.length} things picked`), h("p.dim", {}, "Drag one and they all move."),
            squads.length > 1 ? h("button.button", { onclick: () => this.set(d => { const keep = thing(d, squads[0]); for (const id of squads.slice(1)) for (const m of thing(d, id).members) { const same = keep.members.find(x => x.enemy === m.enemy); if (same) same.count += m.count; else keep.members.push(m); } d.things = d.things.filter(t => !squads.slice(1).includes(t.id)); this.editor.picked = new Set([squads[0]]); }) }, "Join the squads into one") : null,
            h("div.foot", {}, h("button.quiet", { onclick: () => this.editor.duplicate() }, icon("copy"), "Copy"), h("button.quiet", { onclick: () => this.editor.remove() }, icon("trash"), "Take away"))];
    }

    thing(t) {
        if (!t) return this.nothing();
        const e = this.editor, put = (fn, merge) => this.set(d => fn(thing(d, t.id)), merge && `${merge}:${t.id}`), name = () => this.text("Name", t.name, v => put(x => { x.name = v; }, "name"));
        const facing = () => this.slider("Facing", Math.round(t.yaw ?? 0), v => put(x => { x.yaw = v; }, "yaw"), { min: 0, max: 359, step: 1, unit: "degrees" });
        const head = h("h2.with-icon", {}, icon(t.type), { squad: "Squad", prop: "Prop", zone: "Trigger zone", marker: "Marker", device: "Device", start: t.checkpoint ? "Checkpoint" : "Start", spawn: t.team ? `${sidesOf(this.doc)[t.team - 1]?.name ?? TEAMS[t.team]} begins here` : "Players come back here", relic: ITEMS[t.item]?.name ?? "Relic", capture: `Zone ${t.letter}`, ammo: t.ammo === "heavy" ? "Heavy ammo" : "Special ammo" }[t.type]);
        if (t.type === "squad") return [head, name(), this.members(t, put),
            h("fieldset.choices", {}, h("legend", {}, "What they do"), Object.entries(BEHAVIOURS).map(([k, b]) => h("label", {}, h("input", { type: "radio", name: "does", checked: (t.behaviour ?? "fight") === k, onchange: () => put(x => { x.behaviour = k; }) }), h("span", {}, h("b", {}, b.name), h("small", {}, b.about))))),
            t.points?.length ? h("div.line", {}, h("span.dim", {}, `${plural(t.points.length, "spot")} set by hand`), h("button.quiet", { onclick: () => put(x => { delete x.points; }) }, "Back to rows"))
                : [this.slider("Room between them", t.spread ?? 2, v => put(x => { x.spread = v; }, "spread"), { min: 1, max: 8, step: 0.5, unit: "m" }), facing()],
            h("button.quiet.wide", { onclick: () => this.points(t) }, icon("marker"), t.points?.length ? "Set the spots again" : "Set each spot by hand"),
            this.doc.kind === "mode" ? this.number("Points for each of them", t.worth ?? 0, v => put(x => { x.worth = v; }), { min: 0, max: 10000 }) : null,
            this.uses(t) ?? this.bringIn(t), this.foot(t)];
        if (t.type === "device") return [head, name(), this.text("Words on screen", t.prompt, v => put(x => { x.prompt = v; }, "prompt"), { most: 48, hint: "Hold to use" }),
            this.slider("Held for", t.hold ?? 1, v => put(x => { x.hold = v; }, "hold"), { min: 0.25, max: 10, step: 0.25, unit: "seconds" }), this.slider("Can be used from", t.reach ?? 2.5, v => put(x => { x.reach = v; }, "reach"), { min: 1, max: 8, step: 0.5, unit: "m away" }),
            h("label.tick", {}, h("input", { type: "checkbox", checked: t.hidden, onchange: ev => put(x => { x.hidden = ev.target.checked; }) }), "Hidden until a step or rule brings it out"), this.uses(t) ?? this.useFor(t), this.foot(t)];
        if (t.type === "relic") return [head, h("p.dim", {}, `${ITEMS[t.item]?.about ?? ""}.`), e.crucible ? null : name(), facing(), this.place(t),
            e.crucible ? null : h("label.tick", {}, h("input", { type: "checkbox", checked: t.hidden, onchange: ev => put(x => { x.hidden = ev.target.checked; }) }), "Hidden until a step or rule brings it out"), this.uses(t), this.foot(t)];
        if (t.type === "prop") {
            const known = (e.place?.props ?? []).find(p => p.template === t.template) ?? (t.box ? { kind: t.kind } : null), p = known && { kind: known.kind, box: e.view.boxes.get(t.template) ?? t.box ?? known.box };
            return [head, p ? h("p.dim", {}, `${sizeText(p.box)}, ${propWord(p)}`) : null, this.place(t),
                t.type === "prop" ? this.slider("Size", t.scale ?? 1, v => put(x => { x.scale = v; }, "scale"), { min: 0.25, max: 4, step: 0.05, unit: "x" }) : null,
                h("div.line", {}, h("button.quiet", { onclick: () => { const f = e.view.level?.floor(t.position[0], t.position[1], t.position[2] + (p?.box?.[5] ?? 1)); if (f) e.move(t.id, { position: [t.position[0], t.position[1], Math.round((f.point.z - (p?.box?.[2] ?? 0) * (t.scale ?? 1)) * 1000) / 1000] }); } }, "Set on the ground"), h("button.quiet", { onclick: () => put(x => { const y = Math.atan2(2 * (x.rotation[3] * x.rotation[2]), 1 - 2 * x.rotation[2] ** 2); x.rotation = [0, 0, Math.sin(y / 2), Math.cos(y / 2)]; }) }, "Stand upright")),
                this.uses(t), this.foot(t)];
        }
        if (t.type === "zone") return [head, name(), this.choice("Shape", t.shape, [["box", "Box"], ["cylinder", "Circle"]], v => put(x => { x.shape = v; })),
            h("div.three", {}, (t.shape === "cylinder" ? [["Across", 0], ["Height", 2]] : [["Length", 0], ["Width", 1], ["Height", 2]]).map(([l, k]) => this.number(l, t.size[k], v => put(x => { x.size[k] = v; if (x.shape === "cylinder" && k === 0) x.size[1] = v; }), { min: 0.5, max: 200, step: 0.5, unit: "m" }))),
            t.shape === "box" ? facing() : null, this.uses(t) ?? this.ruleFor(t), this.foot(t)];
        if (t.type === "spawn") return [head, this.choice("Who and when", String(t.team ?? 0), [...sidesOf(this.doc).map(x => [String(x.team), `${x.name}, at the start`]), ["0", "Everybody, when they come back"]], v => put(x => { x.team = Number(v); })), facing(), this.foot(t)];
        if (t.type === "start") return [head, t.checkpoint ? name() : null, h("p.dim", {}, t.checkpoint ? "Guardians come back here once a step or a rule turned it on." : "Guardians arrive here."), facing(), this.uses(t), this.foot(t)];
        return [head, t.type === "marker" ? name() : null, this.place(t), this.foot(t)];
    }

    members(t, put) {
        const kinds = this.editor.place?.enemies ?? {}, n = bodies(t);
        return h("div.members", {}, h("span.line", {}, h("h3", {}, "Who is in it"), h("span.dim", {}, `${n} of ${LIMITS.squad}`)), t.members.map((m, i) => h("div.member", {}, this.editor.palette.tile({ template: Number.parseInt(m.enemy.split(":")[0], 16), title: "", on: () => {} }).firstChild, h("span", {}, h("b", {}, m.name), h("small", {}, m.weapon ?? "")),
            h("span.stepper", {}, h("button", { "aria-label": `One ${m.name} less`, onclick: () => put(x => { if (--x.members[i].count < 1) x.members.splice(i, 1); }) }, icon("minus", 14)), h("output", {}, m.count), h("button", { "aria-label": `One ${m.name} more`, disabled: n >= LIMITS.squad, onclick: () => put(x => { x.members[i].count++; }) }, icon("plus", 14))))),
            h("button.quiet.wide", { disabled: t.members.length >= LIMITS.kindsInSquad, onclick: ev => menu(ev.currentTarget, Object.values(kinds).filter(k => k.model && !t.members.some(m => m.enemy === k.key)).map(k => ({ text: k.name, about: [k.weapon, k.race].filter(Boolean).join(", "), do: () => put(x => { x.members.push({ enemy: k.key, name: k.name, weapon: k.weapon ?? undefined, count: 1 }); }) }))) }, icon("plus"), "Add another kind"));
    }
    // Each body's spot, one click after the other.
    points(t) {
        const e = this.editor, want = bodies(t), got = [];
        const step = () => {
            e.view.startPlacing({ stay: true, make: (position, yaw) => ({ type: "marker", position, yaw, area: e.area }) });
            e.after = null;
            e.say(`Click where number ${got.length + 1} of ${want} stands. Esc keeps the spots so far.`);
        };
        const was = e.placed.bind(e), stop = e.stopPlacing.bind(e);
        e.placed = (p, yaw) => { got.push([...p, yaw]); if (got.length < want) step(); else e.stopPlacing(); };
        e.stopPlacing = () => { e.placed = was; e.stopPlacing = stop; stop(); if (got.length) this.set(d => { thing(d, t.id).points = got; }); e.pick(t.id); };
        step();
    }

    bringIn(t) {
        if (this.editor.crucible) return null;
        const steps = this.doc.steps;
        return h("div.uses", {}, h("h3", {}, "Nobody brings them in yet"), steps.length ? h("button.button", { onclick: ev => menu(ev.currentTarget, steps.map(s => ({ text: s.title || STEPS[s.kind].name, about: s.waves ? "Joins its first wave" : "Comes in when it begins", icon: s.kind, do: () => this.set(d => { const x = d.steps.find(q => q.id === s.id); if (x.waves) x.waves[0].push(t.id); else x.begin.push({ do: "spawn", squad: t.id }); }) }))) }, "Bring them in with a step") : null,
            h("button.button", { onclick: () => { const s = this.editor.story.addStep("defeat", { waves: [[t.id]] }); this.editor.story.open({ step: s.id }); } }, "Make a step: defeat them"));
    }
    useFor(t) { return h("div.uses", {}, h("h3", {}, "Nothing waits for it yet"), h("button.button", { onclick: () => { const s = this.editor.story.addStep("use", { device: t.id, title: t.name }); this.editor.story.open({ step: s.id }); } }, "Make a step: use it"), h("button.button", { onclick: () => this.editor.story.addRule({ event: "used", device: t.id }) }, "When it is used...")); }
    ruleFor(t) { return this.editor.crucible ? null : h("div.uses", {}, h("h3", {}, "Nothing uses it yet"), h("button.button", { onclick: () => { const s = this.editor.story.addStep("reach", { zone: t.id, title: `Go to ${t.name}` }); this.editor.story.open({ step: s.id }); } }, "Make a step: go here"), h("button.button", { onclick: () => this.editor.story.addRule({ event: "enter", zone: t.id }) }, "When a Guardian enters...")); }

    // ---- what stands in the way

    problems(list = check(this.doc, this.editor.places)) {
        this.list = true;
        this.editor.picked = new Set(); this.editor.view.select([]); this.editor.story.current = null;
        const row = p => h("li", {}, h("button.link", { onclick: () => { this.list = false; if (p.thing) this.editor.goTo(p.thing); else if (p.step || p.rule) this.editor.story.open(p); } }, p.text)), stops = list.filter(p => p.level === "stop"), notes = list.filter(p => p.level === "note");
        fill(this.el, h("h2", {}, stops.length ? `${plural(stops.length, "thing")} to fix before it can be played` : "Ready to play"), stops.length ? h("ul.problems.stop", {}, stops.map(row)) : null, notes.length ? [h("h3", {}, "Good to know"), h("ul.problems", {}, notes.map(row))] : null,
            h("div.foot", {}, h("button.quiet", { onclick: () => { this.list = false; this.draw(); } }, icon("close"), "Close")));
    }
}
