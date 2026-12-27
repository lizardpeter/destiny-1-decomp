// SPDX-License-Identifier: GPL-2.0-or-later
// The story along the bottom: the steps in their order and the rules beside them, and the details of the one that is open.
import { add, fill, h, icon, menu, plural } from "./dom.js";
import { ACTIONS, EVENTS, LIMITS, STEPS, THINGS, bodies, clone, forget, newId, newRule, newStep, thing, thingsOf, waveSquads } from "../shared/format.mjs";
import { scriptTab } from "./script.js";

const WHO = ["Ghost", "The Speaker", "Zavala", "Ikora", "Cayde-6", "Eris Morn", "Mara Sov", "Variks", "Lord Shaxx", "Your Fireteam"];

export class Story {
    constructor(editor) { this.editor = editor; this.el = h("footer.story", { "aria-label": "Story" }); this.tab = "steps"; this.current = null; }
    get doc() { return this.editor.doc; }
    set(fn, merge) { this.editor.store.change(fn, { merge, quiet: Boolean(merge) }); }

    open(what) { this.current = what.step ? { step: what.step } : { rule: what.rule }; this.tab = what.step ? "steps" : "rules"; this.editor.picked = new Set(); this.editor.view.select(this.used()); this.editor.inspector.draw(); this.draw(); }
    // What the open step or rule uses, framed in the level while it is open.
    used() { const s = this.now(); if (!s) return []; return [...new Set([...(s.waves ?? []).flat(), s.zone, s.device, s.boss, s.checkpoint, ...(s.begin ?? []).map(a => a.squad), ...(s.end ?? []).map(a => a.squad), s.when?.zone, s.when?.squad, ...(s.then ?? []).map(a => a.squad)].filter(Boolean))].filter(id => thing(this.doc, id)?.area === this.editor.area); }
    now() { return this.current?.step ? this.doc.steps.find(s => s.id === this.current.step) : this.current?.rule ? this.doc.rules.find(r => r.id === this.current.rule) : null; }

    addStep(kind, more = {}) { const s = { ...newStep(kind), ...more }; this.set(d => { const at = this.current?.step ? d.steps.findIndex(x => x.id === this.current.step) + 1 : d.steps.length; d.steps.splice(at, 0, s); }); return s; }
    addRule(when) { const r = newRule(); if (when) r.when = when; this.set(d => { d.rules.push(r); }); this.open({ rule: r.id }); }

    brief(s) {
        const name = id => thing(this.doc, id)?.name || null, squads = waveSquads(s), n = [...new Set([...squads, s.boss].filter(Boolean))].reduce((k, id) => k + bodies(thing(this.doc, id) ?? {}), 0);
        return { reach: name(s.zone) ?? "No zone yet", use: name(s.device) ?? "No device yet", wait: `${s.seconds} seconds`, hold: `${s.seconds} seconds, ${plural(n, "enemy", "enemies")}`, defeat: squads.length ? `${plural(s.waves.length, "wave")}, ${plural(n, "enemy", "enemies")}` : "No squads yet", boss: name(s.boss) ?? "No boss yet" }[s.kind];
    }

