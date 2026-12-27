// SPDX-License-Identifier: GPL-2.0-or-later
// Trying a creation out: the test run without the game, and playing it. Both are windows over the editor; closing the
// window of a running game leaves the game open, and the button in the bar brings the window back.
import { fill, get, h, icon, plural, post, tell } from "./dom.js";
import { check, MODES, sidesOf, STEPS, thing, versus } from "../shared/format.mjs";

const PHASES = { building: "Building", checking: "Checking", starting: "Starting", running: "Playing", closing: "Closing", testing: "Test run" }, clock = s => `${Math.floor(s / 60)}:${String(Math.round(s % 60)).padStart(2, "0")}`;
let open;

export const busy = s => s.phase in PHASES;

function windowOf(editor, title) {
    open?.close();
    const body = h("div.dialog-body"), foot = h("div.dialog-foot"), d = h("dialog.dialog.wide", {}, h("h2", {}, title), body, foot), w = { d, body, foot, editor, on: true, close() { w.on = false; if (d.open) d.close(); } };
    d.addEventListener("close", () => { w.on = false; d.remove(); if (open === w) open = undefined; });
    document.body.append(d);
    d.showModal();
    return (open = w);
}
const buttons = (w, ...list) => fill(w.foot, list.map(b => b && h("button.button", { class: b.main ? "main" : "", disabled: b.off, onclick: async () => { try { if ((await b.do?.()) !== false) w.close(); } catch (e) { tell(e.message, "bad", 8000); } } }, b.icon && icon(b.icon), b.text)));

// What stands in the way, before anything is built.
async function ready(editor) {
    const stops = check(editor.doc, editor.places).filter(p => p.level === "stop");
    if (stops.length) { editor.inspector.problems(); tell(`${plural(stops.length, "thing")} to fix first. The list is on the right.`, "bad"); return false; }
    await editor.store.save();
    return true;
}
// Looks at the session until `done` says so.
async function follow(w, draw) {
    while (w.on) {
        let s;
        try { s = await get("session"); } catch (e) { fill(w.body, h("p", {}, e.message)); return; }
        if (!w.on || draw(s) === false) return;
        await new Promise(r => setTimeout(r, 700));
    }
}
const failure = s => [h("p.stopped", {}, s.message), s.session ? h("p.dim", {}, "What the game's servers said is in ", h("code", {}, s.session)) : null];
// The way through the story, with what is done and where it stands.
const way = (doc, s) => h("ol.way", {}, doc.steps.map((x, i) => h("li", { class: s.over?.includes(x.id) ? "done" : s.step === x.id ? "now" : "" }, h("span.step-no", {}, i + 1), icon(x.kind, 16), h("span", {}, x.title || STEPS[x.kind].name))));

// ---- the test run

export async function testWindow(editor) {
    if (!await ready(editor)) return;
    const w = windowOf(editor, "Test run"), doc = editor.doc;
    fill(w.body, h("p", {}, "Forge plays your creation from start to end without the game, in a few seconds, with the same scripts the game's servers will run."));
    buttons(w, { text: "Stop", do: async () => { await post("stop"); } });
    try { await post("test", doc); } catch (e) { fill(w.body, h("p.stopped", {}, e.message)); return buttons(w, { text: "Close", main: true }); }
    follow(w, s => {
        if (s.phase === "tested" && s.result) { result(w, editor, s); return false; }
        if (s.phase === "failed" || s.phase === "tested" || s.phase === "idle") { fill(w.body, failure(s)); buttons(w, { text: "Close", main: true }); return false; }
        fill(w.body, h("p", {}, s.message), s.progress ? [h("p.big-clock", {}, clock(s.progress.seconds)), way(doc, { step: s.progress.step, over: doc.steps.slice(0, doc.steps.findIndex(x => x.id === s.progress.step)).map(x => x.id) })] : null);
        return true;
    });
}

