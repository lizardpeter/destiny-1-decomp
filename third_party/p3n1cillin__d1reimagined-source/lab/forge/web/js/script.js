// SPDX-License-Identifier: GPL-2.0-or-later
// The script tab: the maker's own lines in the game's script language, and beside them every name the creation gives it.
import { fill, h } from "./dom.js";
import { LIMITS, wordsOf } from "../shared/format.mjs";

const FIRST = `# Every script here starts together with the story. A click on a name on the right puts it in.
script hello():
    sleep(5)
    tell("Ghost", "This line comes from your own script.")
`;

export function scriptTab(editor) {
    const area = h("textarea", { spellcheck: "false", "aria-label": "Script", maxLength: LIMITS.script, placeholder: FIRST, oninput: () => keep(), onkeydown: e => {
        if (e.key === "Tab") { e.preventDefault(); put("    "); }
        // A new line begins under the last one, one step in after a colon.
        else if (e.key === "Enter" && !e.shiftKey) { e.preventDefault(); const line = area.value.slice(0, area.selectionStart).split("\n").at(-1); put("\n" + /^ */.exec(line)[0] + (/:\s*$/.test(line) ? "    " : "")); }
    } }), names = h("div.names"), el = h("div.script", {}, area, names);
    area.value = editor.doc.script ?? "";
    const keep = () => editor.store.change(d => { if (area.value.trim()) d.script = area.value; else delete d.script; }, { merge: "script", quiet: true });
    function put(text) { area.setRangeText(text, area.selectionStart, area.selectionEnd, "end"); area.focus(); keep(); }
    const entry = (code, about) => h("button", { title: "Put it in", onclick: () => { if (!area.value.trim()) area.value = FIRST; put(code); } }, code, about ? h("small", {}, about) : null);
    let shown;
    function refresh() {
        if (document.activeElement !== area && area.value !== (editor.doc.script ?? "")) area.value = editor.doc.script ?? "";
        const mode = editor.doc.kind === "mode", words = [...wordsOf(editor.doc, editor.area)], sign = JSON.stringify([mode, words.map(([w, t]) => [w, t.type])]);
        if (sign === shown) return;
        shown = sign;
        const of = (type, title, make) => { const l = words.filter(([, t]) => t.type === type); return l.length ? [h("h3", {}, title), l.map(([w, t]) => h("div", {}, make(w, t)))] : null; };
        fill(names, h("h3", {}, "Always there"), h("div", {}, entry("sleep(5)", "Wait, in seconds"), entry("sleep_until(dead_...())", "Wait until something is true"), entry('tell("Ghost", "...")', "Somebody speaks"), entry('big("...")', "Large words in the middle"), entry("deaths()", "How often Guardians died")),
            mode ? [h("h3", {}, "Points"), h("div", {}, entry("add_points(10)"), entry("get_points()"), entry("win()"), entry("lose()"))] : null,
            of("squad", "Your squads", w => [entry(`bring_${w}()`, "Comes in, again if it was there before"), entry(`left_${w}()`, "How many still stand"), entry(`dead_${w}()`, "True when all are dead"), entry(`take_${w}()`, "Goes away")]),
            of("zone", "Your zones", w => entry(`inside_${w}()`, "True while a Guardian is in it")),
            of("device", "Your devices", w => [entry(`offer_${w}()`, "Can be used from now on"), entry(`used_${w}()`, "How often it was used"), entry(`close_${w}()`, "Can no longer be used")]),
            of("start", "Your checkpoints", (w, t) => (t.checkpoint ? entry(`checkpoint_${w}()`, "Guardians come back there from now on") : null)),
            h("p.dim", {}, "The language is the one the game's own missions were written in. The test run says which line does not work."));
    }
    refresh();
    return { el, refresh };
}