    draw() {
        if (this.editor.crucible) { this.el.hidden = true; document.body.classList.add("no-story"); return; }
        document.body.classList.remove("no-story");
        document.body.classList.toggle("scripting", this.tab === "script");
        const d = this.doc, steps = this.tab === "steps";
        if (this.tab === "script" && this.written) return this.written.refresh();
        const tabs = h("nav.story-tabs", {}, h("button", { "aria-pressed": String(steps), onclick: () => { this.tab = "steps"; this.draw(); } }, icon("flag"), "Steps"), h("button", { "aria-pressed": String(this.tab === "rules"), onclick: () => { this.tab = "rules"; this.draw(); } }, icon("rule"), "Rules", d.rules.length ? h("i", {}, d.rules.length) : null),
            h("button", { "aria-pressed": String(this.tab === "script"), onclick: () => { this.tab = "script"; this.draw(); } }, icon("code"), "Script", d.script?.trim() ? h("i", {}, d.script.trim().split("\n").length) : null));
        this.written = null;
        if (this.tab === "script") { this.written = scriptTab(this.editor); fill(this.el, tabs, this.written.el); return; }
        const scroll = this.track?.scrollLeft ?? 0;
        this.track = h("ol.track", { class: steps ? "" : "rules" }, steps ? [
            d.steps.map((s, i) => h("li", { draggable: "true", ondragstart: e => { e.dataTransfer.setData("text/forge-step", s.id); }, ondragover: e => { e.preventDefault(); e.currentTarget.classList.add("drop"); }, ondragleave: e => e.currentTarget.classList.remove("drop"), ondrop: e => { e.preventDefault(); this.moveStep(e.dataTransfer.getData("text/forge-step"), i); } },
                h("button.step", { "aria-current": String(this.current?.step === s.id), onclick: () => this.open({ step: s.id }) }, h("span.step-no", {}, i + 1), icon(s.kind, 20), h("span", {}, h("b", {}, s.title || STEPS[s.kind].name), h("small", {}, this.brief(s))), s.checkpoint ? h("span.step-flag", { title: "Checkpoint" }, icon("flag", 13)) : null))),
            h("li", {}, h("button.step.add", { onclick: e => this.stepMenu(e.currentTarget) }, icon("plus"), h("span", {}, h("b", {}, d.steps.length ? "Add a step" : "Add the first step"), h("small", {}, d.steps.length ? "" : d.kind === "mode" ? "Only if it has a way to follow" : "What should Guardians do first?"))))]
            : [d.rules.map(r => h("li", {}, h("button.step", { "aria-current": String(this.current?.rule === r.id), onclick: () => this.open({ rule: r.id }) }, icon("rule", 20), h("span", {}, h("b", {}, this.when(r)), h("small", {}, r.then.map(a => this.then(a)).join(", ") || "Nothing happens yet"))))),
                h("li", {}, h("button.step.add", { onclick: () => this.addRule() }, icon("plus"), h("span", {}, h("b", {}, "Add a rule"), h("small", {}, d.rules.length ? "" : "When something happens, do something"))))]);
        fill(this.el, tabs, this.track);
        this.track.scrollLeft = scroll;
    }
    when(r) { const n = id => thing(this.doc, id)?.name ?? "...", w = r.when, s = this.doc.steps.find(x => x.id === w.step)?.title ?? "..."; return { enter: `Someone enters ${n(w.zone)}`, dead: `${n(w.squad)} is dead`, left: `${w.count ?? 1} left of ${n(w.squad)}`, begin: `"${s}" begins`, end: `"${s}" ends`, used: `${n(w.device)} is used`, inside: `Each second in ${n(w.zone)}`, time: r.again ? `Every ${w.seconds ?? 30} seconds` : `After ${w.seconds ?? 30} seconds`, death: "A Guardian dies", points: `${w.count ?? 1} points` }[w.event] ?? "..."; }
    then(a) { const n = id => thing(this.doc, id)?.name ?? "..."; return { spawn: `bring in ${n(a.squad)}`, remove: `take ${n(a.squad)} away`, say: `${a.who || "someone"} speaks`, scene: "play a scene", checkpoint: `checkpoint ${n(a.start)}`, wait: `wait ${a.seconds ?? 0} s`, show: `show ${n(a.device)}`, hide: `hide ${n(a.device)}`, big: `"${a.text ?? ""}"`, points: `${a.amount > 0 ? "+" : ""}${a.amount ?? 0} points`, win: "win", lose: "lose" }[a.do] ?? a.do; }
    stepMenu(at) { menu(at, Object.entries(STEPS).map(([k, s]) => ({ text: s.name, about: s.about, icon: k, do: () => { const x = this.addStep(k); this.open({ step: x.id }); } }))); }
    moveStep(id, to) { this.set(d => { const from = d.steps.findIndex(s => s.id === id); if (from < 0) return; const [s] = d.steps.splice(from, 1); d.steps.splice(to, 0, s); }); }