function result(w, editor, s) {
    const doc = editor.doc, r = s.result, name = id => thing(doc, id)?.name || "a squad", times = new Map(), go = (what, text) => h("button.link", { onclick: () => { w.close(); editor.story.open(what); } }, text);
    for (const e of r.events) { if (e.type === "step" && !times.has(e.id)) times.set(e.id, [e.at]); if (e.type === "over") times.get(e.id)?.splice(1, 1, e.at); }
    const quiet = [...r.quiet.rules.map(id => { const x = doc.rules.find(q => q.id === id); return x && [go({ rule: id }, editor.story.when(x)), " never happened in this run."]; }), ...r.quiet.squads.map(id => [h("button.link", { onclick: () => { w.close(); editor.goTo(id); } }, name(id)), " never came in."])].filter(Boolean);
    fill(w.body, h("p", {}, r.ok ? `It holds together from start to end. At a walk it takes about ${Math.max(1, Math.round(r.seconds / 60))} minutes; fighting real enemies takes longer.` : "Something does not work yet:"),
        r.trouble.length ? h("ul.problems.stop", {}, r.trouble.map(t => h("li", {}, t))) : null,
        h("ol.way", {}, doc.steps.map((x, i) => { const t = times.get(x.id); return h("li", { class: t?.[1] !== undefined ? "done" : "" }, h("span.step-no", {}, i + 1), icon(x.kind, 16), h("span", {}, go({ step: x.id }, x.title || STEPS[x.kind].name)), h("small", {}, t ? (t[1] === undefined ? "never ended" : clock(t[0])) : "never began")); })),
        quiet.length ? [h("h3", {}, "Good to know"), h("ul.problems", {}, quiet.map(q => h("li", {}, q)))] : null,
        h("p.dim", {}, `In the level: ${plural(s.report.squads, "squad")}, ${plural(s.report.props, "prop")}.`),
        s.report.names === undefined ? null : h("p.dim", {}, `New names in ${plural(s.report.names, "place")} of the game.${s.report.unknown?.length ? ` This game does not have: ${s.report.unknown.join(", ")}.` : ""}`));
    buttons(w, { text: "Close", main: !r.ok }, r.ok && { text: "Play", icon: "play", main: true, do: async () => { w.close(); await playWindow(editor); return false; } });
}

// ---- playing

