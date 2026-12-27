// SPDX-License-Identifier: GPL-2.0-or-later
// Forge's own little server, for this PC only: the editor page, what it asks about the game, the creations on disk,
// the test run and the start of the game. Started by forge.bat or forge.sh, stopped by closing its window.
import { createServer } from "node:http";
import { existsSync, readFileSync } from "node:fs";
import { extname, join, normalize, sep } from "node:path";
import { spawn } from "node:child_process";
import { Worker } from "node:worker_threads";
import { APP, MOD, gameFolder } from "./lib/project.mjs";
import * as creations from "./lib/creations.mjs";
import { storyWorlds } from "./lib/build.mjs";

const PORT = Number(process.env.FORGE_PORT) || 4747, HOST = "127.0.0.1", WEB = join(MOD, "web");
// three.js is the copy the mission sandbox brings (0.188.0), from the repository Forge lies in or from the release.
const THREE = [join(MOD, "..", "..", "tools", "script-host", "sandbox", "vendor", "three", "build"), join(APP, "tools", "script-host", "sandbox", "vendor", "three", "build")].find(existsSync);
const TYPES = { ".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".mjs": "text/javascript; charset=utf-8", ".woff2": "font/woff2", ".css": "text/css; charset=utf-8", ".json": "application/json", ".svg": "image/svg+xml", ".png": "image/png", ".txt": "text/plain; charset=utf-8" };

// ---- the thread that reads the game
const reader = new Worker(new URL("./lib/reader.mjs", import.meta.url)), waiting = new Map(), progress = new Map();
let next = 1;
reader.on("message", m => {
    const w = waiting.get(m.id);
    if (!w) return;
    if (m.progress) { progress.set(w.job, m.progress); return; }
    waiting.delete(m.id);
    progress.delete(w.job);
    if (m.error) w.reject(new Error(m.error)); else w.resolve(m.result);
});
reader.on("error", e => { for (const w of waiting.values()) w.reject(e); waiting.clear(); console.error("The reader stopped:", e.message); });
const ask = (job, args) => new Promise((resolve, reject) => { const id = next++; waiting.set(id, { resolve, reject, job }); reader.postMessage({ id, job, args }); });
const same = new Map();     // one question asked twice is worked out once
const askOnce = (job, args) => { const k = job + JSON.stringify(args ?? {}); if (!same.has(k)) same.set(k, ask(job, args).finally(() => same.delete(k))); return same.get(k); };

// ---- answers
const send = (res, status, body, type = "application/json") => { const b = Buffer.isBuffer(body) || body instanceof Uint8Array ? body : Buffer.from(typeof body === "string" ? body : JSON.stringify(body)); res.writeHead(status, { "content-type": type, "content-length": b.length, "cache-control": "no-store" }); res.end(b); };
const body = req => new Promise((resolve, reject) => { const parts = []; let n = 0; req.on("data", b => { n += b.length; if (n > 32e6) { reject(new Error("Too much at once.")); req.destroy(); } else parts.push(b); }); req.on("end", () => { try { resolve(parts.length ? JSON.parse(Buffer.concat(parts).toString("utf8")) : {}); } catch { reject(new Error("That is not JSON.")); } }); req.on("error", reject); });
const number = (q, k) => { const v = Number(q.get(k)); if (!Number.isFinite(v)) throw new Error(`${k} is not a number.`); return v; };

let session;        // lib/session.mjs, loaded with the first test or start
const sessions = async () => (session ??= (await import("./lib/session.mjs")).open(ask));

const routes = {
    "GET /api/status": async () => { let game; try { game = gameFolder(); } catch (e) { game = null; } return { ok: true, game: Boolean(game), app: existsSync(APP), progress: Object.fromEntries(progress) }; },
    "GET /api/catalog": async () => { const c = await askOnce("catalog"), story = storyWorlds(); return { worlds: c.worlds.map(w => ({ ...w, tag: undefined, story: story.has(w.world) })), enemies: c.enemies }; },
    "GET /api/place": async q => askOnce("place", { world: q.get("world"), slice: number(q, "slice") }),
    "GET /api/level": async q => askOnce("level", { world: q.get("world"), slice: number(q, "slice"), detail: q.has("detail") ? number(q, "detail") : 2 }),
    "GET /api/model": async q => askOnce("model", { template: number(q, "template") }),
    "GET /api/texts": async q => askOnce("texts", { find: q.get("find") }),
    "GET /api/creations": async () => creations.all(),
    "GET /api/creation": async q => creations.read(q.get("id"), q.get("sample") === "1"),
    "POST /api/creation": async (q, b) => creations.write(b),
    "POST /api/creation/delete": async (q, b) => creations.remove(b.id),
    "POST /api/check": async (q, b) => (await sessions()).check(b),
    "POST /api/test": async (q, b) => (await sessions()).test(b),
    "POST /api/play": async (q, b) => (await sessions()).play(b.creation, b),
    "POST /api/skip": async () => (await sessions()).skip(),
    "GET /api/guardian": async () => (await import("./lib/guardian.mjs")).whoAmI() ?? {},
    "POST /api/stop": async () => (await sessions()).stop(),
    "GET /api/session": async () => (await sessions()).state(),
    "GET /api/where": async () => (await sessions()).where(),
};
const BINARY = new Set(["GET /api/level", "GET /api/model"]);

const server = createServer(async (req, res) => {
    const url = new URL(req.url, `http://${HOST}`), key = `${req.method} ${url.pathname}`, host = (req.headers.host ?? "").replace(/:\d+$/, "");
    // Only this PC's own browser, and only this page: no other site can reach in.
    if (!["127.0.0.1", "localhost"].includes(host)) return send(res, 403, { error: "Forge answers on this PC only." });
    if (req.method === "POST" && req.headers["x-forge"] !== "1") return send(res, 403, { error: "That did not come from the editor." });
    try {
        if (routes[key]) {
            const out = await routes[key](url.searchParams, req.method === "POST" ? await body(req) : undefined);
            return send(res, 200, out ?? {}, BINARY.has(key) ? "application/octet-stream" : "application/json");
        }
        if (req.method !== "GET") return send(res, 404, { error: "There is nothing here." });
        const three = /^\/vendor\/(three\.(?:core|module)\.js)$/.exec(url.pathname)?.[1];
        if (three && THREE) return send(res, 200, readFileSync(join(THREE, three)), TYPES[".js"]);
        const path = normalize(join(WEB, decodeURIComponent(url.pathname === "/" ? "/index.html" : url.pathname)));
        if (!path.startsWith(WEB + sep) || !existsSync(path)) return send(res, 404, { error: "There is nothing here." });
        send(res, 200, readFileSync(path), TYPES[extname(path)] ?? "application/octet-stream");
    } catch (e) { send(res, 400, { error: e.message }); }
});
server.on("error", e => {
    if (e.code !== "EADDRINUSE") throw e;
    console.log("Forge is already open. Showing it.");
    show();
    setTimeout(() => process.exit(0), 1500);
});
const address = `http://${HOST}:${PORT}/`;
function show() {
    if (process.env.FORGE_NO_BROWSER) return;
    if (process.platform === "win32") spawn("cmd", ["/c", "start", "", address], { detached: true, stdio: "ignore", windowsHide: true }).unref();
    else { const p = spawn(process.platform === "darwin" ? "open" : "xdg-open", [address], { detached: true, stdio: "ignore" }); p.on("error", () => { /* the address stands in the window */ }); p.unref(); }
}
server.listen(PORT, HOST, () => { console.log(`\n  FORGE\n\n  The editor is at ${address}\n  Leave this window open while you build. Close it to stop Forge.\n`); show(); });