    // ---- the open one, on the right

    details() {
        const s = this.now();
        if (!s) { this.current = null; return this.editor.inspector.nothing(); }
        return this.current.step ? this.step(s) : this.rule(s);
    }

    step(s) {
        const I = this.editor.inspector, d = this.doc, i = d.steps.indexOf(s), put = (fn, merge) => this.set(x => fn(x.steps.find(q => q.id === s.id)), merge && `${merge}:${s.id}`), after = () => this.editor.view.select(this.used());
        const own = {
            reach: () => [I.which("zone", s.zone, v => put(x => { x.zone = v; }), "Zone"), !thingsOf(d, "zone").length ? h("p.dim", {}, "Place a trigger zone in the level first.") : null],
            use: () => I.which("device", s.device, v => put(x => { x.device = v; }), "Device"),
            wait: () => I.slider("For", s.seconds, v => put(x => { x.seconds = v; }, "seconds"), { min: 1, max: 120, step: 1, unit: "seconds" }),
            hold: () => [I.slider("For", s.seconds, v => put(x => { x.seconds = v; }, "seconds"), { min: 10, max: 600, step: 5, unit: "seconds" }), this.waves(s, put, "These come one after the other and start over until the time is up.")],
            defeat: () => [this.waves(s, put), s.waves.length > 1 ? I.slider("Next wave when this many are left", s.left ?? 0, v => put(x => { x.left = v; }, "left"), { min: 0, max: 10, step: 1, unit: "" }) : null],
            boss: () => [I.which("squad", s.boss, v => put(x => { x.boss = v; }), "Boss"), this.waves(s, put, "Helpers: a new wave comes whenever the last one is dead, as long as the boss stands.", true)],
        }[s.kind]();
        return [h("h2.with-icon", {}, icon(s.kind), `Step ${i + 1}`),
            I.choice("What happens", s.kind, Object.entries(STEPS).map(([k, x]) => [k, x.name]), v => put(x => { const n = newStep(v); for (const [k, val] of Object.entries(n)) if (!(k in x)) x[k] = val; x.kind = v; if (["defeat", "hold", "boss"].includes(v)) x.waves ??= [[]]; })),
            I.text("Objective on screen", s.title, v => put(x => { x.title = v; }, "title"), { most: 60, hint: STEPS[s.kind].name }),
            own,
            I.choice("Checkpoint when it begins", s.checkpoint, [[null, "None"], ...d.things.filter(t => t.type === "start").map(t => [t.id, t.name || "Start"])], v => put(x => { x.checkpoint = v; })),
            this.lines(s, put),
            this.actions("When it begins", s.begin ?? [], fn => put(x => { x.begin ??= []; fn(x.begin); })),
            this.actions("When it ends", s.end ?? [], fn => put(x => { x.end ??= []; fn(x.end); })),
            h("div.foot", {}, h("button.quiet", { disabled: i === 0, onclick: () => this.moveStep(s.id, i - 1), "aria-label": "Earlier" }, icon("left"), "Earlier"), h("button.quiet", { disabled: i === d.steps.length - 1, onclick: () => this.moveStep(s.id, i + 1), "aria-label": "Later" }, "Later", icon("right")),
                h("button.quiet", { onclick: () => { this.set(x => { x.steps = x.steps.filter(q => q.id !== s.id); for (const r of x.rules) if (r.when.step === s.id) r.when.step = null; }); this.current = null; this.editor.view.select([]); this.editor.inspector.draw(); this.draw(); } }, icon("trash"), "Take out"))];
    }

