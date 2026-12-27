// SPDX-License-Identifier: GPL-2.0-or-later
// Small helpers to build the page with, its icons, and how it talks to Forge's server on this PC.
export function h(tag, props = {}, ...children) {
    const [name, ...classes] = tag.split("."), el = document.createElement(name || "div");
    if (classes.length) el.className = classes.join(" ");
    for (const [k, v] of Object.entries(props ?? {})) {
        if (v === undefined || v === null || v === false) continue;
        if (k.startsWith("on")) el.addEventListener(k.slice(2), v);
        else if (k === "class") el.className += (el.className ? " " : "") + v;
        else if (k === "style" && typeof v === "object") for (const [p, x] of Object.entries(v)) el.style.setProperty(p, x);
        else if (k === "html") el.innerHTML = v;
        else if (["value", "checked", "disabled", "hidden", "selected", "tabIndex"].includes(k)) el[k] = v;
        else el.setAttribute(k, v === true ? "" : v);
    }
    add(el, children);
    return el;
}
export function add(el, children) { for (const c of [children].flat(Infinity)) if (c !== undefined && c !== null && c !== false) el.append(c.nodeType ? c : String(c)); return el; }
export function fill(el, ...children) { el.replaceChildren(); return add(el, children); }

const PATHS = {
    squad: "M12 3l5 4v6l-5 8-5-8V7zM9 10h2M13 10h2", prop: "M12 3l8 4.5v9L12 21l-8-4.5v-9zM4 7.5l8 4.5 8-4.5M12 12v9", zone: "M4 8V4h4M16 4h4v4M20 16v4h-4M8 20H4v-4M9 12h6M12 9v6",
    marker: "M12 3l6 6-6 6-6-6zM12 15v6", device: "M7 3h10v18H7zM10 7h4M12 15.5v.01M10 11h4", start: "M6 21V4M6 5h11l-3 3.5 3 3.5H6", spawn: "M12 4a3 3 0 100 6 3 3 0 000-6zM6 20c.6-4 2.8-6 6-6s5.4 2 6 6", capture: "M12 3v18M12 4l7 3-7 3M5 21h14", relic: "M19 3l2 2-9.500 9.500-2-2zM8.500 11.500l4 4M9 14l-5 5 1 1 5-5M6 12l6 6", code: "M8 7l-5 5 5 5M16 7l5 5-5 5M13.500 5l-3 14", ammo: "M4 9h16v10H4zM8 9V6h8v3M4 13h16M12 12v3",
    reach: "M5 12h13M13 6l6 6-6 6", defeat: "M12 4a8 8 0 100 16 8 8 0 000-16zM12 1v6M12 17v6M1 12h6M17 12h6", hold: "M12 3l7 3v5c0 5-3 8-7 10-4-2-7-5-7-10V6z", boss: "M4 8l4 3 4-7 4 7 4-3-2 11H6z", use: "M8 12V6.5a1.5 1.5 0 013 0V11M11 11V5a1.5 1.5 0 013 0v6M14 11.5V7a1.5 1.5 0 013 0v7c0 4-2 7-5.5 7S6 18.500 5 15l-1-3c.8-1.200 2.300-.8 3 .5L8 14", wait: "M12 4a8 8 0 100 16 8 8 0 000-16zM12 8v4l3 2",
    undo: "M9 7L4 12l5 5M4 12h10a6 6 0 016 6", redo: "M15 7l5 5-5 5M20 12H10a6 6 0 00-6 6", play: "M7 4l12 8-12 8z", check: "M4 12.500l5 5L20 6.500", plus: "M12 5v14M5 12h14", minus: "M5 12h14", trash: "M5 7h14M9 7V4h6v3M7 7l1 13h8l1-13M10 11v5M14 11v5",
    copy: "M9 9h11v11H9zM5 15H4V4h11v1", look: "M12 6c5 0 8.500 4 9.500 6-1 2-4.500 6-9.500 6s-8.500-4-9.500-6c1-2 4.500-6 9.500-6zM12 9.500a2.500 2.500 0 100 5 2.500 2.500 0 000-5z", close: "M6 6l12 12M18 6L6 18", back: "M14 6l-6 6 6 6", more: "M6 12h.01M12 12h.01M18 12h.01", up: "M6 14l6-6 6 6", down: "M6 10l6 6 6-6", left: "M14 6l-6 6 6 6", right: "M10 6l6 6-6 6",
    move: "M12 3v18M3 12h18M12 3l-2.500 2.500M12 3l2.500 2.500M12 21l-2.500-2.500M12 21l2.500-2.500M3 12l2.500-2.500M3 12l2.500 2.500M21 12l-2.500-2.500M21 12l-2.500 2.500", turn: "M19 12a7 7 0 11-2-5M19 4v4h-4", size: "M4 14v6h6M20 10V4h-6M4 20l7-7M20 4l-7 7", rule: "M6 4v7a3 3 0 003 3h9M14 10l4 4-4 4", say: "M4 5h16v11H10l-5 4v-4H4z", search: "M11 4a7 7 0 100 14 7 7 0 000-14zM16 16l5 5", save: "M12 4v11M7 10l5 5 5-5M4 20h16", open: "M12 16V5M7 10l5-5 5 5M4 20h16", keys: "M3 7h18v10H3zM7 10h.01M11 10h.01M15 10h.01M7.500 14h9", stop: "M6 6h12v12H6z", flag: "M6 21V4M6 5h11l-3 3.500 3 3.500H6", eyeoff: "M4 4l16 16M9 6.500A10 10 0 0112 6c5 0 8.500 4 9.500 6a14 14 0 01-3 3.700M6 8.300A14 14 0 002.500 12c1 2 4.500 6 9.500 6 1.300 0 2.500-.3 3.600-.7", folder: "M3 6h6l2 2h10v11H3z",
};
export function icon(name, size = 18) {
    const s = document.createElementNS("http://www.w3.org/2000/svg", "svg"), p = document.createElementNS("http://www.w3.org/2000/svg", "path");
    for (const [k, v] of Object.entries({ viewBox: "0 0 24 24", width: size, height: size, fill: "none", stroke: "currentColor", "stroke-width": 1.4, "stroke-linejoin": "miter", "aria-hidden": "true" })) s.setAttribute(k, v);
    p.setAttribute("d", PATHS[name] ?? PATHS.more);
    s.append(p);
    s.classList.add("icon");
    return s;
}