export async function playWindow(editor) {
    const now = await get("session").catch(e => (tell(e.message, "bad"), null));
    if (!now) return;
    if (now.kind === "play" && ["starting", "running", "closing"].includes(now.phase)) return playing(windowOf(editor, now.title), editor);
    if (!await ready(editor)) return;
    if (editor.crucible) return matchWindow(editor);
    const w = windowOf(editor, `Play "${editor.doc.title}"`), own = await get("guardian").catch(() => ({})), last = remember();
    const pick = (v, name, about, off) => h("label", {}, h("input", { type: "radio", name: "who", value: v, disabled: off, checked: off ? false : last === v || (v === "loaner" && (last !== "mine" || !own.level)) }), h("span", {}, h("b", {}, name), h("small", {}, about)));
    fill(w.body, h("p", {}, "Forge starts Project Tiger on this PC with your creation in it. Your game's files and your saves stay as they are."),
        h("fieldset.choices", {}, h("legend", {}, "Who plays"), pick("loaner", "A loaner Guardian", "Level 40 with good gear, ready at once"), pick("mine", own.level ? `Your ${own.kind}` : "Your own Guardian", own.level ? `A copy of your level ${own.level} ${own.kind} with everything worn. What it earns stays in the copy` : "There is no saved Guardian on this PC to copy", !own.level)),
        h("p.dim", {}, "Press through the title screen as always. Your creation begins by itself after that."));
    buttons(w, { text: "Not now" }, { text: "Start the game", icon: "play", main: true, do: async () => { const guardian = w.body.querySelector("input[name=who]:checked")?.value ?? "loaner"; remember(guardian); await post("play", { creation: editor.doc, guardian }); w.close(); playing(windowOf(editor, editor.doc.title), editor); return false; } });
}
// Players against players: a look around alone, or a match from the game's own lobby.
const lobby = editor => { const d = editor.doc, sides = sidesOf(d).filter(s => s.own); return h("ol.howto", {}, h("li", {}, "In the game, go to orbit. Open the Director, then Crucible, then Private Match."), h("li", {}, "Pick ", h("b", {}, editor.areaName()), " and ", h("b", {}, MODES[d.match.mode].menu), "."), sides.map(s => h("li", {}, h("b", {}, s.name), s.players === 1 ? " is one player and picks " : s.players ? ` are up to ${s.players} players and pick ` : " is everybody who picks ", h("b", {}, s.lobby), ".")), h("li", {}, "Start it.")); };
function matchWindow(editor) {
    const w = windowOf(editor, `Play "${editor.doc.title}"`), how = lobby(editor), last = remember(undefined, "forge.match") ?? "alone", sides = sidesOf(editor.doc);
    const from = sides.length && h("label.field", {}, "Begin where", h("select", {}, sides.map(s => h("option", { value: s.team }, `${s.name} begins`))));
    const pick = (v, name, about) => h("label", {}, h("input", { type: "radio", name: "what", value: v, checked: last === v, onchange: () => { how.hidden = v !== "match"; if (from) from.hidden = v === "match"; } }), h("span", {}, h("b", {}, name), h("small", {}, about)));
    how.hidden = last !== "match";
    if (from) from.hidden = last === "match";
    fill(w.body, h("p", {}, "Forge starts Project Tiger on this PC with your map in it. Your game's files and your saves stay as they are."),
        h("fieldset.choices", {}, h("legend", {}, "What for"), pick("alone", "Walk around alone", "See your map from the inside. It loads by itself once you are in orbit, without a clock or a score"), pick("match", "Play a match", "In a Private Match on this PC's own servers, with whoever is in its lobby. Forge starts one game, yours")), from || null, how);
    buttons(w, { text: "Not now" }, { text: "Start the game", icon: "play", main: true, do: async () => { const what = w.body.querySelector("input[name=what]:checked")?.value ?? "alone"; remember(what, "forge.match"); await post("play", { creation: editor.doc, alone: what === "alone" ? Number(from ? from.querySelector("select").value : 1) : 0 }); w.close(); playing(windowOf(editor, editor.doc.title), editor); return false; } });
}
const remember = (v, key = "forge.guardian") => { try { if (v) localStorage.setItem(key, v); return localStorage.getItem(key); } catch { return null; } };

const WORDS = { bring: e => `${e} came in`, take: e => `${e} went away`, used: e => `${e} was used`, checkpoint: e => `Checkpoint: ${e}`, wipe: () => "Everyone fell. The part starts over.", complete: () => "Complete.", lost: () => "The game did not report a squad. It counts as dead, so that the story goes on." };
function playing(w, editor) {
    const doc = editor.doc, match = versus(doc), name = id => thing(doc, id)?.name || "Something";
    let shape;
    follow(w, s => {
        if (["failed", "ended", "idle"].includes(s.phase)) {
            fill(w.body, s.phase === "failed" ? failure(s) : [h("p", {}, s.complete ? "You finished it." : "The game was closed."), match ? null : way(doc, s)]);
            buttons(w, { text: "Close", main: true });
            editor.session = undefined; editor.drawBar();
            return false;
        }
        editor.session = s;
        const log = (s.events ?? []).filter(e => WORDS[e.type] || ["say", "trouble", "note"].includes(e.type)).slice(-7);
        fill(w.body, h("p", {}, h("b", {}, `${PHASES[s.phase]}. `), s.message), s.note ? h("p.dim", {}, s.note) : null, match ? (s.alone ? null : lobby(editor)) : way(doc, s),
            log.length ? h("ul.log", {}, log.map(e => h("li", { class: e.type === "trouble" ? "bad" : "" }, e.type === "say" ? e.lines.map(l => `${l.who}: ${l.text}`).join(" ") : e.text ?? WORDS[e.type](name(e.id))))) : null);
        if (shape !== s.phase) {
            shape = s.phase;
            editor.drawBar();
            buttons(w, { text: "Back to the editor" }, !match && { text: "Skip this step", off: s.phase !== "running", do: async () => { await post("skip"); tell("The step will end in a moment."); return false; } }, { text: s.phase === "closing" ? "Closing..." : "Close the game", icon: "stop", off: s.phase !== "running", do: async () => { await post("stop"); return false; } });
        }
        return true;
    });
}