    waves(s, put, about, optional) {
        const d = this.doc, name = id => { const t = thing(d, id); return t ? `${t.name} (${bodies(t)})` : "?"; }, taken = new Set(waveSquads(s)), all = thingsOf(d, "squad").filter(t => t.id !== s.boss);
        return h("div.waves", {}, about ? h("p.dim", {}, about) : null, s.waves.map((w, i) => h("div.wave", {}, h("span.line", {}, h("h3", {}, s.waves.length > 1 ? `Wave ${i + 1}` : "Squads"), s.waves.length > 1 ? h("button.quiet", { "aria-label": `Take wave ${i + 1} out`, onclick: () => put(x => { x.waves.splice(i, 1); }) }, icon("close", 14)) : null),
            h("div.chips", {}, w.map(id => h("span.chip", {}, h("button.link", { onclick: () => this.editor.view.focusOn(id) }, name(id)), h("button", { "aria-label": `Take ${name(id)} out`, onclick: () => put(x => { x.waves[i] = x.waves[i].filter(q => q !== id); }) }, icon("close", 12)))),
                h("button.chip.add", { onclick: e => { const free = all.filter(t => !w.includes(t.id)); menu(e.currentTarget, free.length ? free.map(t => ({ text: t.name, about: `${bodies(t)} in it${taken.has(t.id) ? ", already in another wave" : ""}`, icon: "squad", do: () => put(x => { x.waves[i].push(t.id); }) })) : [h("p.dim", {}, "Place a squad in the level first.")]); } }, icon("plus", 12), "Squad")))),
            h("button.quiet.wide", { onclick: () => put(x => { x.waves.push([]); }) }, icon("plus"), "Another wave"));
    }

    lines(s, put) {
        return h("div.lines", {}, h("h3", {}, "Said when it begins"), (s.say ?? []).map((l, i) => h("div.said", {}, h("span.line", {}, h("input", { list: "who", value: l.who ?? "", placeholder: "Who", "aria-label": "Who speaks", "data-key": `who${i}`, maxLength: 24, oninput: e => put(x => { x.say[i].who = e.target.value; }, `who${i}`) }), h("button.quiet", { "aria-label": "Take this line out", onclick: () => put(x => { x.say.splice(i, 1); }) }, icon("close", 14))),
            h("textarea", { rows: 2, "aria-label": "What is said", "data-key": `say${i}`, maxLength: LIMITS.text, oninput: e => put(x => { x.say[i].text = e.target.value; x.say[i].seconds = secondsFor(e.target.value); }, `say${i}`) }, l.text ?? ""))),
            h("datalist", { id: "who" }, WHO.map(w => h("option", { value: w }))), h("button.quiet.wide", { onclick: () => put(x => { x.say ??= []; x.say.push({ who: x.say.at(-1)?.who ?? "Ghost", text: "", seconds: 3 }); }) }, icon("say"), "Add a line"));
    }

