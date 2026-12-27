// SPDX-License-Identifier: GPL-2.0-or-later
import { get, h, tell } from "./dom.js";
import { View } from "./view.js";
import { Home } from "./home.js";
import { Editor } from "./editor.js";

const app = document.querySelector("#app"), stage = h("main.stage");
app.append(stage);
let editor, home, catalog;

const view = new View(stage, {
    models: template => get("model", { template }),
    on: { pick: (id, more) => (more ? editor?.pick(id, { more }) : editor?.pick(id ? (editor.picked.has(id) ? [...editor.picked] : id) : [])), place: (p, yaw, again) => editor?.placed(p, yaw, again), move: (id, change) => editor?.move(id, change), moved: () => { editor?.store.settle(); editor?.inspector.draw(); editor?.view.select(editor.picked); }, cancel: () => editor?.stopPlacing() },
});

// The list of every place in the game takes a while the first time: it says how far it is.
function wantCatalog() {
    if (catalog) return Promise.resolve(catalog);
    const bar = h("div.reading", {}, h("p", {}, "Reading your game. The first time takes a minute."), h("progress", { max: 1, value: 0 }));
    const shown = setTimeout(() => document.body.append(bar), 700), ask = setInterval(async () => { const s = await get("status").catch(() => null), p = s?.progress?.catalog; if (p) bar.querySelector("progress").value = p.done / p.of; }, 600);
    return get("catalog").then(c => (catalog = c)).finally(() => { clearTimeout(shown); clearInterval(ask); bar.remove(); });
}

async function open(id, sample = false) {
    try {
        const doc = await get("creation", { id, sample: sample ? 1 : 0 });
        home?.hide(); home = null;
        history.replaceState(null, "", `#${sample ? "sample/" : ""}${id}`);
        editor = new Editor(app, view, { doc, catalog, sample, leave: () => { editor = null; history.replaceState(null, "", "#"); goHome(); } });
        await editor.start();
        if (!catalog) wantCatalog().then(c => { if (editor) { editor.catalog = c; editor.palette.fillShelf(); } }).catch(() => {});
    } catch (e) { tell(e.message, "bad", 9000); if (!home) goHome(); }
}
async function goHome() { home = new Home(app, view, { open, catalog: wantCatalog }); try { await home.show(); } catch (e) { tell(e.message, "bad", 12000); } }

const at = decodeURIComponent(location.hash.slice(1));
if (at) open(at.replace(/^sample\//, ""), at.startsWith("sample/")); else goHome();