export async function get(path, params) {
    const r = await fetch(`/api/${path}${params ? "?" + new URLSearchParams(params) : ""}`);
    if (!r.ok) throw new Error((await r.json().catch(() => null))?.error ?? "Forge's window seems to be closed. Start forge.bat again.");
    return r.headers.get("content-type")?.includes("json") ? r.json() : r.arrayBuffer();
}
export async function post(path, body = {}) {
    const r = await fetch(`/api/${path}`, { method: "POST", headers: { "content-type": "application/json", "x-forge": "1" }, body: JSON.stringify(body) }).catch(() => { throw new Error("Forge's window seems to be closed. Start forge.bat again."); });
    const out = await r.json().catch(() => ({}));
    if (!r.ok) throw new Error(out.error ?? "That did not work.");
    return out;
}

// A short word at the bottom of the screen.
export function tell(text, kind = "", ms = 4200) {
    let box = document.querySelector(".tells");
    if (!box) document.body.append((box = h("div.tells", { role: "status", "aria-live": "polite" })));
    const t = h("div.tell", { class: kind }, text);
    box.append(t);
    setTimeout(() => t.remove(), ms);
}

// A menu beside a button. items: [{ text, icon?, about?, do, off? }] or an element.
export function menu(at, items) {
    document.querySelector(".menu")?.remove();
    const box = h("div.menu", { role: "menu" }, items.map(i => (i.nodeType ? i : h("button", { role: "menuitem", disabled: i.off, onclick: () => { close(); i.do(); } }, i.icon && icon(i.icon), h("span", {}, i.text, i.about && h("small", {}, i.about))))));
    document.body.append(box);
    const r = at.getBoundingClientRect(), w = box.offsetWidth, hgt = box.offsetHeight;
    box.style.left = Math.max(8, Math.min(innerWidth - w - 8, r.left)) + "px";
    box.style.top = (r.bottom + hgt + 8 < innerHeight ? r.bottom + 4 : Math.max(8, r.top - hgt - 4)) + "px";
    const away = e => { if (!box.contains(e.target)) close(); }, key = e => { if (e.key === "Escape") { close(); at.focus?.(); } };
    function close() { box.remove(); removeEventListener("pointerdown", away, true); removeEventListener("keydown", key, true); }
    setTimeout(() => { addEventListener("pointerdown", away, true); addEventListener("keydown", key, true); });
    box.querySelector("button, input")?.focus();
    return close;
}

// A window over the page.
export function dialog(title, content, buttons = []) {
    const d = h("dialog.dialog", {}, h("h2", {}, title), h("div.dialog-body", {}, content), h("div.dialog-foot", {}, buttons.map(b => h("button.button", { class: b.main ? "main" : "", onclick: async () => { if ((await b.do?.()) !== false) d.close(); } }, b.text))));
    document.body.append(d);
    d.addEventListener("close", () => d.remove());
    d.showModal();
    return d;
}

export const plural = (n, one, many = one + "s") => `${n} ${n === 1 ? one : many}`;
export const listed = l => (l.length < 2 ? l.join("") : l.slice(0, -1).join(", ") + " and " + l.at(-1));