    actions(title, list, put) {
        const I = this.editor.inspector, scenes = this.editor.place?.scenes ?? [], mode = this.doc.kind === "mode", out = [...thingsOf(this.doc, "device"), ...thingsOf(this.doc, "relic")];
        const field = (a, i, k) => ({
            squad: () => I.which("squad", a.squad, v => put(l => { l[i].squad = v; }), "Squad"), device: () => I.choice("Which", a.device, [[null, "Choose one"], ...out.map(t => [t.id, t.name])], v => put(l => { l[i].device = v; })),
            amount: () => I.number("How many", a.amount ?? 10, v => put(l => { l[i].amount = v; }), { min: -10000, max: 10000 }),
            start: () => I.choice("Where", a.start, [[null, "Choose one"], ...this.doc.things.filter(t => t.type === "start").map(t => [t.id, t.name || "Start"])], v => put(l => { l[i].start = v; })),
            scene: () => I.choice("Scene", a.scene, [[null, "Choose one"], ...scenes.map(r => [`${r.bundle}:${r.index}`, `${r.name.replace(/^.*\./, "").replace(/_/g, " ")}${r.seconds > 0 ? ` (${Math.round(r.seconds)} s)` : ""}`])], v => put(l => { l[i].scene = v; })),
            who: () => I.text("Who", a.who, v => put(l => { l[i].who = v; }), { most: 24 }), text: () => I.text(a.do === "big" ? "Words" : "Says", a.text, v => put(l => { l[i].text = v; l[i].seconds = secondsFor(v); }), { most: a.do === "big" ? 40 : LIMITS.text, long: a.do === "big" ? 0 : 2 }),
            seconds: () => (a.do === "wait" ? I.number("Seconds", a.seconds ?? 3, v => put(l => { l[i].seconds = v; }), { min: 0, max: 600 }) : null),
        })[k]?.();
        return h("div.actions", {}, title ? h("h3", {}, title) : null, list.map((a, i) => h("div.action", {}, h("span.line", {}, h("b", {}, ACTIONS[a.do]?.name ?? a.do), h("button.quiet", { "aria-label": "Take this out", onclick: () => put(l => { l.splice(i, 1); }) }, icon("close", 14))), (ACTIONS[a.do]?.takes ?? []).map(k => field(a, i, k)))),
            h("button.quiet.wide", { onclick: e => menu(e.currentTarget, Object.entries(ACTIONS).filter(([k, v]) => (k !== "scene" || scenes.length) && (!v.mode || mode) && (!["show", "hide"].includes(k) || out.length)).map(([k, v]) => ({ text: v.name, do: () => put(l => { l.push({ do: k, ...(k === "say" ? { who: "Ghost", text: "", seconds: 3 } : k === "wait" ? { seconds: 3 } : k === "points" ? { amount: 10 } : k === "big" ? { text: "" } : {}) }); }) }))) }, icon("plus"), "Add something"));
    }

    rule(r) {
        const I = this.editor.inspector, put = fn => this.set(x => fn(x.rules.find(q => q.id === r.id))), w = r.when;
        const takes = { zone: () => I.which("zone", w.zone, v => put(x => { x.when.zone = v; }), "Zone"), squad: () => I.which("squad", w.squad, v => put(x => { x.when.squad = v; }), "Squad"), device: () => I.which("device", w.device, v => put(x => { x.when.device = v; }), "Device"),
            step: () => I.choice("Step", w.step, [[null, "Choose one"], ...this.doc.steps.map((s, i) => [s.id, `${i + 1}. ${s.title || STEPS[s.kind].name}`])], v => put(x => { x.when.step = v; })), count: () => I.number(w.event === "points" ? "Points" : "How many are left", w.count ?? 1, v => put(x => { x.when.count = v; }), { min: 1, max: w.event === "points" ? 100000 : 15 }),
            seconds: () => I.number("Seconds", w.seconds ?? 30, v => put(x => { x.when.seconds = v; }), { min: 1, max: 3600 }) }, mode = this.doc.kind === "mode";
        return [h("h2.with-icon", {}, icon("rule"), "Rule"), I.choice("When", w.event, Object.entries(EVENTS).filter(([, v]) => !v.mode || mode).map(([k, v]) => [k, v.name]), v => put(x => { x.when = { event: v, zone: null, squad: null, device: null, step: null, count: 1 }; })), EVENTS[w.event]?.takes.map(k => takes[k]()),
            this.actions("Then", r.then, fn => put(x => fn(x.then))), ["begin", "end", "points", "inside"].includes(w.event) ? null : h("label.tick", {}, h("input", { type: "checkbox", checked: r.again, onchange: e => put(x => { x.again = e.target.checked; }) }), "Every time, not just the first"),
            h("div.foot", {}, h("button.quiet", { onclick: () => { this.set(x => { x.rules = x.rules.filter(q => q.id !== r.id); }); this.current = null; this.editor.inspector.draw(); this.draw(); } }, icon("trash"), "Take out"))];
    }
}
export const secondsFor = text => Math.max(2, Math.min(12, Math.round((1 + String(text).length / 15) * 2) / 2));
