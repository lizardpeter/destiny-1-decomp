// SPDX-License-Identifier: GPL-2.0-or-later
// Turns a creation's story into what the project's script host runs: a folder in the game's own script language, the
// rows those scripts name, and a plan for the relay (relay.mjs), which watches where the player is and shows the lines.
//
// How the pieces meet. A squad of the creation is carried by one row of the area for each kind of enemy in it. A step
// of the story is a function of the phase it belongs to. A phase is what lies between two checkpoints. What the game has
// no row for (a zone the maker drew, a spot to use) is a player monitor of our own, numbered past the bundle's rows: the
// relay counts for it, and the game never hears of it.
import { fnv1, hex } from "./pkg.mjs";
import { bodies, thing, wordsOf } from "../web/shared/format.mjs";
import { ITEMS } from "../web/shared/items.mjs";

export const OWN_ROWS = 20000;      // the first number of the rows the game does not have
const MONITOR = 28;
const SAID = "FORGE";               // how a script talks to the relay: print("FORGE <word> <what>")
const LIFETIME = "c_lifetime_script_utilities.get_lifetime_sensor()";
const text = s => `"${String(s).replace(/[^\x20-\x7e]/g, " ").replace(/["\\]/g, "'")}"`;
const pad = (lines, n = 1) => lines.map(l => (l ? "    ".repeat(n) + l : l));

// ---- who carries what

const inside = (p, a) => {
    if (p[2] < a.min[2] - 3 || p[2] > a.max[2] + a.height + 3) return Infinity;
    const q = a.base.length > 2 ? a.base : [[a.min[0], a.min[1]], [a.max[0], a.min[1]], [a.max[0], a.max[1]], [a.min[0], a.max[1]]];
    let hit = false, best = Infinity;
    for (let i = 0, j = q.length - 1; i < q.length; j = i++) {
        const [x1, y1] = q[j], [x2, y2] = q[i], dx = x2 - x1, dy = y2 - y1, t = Math.max(0, Math.min(1, ((p[0] - x1) * dx + (p[1] - y1) * dy) / (dx * dx + dy * dy || 1)));
        if (y1 > p[1] !== y2 > p[1] && p[0] < ((x2 - x1) * (p[1] - y1)) / (y2 - y1) + x1) hit = !hit;
        best = Math.min(best, Math.hypot(p[0] - x1 - t * dx, p[1] - y1 - t * dy));
    }
    return hit ? 0 : best;
};

// The order that keeps a squad fighting where it was put: of the ground the level's makers laid out for its enemies,
// the task that holds the nearest piece and strays least from it. None within reach: the squad holds its spot.
export const REACH = 25;
export function orderFor(facts, bundle, at) {
    let best;
    for (const o of facts.orders) if (o.bundle === bundle) o.tasks.forEach((t, i) => {
        if (!t.areas.length) return;
        const d = t.areas.map(k => inside(at, facts.areas[k])).filter(Number.isFinite);
        if (!d.length) return;
        const near = Math.min(...d), stray = d.reduce((n, v) => n + v, 0) / d.length + 6 * (t.areas.length - d.length);
        if (near <= REACH && (!best || near + stray / 4 < best.score)) best = { bundle, index: o.index, task: i, near: Math.round(near * 10) / 10, score: near + stray / 4 };
    });
    return best;
}

// Which rows carry the squads of one area: [{ id, rows: [{ bundle, index, member, count }], order }]. Every kind of
// enemy gets a row of its own, all of a squad in one bundle, so that one order moves them together.
export function carriers(facts, squads) {
    const free = new Map();
    for (const q of facts.squads) if (!q.empty && !q.named) { if (!free.has(q.bundle)) free.set(q.bundle, []); free.get(q.bundle).push(q); }
    const used = new Set(), out = [];
    // The rows of one definition count once: it can only be written once.
    const open = b => free.get(b).filter(q => !used.has(q.definition));
    for (const s of [...squads].sort((a, b) => b.members.length - a.members.length)) {
        const members = s.members.map((m, i) => ({ m, i })).filter(x => x.m.count > 0), need = members.length;
        let pick;
        for (const b of free.keys()) {
            const rows = open(b), order = s.behaviour === "guard" ? undefined : orderFor(facts, b, s.position);
            if (rows.length < need) continue;
            const score = order ? order.score : 1000 - rows.length / 1000;
            if (!pick || score < pick.score) pick = { b, order, score };
        }
        if (!pick) throw new Error(`There is no room left in the area for "${s.name ?? "a squad"}".`);
        const rows = open(pick.b).slice(0, need);
        rows.forEach(q => used.add(q.definition));
        out.push({ id: s.id, order: pick.order, rows: rows.map((q, k) => ({ bundle: q.bundle, index: q.index, definition: q.definition, member: members[k].i, count: members[k].m.count })) });
    }
    return out;
}

// ---- the scripts

const bundleName = b => `bundle_${hex(b).slice(2)}`;

// The parts between two checkpoints. A mission is one part; a raid begins a new one at every step with a checkpoint.
export function parts(c, most) {
    const out = [[]];
    for (const s of c.steps) { if (c.kind === "raid" && s.checkpoint && out.at(-1).length && out.length < most) out.push([]); out.at(-1).push(s); }
    return out;
}

// facts: facts.mjs of the area. can: what this version of the project can do ({ respawn, wipe }).
// Returns { files: { path: text }, bundles (for the script host), plan (for the relay), squads (carriers), goals, marks }.
export function story(c, facts, can = {}) {
    const world = facts.world, root = facts.phases[0]?.bundle, phases = facts.phases.filter(p => p.bundle === root), squads = carriers(facts, c.things.filter(t => t.type === "squad" && t.area === facts.slice && bodies(t)));
    if (!root) throw new Error("This level has no story of its own to stand in for. Pick a place from a mission, a strike or a raid.");
    const names = new Map(), rename = (b, i, n) => names.set(`${b}:${i}`, n), own = [], plan = { world, slice: facts.slice, root, triggers: [], lines: {}, steps: [], squads: [], checkpoints: {}, spots: [], respawn: Boolean(can.respawn) };
    const files = {}, note = `# Made by Forge from "${String(c.title).replace(/[^\x20-\x7e]/g, " ")}". Written again at every start: change the creation, not this file.`;

    // ---- the squads, a file for each bundle that carries some
    const byBundle = new Map(), at = b => { if (!byBundle.has(b)) byBundle.set(b, { members: [], defs: [], orders: new Map() }); return byBundle.get(b); };
    const call = {};        // thing id -> how a phase speaks of the squad
    squads.forEach((s, n) => {
        const e = at(s.rows[0].bundle), name = `sq${n + 1}`, handle = bundleName(s.rows[0].bundle);
        let order = ["false", "0"];
        if (s.order) {
            if (!e.orders.has(s.order.index)) { const o = `orders_${e.orders.size + 1}`; e.orders.set(s.order.index, o); rename(s.order.bundle, s.order.index, o); e.members.push(`objective ${o}`); }
            order = ["true", String(s.order.task)];
        }
        s.rows.forEach((r, k) => {
            const q = `${name}_${k + 1}`;
            r.script = q;
            rename(r.bundle, r.index, `${q}._squad`);
            e.members.push(`@member_counts({_squad: {forge: ${r.count}}})`, `forge_squad ${q}`);
        });
        const each = f => s.rows.map(f), all = s.rows.map(r => r.script), t = thing(c, s.id);
        e.defs.push("", `# ${String(t.name || "a squad").replace(/[^\x20-\x7e]/g, " ")}`, `def bring_${name}():`,
            ...pad([`print(${text(`${SAID} bring ${s.id}`)})`, ...each(r => (s.order ? `${r.script}.ordered(${e.orders.get(s.order.index)}, ${order[1]})` : "")).filter(Boolean), ...each(r => `${r.script}.bring()`)]),
            `def take_${name}():`, ...pad([`print(${text(`${SAID} take ${s.id}`)})`, ...each(r => `${r.script}.take()`)]),
            `def gone_${name}():`, ...pad([`return ${all.map(q => `${q}.gone()`).join(" and ")}`]),
            `def left_${name}():`, ...pad([`return ${all.map(q => `${q}.left()`).join(" + ")}`]),
            `def fell_${name}():`, ...pad([`return ${all.map(q => `${q}.fell`).join(" + ")}`]));
        call[s.id] = { handle, fell: `${handle}.fell_${name}()`, bring: `${handle}.bring_${name}()`, take: `${handle}.take_${name}()`, gone: `${handle}.gone_${name}()`, left: `${handle}.left_${name}()` };
        plan.squads.push({ id: s.id, rows: s.rows.map(r => ({ bundle: r.bundle, index: r.index, count: r.count })) });
    });
    // Relics and vehicles: each is written over an object of the area that nothing here uses any more.
    const items = [], free = [...facts.items].sort((a, b) => a.places.length - b.places.length || b.places[0].plain - a.places[0].plain), out_ = {};
    for (const t of c.things.filter(t => t.type === "relic" && t.area === facts.slice)) {
        const it = ITEMS[t.item], row = free.shift(), n = items.length + 1;
        if (!it) throw new Error(`This version of Forge does not know the relic "${t.item}".`);
        if (!row) throw new Error(`There is no room left in the area for "${t.name || it.name}".`);
        const e = at(row.bundle), handle = row.bundle === root ? world : bundleName(row.bundle);
        rename(row.bundle, row.index, `item_${n}`);
        e.members.push(`object item_${n}`);
        e.defs.push("", `def out_item_${n}():`, ...pad([`item_${n}.create()`]), `def away_item_${n}():`, ...pad([`item_${n}.delete_object()`]));
        items.push({ id: t.id, row, template: it.template, from: it.from, position: t.position, yaw: t.yaw });
        out_[t.id] = { handle, out: `${handle}.out_item_${n}()`, away: `${handle}.away_item_${n}()`, hidden: Boolean(t.hidden) };
        if (it.carry) (plan.carry ??= []).push(`${row.bundle}:${row.index}`);
    }
    // The level's own scenes (its voices and music) that the story plays.
    const scenes = new Map(), scene = key => {
        if (scenes.has(key)) return scenes.get(key);
        const [b, i] = String(key).split(":").map(Number), row = facts.scenes.find(x => x.bundle === b && x.index === i);
        if (!row) return undefined;
        const n = `scene_${scenes.size + 1}`, e = at(b), handle = b === root ? world : bundleName(b);
        rename(b, i, n);
        e.members.push(`sequence ${n}`);
        e.defs.push("", `def play_${n}():`, ...pad([`${n}.start()`]));
        scenes.set(key, { handle, play: `${handle}.play_${n}()` });
        return scenes.get(key);
    };

    // ---- the phases
    const chapters = parts(c, phases.length), rootMembers = [], raid = c.kind === "raid" && can.wipe, rules = c.rules.filter(r => r.then.length), goalRows = [...facts.goals].filter(g => g.bundle === root && g.title !== 0x811c9dc5), goals = [], freeMarks = [...facts.marks].filter(m => m.bundle === root), marks = [];
    let count = OWN_ROWS;
    const trigger = (phase, member, what) => { own.push({ name: `${phase}.${member}`, type: MONITOR, index: count }); plan.triggers.push({ index: count, ...what }); count++; return member; };
    const line = (id, list) => { const good = (list ?? []).filter(l => l.text?.trim()); if (!good.length) return []; plan.lines[id] = good.map(l => ({ who: l.who || "Ghost", text: l.text.trim(), seconds: l.seconds || Math.max(3, Math.min(12, l.text.length / 14)) })); return [`print(${text(`${SAID} say ${id}`)})`]; };

    chapters.forEach((steps, pi) => {
        const phase = phases[pi].name.split(".").at(-1), last = pi === chapters.length - 1, members = [], flags = [], scripts = [], defs = [], handles = new Set(), body = [];
        rename(root, phases[pi].index, phase);
        const use = id => { const s = call[id]; if (s) handles.add(s.handle); return s; };
        const skip = trigger(phase, "skips", { kind: "skip" }), SKIPPED = "skipped()";
        members.push(`player_monitor ${skip}`, "int skips_seen = 0");
        const mode = c.kind === "mode" ? { score: 0, minutes: 0, lives: 0, end: "lose", ...c.match } : null, own_ = ownScript(c, facts.slice);
        const DEATHS = "deaths.get_count()", counts = c.rules.some(r => r.when.event === "death") || mode?.lives || own_.uses("deaths");
        if (counts) members.push(`player_monitor ${trigger(phase, "deaths", { kind: "deaths" })}`);
        if (mode) flags.push("int points = 0", "bool won = false", "bool lost = false");
        const watch = (what, k) => { const m = trigger(phase, `watch_${k}`, what); members.push(`player_monitor ${m}`); return m; };
        const zoneOf = id => { const z = thing(c, id); return { kind: "zone", thing: id, shape: z.shape, size: z.size, position: z.position, yaw: z.yaw ?? 0 }; };
        const spotOf = id => { const z = thing(c, id); if (!plan.spots.some(s => s.id === id)) plan.spots.push({ id, name: z.name ?? "", position: z.position, reach: z.reach ?? 2.5, hold: z.hold ?? 1, prompt: z.prompt || "Hold to use", hidden: Boolean(z.hidden) }); return { kind: "use", thing: id }; };

        // What a list of actions comes to, one line after another.
        const act = (list, id) => (list ?? []).flatMap((a, k) => {
            if (a.do === "spawn") { const s = use(a.squad); return s ? [s.bring] : []; }
            if (a.do === "remove") { const s = use(a.squad); return s ? [s.take] : []; }
            if (a.do === "say") return line(`${id}.${k}`, [a]);
            if (a.do === "scene") { const s = scene(a.scene); if (!s) return []; handles.add(s.handle); return [s.play]; }
            if (a.do === "wait") return [`sleep(${Math.max(0.5, a.seconds || 1)})`];
            if (a.do === "checkpoint") return reach(a.start);
            if (a.do === "points") return mode && a.amount ? [`add_points(${Math.round(a.amount)})`] : [];
            if (a.do === "win" || a.do === "lose") return mode ? [`${a.do === "win" ? "won" : "lost"} = true`] : [];
            if (a.do === "big") return a.text?.trim() ? [`print(${text(`${SAID} big ${a.text.trim()}`)})`] : [];
            if ((a.do === "show" || a.do === "hide") && out_[a.device]) { const x = out_[a.device]; handles.add(x.handle); return [a.do === "show" ? x.out : x.away]; }
            if (a.do === "show" || a.do === "hide") { if (!thing(c, a.device)) return []; spotOf(a.device); return [`print(${text(`${SAID} ${a.do} ${a.device}`)})`]; }
            return [];
        });
        const reach = id => {
            const t = thing(c, id);
            if (!t) return [];
            // Where the players come back is a row of the lifetime that only newer versions of the project have; the relay
            // sets it, so that the scripts are the same for every version.
            plan.checkpoints[id] = { name: `forge_${id}`, position: t.position };
            return [`print(${text(`${SAID} checkpoint ${id}`)})`];
        };

        steps.forEach((s, si) => {
            const k = c.steps.indexOf(s) + 1, waves = (s.waves ?? []).map(w => w.map(use).filter(Boolean)).filter(w => w.length), bring = w => w.map(q => q.bring), left = w => w.map(q => q.left).join(" + "), done = [];
            const goal = goalRows.length && s.title?.trim() ? goalRows.shift() : undefined, info = { id: s.id, kind: s.kind, title: s.title, phase: pi };
            flags.push(`bool begun_${k} = false`, `bool over_${k} = false`);
            plan.steps.push(info);
            // Its line in the objective display, with a marker where there is somewhere to go.
            let show = [], clear = [], clock = "0", counter = "0";
            const place = s.kind === "reach" ? thing(c, s.zone) : s.kind === "use" ? thing(c, s.device) : null, mark = goal && place ? freeMarks.shift() : undefined;
            if (s.kind === "hold") clock = String(s.seconds);
            if (s.kind === "defeat" && waves.length > 1) counter = String(waves.length);
            info.shown = Boolean(goal);
            if (goal) {
                rename(root, goal.index, `${phase}.goal_${k}._player_objective`);
                members.push(`forge_goal${mark ? "_there" : ""} goal_${k}`);
                if (mark) { rename(root, mark.index, `${phase}.goal_${k}._nav_point`); marks.push({ ...mark, position: [place.position[0], place.position[1], place.position[2] + 1.6] }); }
                goals.push({ ...goal, title: s.title, about: s.about ?? "", label: counter !== "0" ? "Waves" : "" , step: s.id });
                show = [`goal_${k}.announce(${counter}, ${clock})`];
                clear = [`goal_${k}.finish()`];
            }
            const until = cond => [`sleep_until(${cond} or ${SKIPPED})`];
            const w = [`print(${text(`${SAID} step ${s.id}`)})`, `skips_seen = ${skip}.get_count()`, `begun_${k} = true`, ...(s.checkpoint ? reach(s.checkpoint) : []), ...act(s.begin, `${s.id}.b`), ...line(`${s.id}.s`, s.say)];
            if (s.kind === "reach") {
                const m = watch(zoneOf(s.zone), `step_${k}`);
                w.push(...show, ...until(`${m}.get_count() > 0`));
            } else if (s.kind === "use") {
                const m = watch(spotOf(s.device), `step_${k}`);
                flags.push(`int used_${k} = 0`);
                w.push(...show, `used_${k} = ${m}.get_count()`, `print(${text(`${SAID} want ${s.device}`)})`, ...until(`${m}.get_count() > used_${k}`), `print(${text(`${SAID} leave ${s.device}`)})`);
            } else if (s.kind === "wait") w.push(...show, `sleep_until_timeout(${SKIPPED}, ${Math.max(1, s.seconds)})`);
            else if (s.kind === "defeat") {
                waves.forEach((v, i) => {
                    if (i) w.push(`if not ${SKIPPED}:`, ...pad([`sleep(2)`, ...bring(v), ...(goal ? [`goal_${k}.count(${i})`] : [])]));
                    else w.push(...bring(v), ...show);
                    w.push(...until(`${left(v)} <= ${s.left ?? 0}`));
                });
            } else if (s.kind === "hold") {
                w.push(...bring(waves[0]), ...show, `waves_${k}.wake()`, `print(${text(`${SAID} clock ${s.seconds}`)})`, `sleep_until_timeout(${SKIPPED}, ${Math.max(5, s.seconds)})`, `print(${text(`${SAID} clock 0`)})`, `waves_${k}.kill()`);
                scripts.push("", `# More of them as long as the clock of "${text(s.title).slice(1, -1)}" runs.`, `script waves_${k}():`, ...pad(["while true:", ...pad(waves.flatMap((v, i) => [`sleep_until(${left(v)} <= 0)`, "sleep(3)", ...bring(waves[(i + 1) % waves.length])]))]));
            } else if (s.kind === "boss") {
                const boss = use(s.boss);
                w.push(boss.bring, ...(waves[0] ? bring(waves[0]) : []), ...show);
                if (waves.length) {
                    w.push(`waves_${k}.wake()`);
                    done.push(`waves_${k}.kill()`);
                    scripts.push("", "# Help for the boss, wave after wave.", `script waves_${k}():`, ...pad(["while true:", ...pad(waves.flatMap((v, i) => [`sleep_until(${left(v)} <= 0)`, "sleep(12)", ...bring(waves[(i + 1) % waves.length])]))]));
                }
                w.push(...until(`${boss.left} <= 0`));
            }
            w.push(...done, `print(${text(`${SAID} over ${s.id}`)})`, ...clear, ...act(s.end, `${s.id}.e`), `over_${k} = true`);
            defs.push("", `# Step ${k}: ${text(s.title).slice(1, -1)}`, `def step_${k}():`, ...pad(w));
            body.push(`step_${k}()`);
            if (si === steps.length - 1 && last && !mode) body.push(`print(${text(`${SAID} end`)})`);
        });

        // The rules run beside the steps. What a rule already did is kept by the stage, which outlives a phase.
        const woken = [];
        rules.forEach(r => {
            const k = c.rules.indexOf(r) + 1, w = r.when, wait = [], again = [];
            const stepAt = c.steps.findIndex(s => s.id === w.step) + 1;
            if (w.event === "enter") { const m = watch(zoneOf(w.zone), `rule_${k}`); wait.push(`sleep_until(${m}.get_count() > 0)`); again.push(`sleep_until(${m}.get_count() == 0)`, "sleep(1)"); }
            else if (w.event === "used") {
                const m = watch(spotOf(w.device), `rule_${k}`);
                flags.push(`int asked_${k} = 0`);
                wait.push(`asked_${k} = ${m}.get_count()`, `print(${text(`${SAID} want ${w.device}`)})`, `sleep_until(${m}.get_count() > asked_${k})`, `print(${text(`${SAID} leave ${w.device}`)})`);
            }
            else if (w.event === "inside") { const m = watch(zoneOf(w.zone), `rule_${k}`); wait.push(`sleep_until(${m}.get_count() > 0)`); again.push("sleep(1)"); }
            else if (w.event === "time") wait.push(`sleep(${Math.max(1, w.seconds ?? 30)})`);
            else if (w.event === "death") { flags.push(`int gone_${k} = 0`); wait.push(`gone_${k} = ${DEATHS}`, `sleep_until(${DEATHS} > gone_${k})`); }
            else if (w.event === "points") { if (!mode) return; wait.push(`sleep_until(points >= ${w.count ?? 1})`); }
            else if (w.event === "dead") { const s = use(w.squad); if (!s) return; wait.push(`sleep_until(${s.gone})`); again.push(`sleep_until(not ${s.gone})`); }
            else if (w.event === "left") { const s = use(w.squad); if (!s) return; wait.push(`sleep_until(${s.left} > ${w.count ?? 1})`, `sleep_until(${s.left} <= ${w.count ?? 1})`); }
            else { if (!steps.includes(c.steps[stepAt - 1])) return; wait.push(`sleep_until(${w.event === "begin" ? "begun" : "over"}_${stepAt})`); }
            const todo = [`print(${text(`${SAID} rule ${r.id}`)})`, ...act(r.then, r.id)], once = w.event !== "inside" && (!r.again || ["begin", "end", "points"].includes(w.event));
            if (once && !plan.rules?.includes(r.id)) { (plan.rules ??= []).push(r.id); rootMembers.push(`bool rule_${k}_done = false`); }
            // A part's rules may live on while the next part, which has them too, already runs: they look whose turn it is.
            const mine = `stage.now() == ${pi + 1}`;
            if (w.event === "inside") scripts.push("", `script rule_${k}():`, `    while ${mine}:`, `        if ${wait[0].slice(12, -1)}:`, ...pad(todo, 3), "        sleep(1)");
            else scripts.push("", `script rule_${k}():`, ...pad(once ? [`if not stage.did_${k}():`, ...pad([...wait, `if ${mine} and not stage.did_${k}():`, ...pad([`stage.do_${k}()`, ...todo])])] : [`while ${mine}:`, ...pad([...wait, `if ${mine}:`, ...pad([...todo, ...again])])]));
            woken.push(`rule_${k}.wake()`);
        });

        // The maker's own script, with the names of the things it speaks of.
        const mine = own_.lines({ use, watch, zoneOf, spotOf, reach, mode, SAID });
        if (mine.length) { scripts.push("", OWN_MARK, ...mine); woken.push(...own_.scripts.map(n => `${n}.wake()`)); }

        // What lies in the level from the start.
        const lying = Object.values(out_).filter(x => !x.hidden);
        lying.forEach(x => handles.add(x.handle));
        woken.unshift(...lying.map(x => x.out));

        // A game mode runs until it is won or lost, whatever its steps do. The maker's script ends with its part: the next one has it again.
        let run = last ? body : [...body, ...(mine.length ? own_.scripts.map(n => `${n}.kill()`) : [])];
        if (mode) {
            const worth = c.things.filter(t => t.type === "squad" && t.area === facts.slice && t.worth && call[t.id]), show = `print("${SAID} score " + points)`;
            worth.forEach(t => { use(t.id); flags.push(`int paid_${plan.squads.findIndex(s => s.id === t.id) + 1} = 0`); });
            defs.push("", "def add_points(n):", ...pad(["points = points + n", show]));
            scripts.push("", "# Counts the points and looks whether it is over.", "script keeper():", ...pad([show, "while not won and not lost:", ...pad(["sleep(1)",
                ...worth.flatMap(t => { const k = `paid_${plan.squads.findIndex(s => s.id === t.id) + 1}`, f = call[t.id].fell; return [`fell = ${f}`, `if fell > ${k}:`, `    add_points((fell - ${k}) * ${Math.round(t.worth)})`, `    ${k} = fell`]; }),
                ...(mode.score ? [`if points >= ${Math.round(mode.score)}:`, "    won = true"] : []), ...(mode.lives ? [`if ${DEATHS} >= ${Math.round(mode.lives)}:`, "    lost = true"] : [])])]));
            woken.push("keeper.wake()");
            if (mode.minutes) { const all = Math.round(mode.minutes * 60); scripts.push("", "script time_up():", ...pad([`print(${text(`${SAID} clock ${all}`)})`, `sleep(${all})`, `${mode.end === "win" ? "won" : "lost"} = true`])); woken.push("time_up.wake()"); }
            if (body.length) { scripts.push("", "script way():", ...pad([...body, "won = true"])); woken.push("way.wake()"); }
            run = ["sleep_until(won or lost)", ...woken.filter(l => l.endsWith(".wake()")).map(l => l.replace(".wake()", ".kill()")), ...(mode.minutes ? [`print(${text(`${SAID} clock 0`)})`] : []), "if won:", `    print(${text(`${SAID} won`)})`, "else:", `    print(${text(`${SAID} lost_it`)})`, `print(${text(`${SAID} end`)})`, "sleep(5)"];
            plan.mode = { score: mode.score, lives: mode.lives, minutes: mode.minutes };
        }

        files[`es/${world}/${world}/${world}_mission${pi + 1}.esp`] = [note, `# Part ${pi + 1} of ${chapters.length}.`, ...(raid ? ["@hard_wipe()"] : []), "encounter_handle stage", ...[...handles].filter(h => h !== "stage").map(h => `encounter_handle ${h}`), ...members, ...flags,
            "", "script init(): pass", "", "script main():", `    stage.part_begins(${pi + 1})`, ...pad(pi ? ["sleep(1)"] : ["sleep_until(c_player_script_utilities.all_players_are_ready())", `${LIFETIME}.set_state(e_activity_lifetime_state.active)`, "sleep(3)"]), ...pad([...woken, ...run]), ...pad(last ? ["sleep(2)", "set_activity_complete()"] : []),
            "", "# The player of the editor may let the story go on where a step does not answer.", "def skipped():", `    return ${skip}.get_count() > skips_seen`,
            "", "script complete():", ...pad([last ? `${LIFETIME}.end_game(30)` : "pass"]), ...defs, ...scripts, ""].join("\n");
    });

    // ---- the root: which phases there are. The stage: what the rules did, put back when a part starts over
    const e = byBundle.get(root), once = rootMembers.map(m => /rule_(\d+)_done/.exec(m)[1]);
    byBundle.delete(root);
    const phaseNames = chapters.map((_, i) => phases[i].name.split(".").at(-1)), region = hex(facts.region);
    files[`es/${world}/${world}.es`] = [note, `@activity_bundle(${hex(root)})`, `@activity("${world}")`, `@start_slice(${region}, "${phaseNames[0]}")`, ...phaseNames.map(p => `@phase("${p}", ${region})`),
        ...phaseNames.map((p, i) => `${world}_mission${i + 1} ${p}`), ...(e?.members ?? []), "", "@startup()", "script begin():", `    ${LIFETIME}.set_state(e_activity_lifetime_state.pregame)`, ...(e?.defs ?? []), ""].join("\n");
    files[`es/${world}/${world}/stage.es`] = [note, `@activity_bundle(${hex(STAGE)})`, "int part = 0", ...once.flatMap(k => [`bool rule_${k}_done = false`, `bool rule_${k}_was = false`]),
        "", "# Which part runs.", "def now():", "    return part", "", "def part_begins(n):", "    if n == part:", ...pad(once.length ? once.map(k => `rule_${k}_done = rule_${k}_was`) : ["pass"], 2), "    else:", ...pad(["part = n", ...once.map(k => `rule_${k}_was = rule_${k}_done`)], 2),
        ...once.flatMap(k => ["", `def did_${k}():`, `    return rule_${k}_done`, `def do_${k}():`, `    rule_${k}_done = true`]), ""].join("\n");
    for (const [b, x] of byBundle) files[`es/${world}/${world}/${bundleName(b)}.es`] = [note, `@activity_bundle(${hex(b)})`, ...x.members, ...x.defs, ""].join("\n");
    for (const [n, t] of Object.entries(PIECES)) files[`es/${world}/${n}.esu`] = t;

    // Where the maker's own script stands in the written files, to show a mistake on their line.
    if (c.script?.trim()) for (const [n, t] of Object.entries(files)) { const at = t.split("\n").indexOf(OWN_START); if (at >= 0) { plan.own = { from: at + 1, lines: c.script.split("\n").length }; (plan.own.files ??= []).push(n); } }
    plan.phases = phaseNames;
    return { files, plan, squads, goals, marks, items, bundles: rows(facts, names, own, root) };
}

// ---- the script tab

// What stands before the maker's own lines in the written file, so that a mistake can be shown on their line.
export const OWN_MARK = "# ---- the maker's own script";
// The maker's script: which scripts it has (they all start with the story), what it uses, and its lines together with
// the few that make its names work.
function ownScript(c, area) {
    const body = String(c.script ?? "").replace(/\r/g, "").replace(/\t/g, "    ").replace(/[^\n\x20-\x7e]/g, " "), uses = n => new RegExp(`\\b${n}\\s*\\(`).test(body), scripts = [...body.matchAll(/^script\s+(\w+)\s*\(/gm)].map(m => m[1]), words = wordsOf(c, area);
    return { uses, scripts, lines({ use, watch, zoneOf, spotOf, reach, mode, SAID }) {
        if (!body.trim()) return [];
        const helpers = [], def = (name, args, ...lines) => { if (uses(name)) helpers.push(`def ${name}(${args}):`, ...pad(lines)); };
        def("tell", "who, line", `print("${SAID} tell " + who + ": " + line)`);
        def("big", "line", `print("${SAID} big " + line)`);
        def("deaths", "", "return deaths.get_count()");
        if (mode) { def("get_points", "", "return points"); def("win", "", "won = true"); def("lose", "", "lost = true"); }
        let n = 0;
        for (const [w, t] of words) {
            if (t.type === "squad" && ["bring", "take", "left", "dead"].some(v => uses(`${v}_${w}`))) { const s = use(t.id); if (s) { def(`bring_${w}`, "", s.bring); def(`take_${w}`, "", s.take); def(`left_${w}`, "", `return ${s.left}`); def(`dead_${w}`, "", `return ${s.gone}`); } }
            if (t.type === "zone" && uses(`inside_${w}`)) def(`inside_${w}`, "", `return ${watch(zoneOf(t.id), `own_${++n}`)}.get_count() > 0`);
            if (t.type === "device") {
                if (uses(`used_${w}`)) def(`used_${w}`, "", `return ${watch(spotOf(t.id), `own_${++n}`)}.get_count()`);
                for (const [v, word] of [["offer", "want"], ["close", "leave"], ["show", "show"], ["hide", "hide"]]) if (uses(`${v}_${w}`)) { spotOf(t.id); def(`${v}_${w}`, "", `print("${SAID} ${word} ${t.id}")`); }
            }
            if (t.type === "start" && uses(`checkpoint_${w}`)) def(`checkpoint_${w}`, "", ...reach(t.id));
        }
        return [...helpers, OWN_START, ...body.split("\n")];
    } };
}
export const OWN_START = "# ---- line 1";

// The stage is a bundle of our own: what belongs to the whole story and to no row of the game.
export const STAGE = fnv1("forge_stage");

// What the script host is told about the rows: the area's own bundles, the rows the story uses under the names its
// scripts give them, and ours. A row a story uses goes without the identifier it had: a raid's rows share theirs, and the
// host would then count the dead of all of them instead of what the game reports for this one. (The shape is the project's: tools/script-host/PROTOCOL.md, "The content export".)
function rows(facts, names, own, root) {
    const out = facts.bundles.map(b => ({ bundle: b.bundle, tag: b.tag, slotted: b.slotted, rows: b.rows.map(r => {
        const name = names.get(`${b.bundle}:${r.index}`), kept = name ?? `level.${r.name}`, squad = r.type === 1 && name;
        return { name: r.type === 16 || r.type === 12 || r.type === 15 || r.type === 17 || r.type === 34 || r.type === 39 ? r.name : kept, nameHash: 0, typeId: r.type, typeIndex: r.index, ...(r.ident && !squad ? { importIdent: r.ident } : {}),
            ...(squad ? { cells: [1], memberNames: [fnv1("forge")] } : r.cells ? { cells: r.cells, memberNames: r.members } : {}),
            ...(r.tasks ? { tasks: r.tasks.map(t => ({ capacity: -1, firstChild: -1, influencer: t.influencer, name: t.name, nextSibling: -1, parent: -1, priority: 0, options: t.options, squads: [] })) } : {}),
            ...(r.seconds !== undefined ? { sequenceHasBlueprint: r.scene, sequenceDurationSeconds: r.seconds } : {}) };
    }) }));
    out.find(b => b.bundle === root).rows.push(...own.map(r => ({ name: r.name, nameHash: 0, typeId: r.type, typeIndex: r.index })));
    out.push({ bundle: STAGE, tag: 0, slotted: 0, rows: [] });
    for (const b of out) for (const r of b.rows) r.nameHash = fnv1(r.name);
    return out;
}

// ---- the small classes every story shares

const HEAD = "# SPDX-License-Identifier: GPL-2.0-or-later\n# Part of Forge.";
const PIECES = {
    forge_squad: `${HEAD} One row of enemies.
#
# It counts as gone once the game reported it alive and then reported nobody left for three seconds. A squad the game
# never reports (it found no room to come in) must not hold up the story: it is given up after a minute, if the game
# does report others.

squad _squad
bool out = false
bool over = false
bool died = false
bool seen = false
int age = 0
int here = 0
int fell = 0

def ordered(orders, task):
    _squad.set_objective(orders)
    _squad.set_task(task)

def bring():
    over = false
    died = false
    seen = false
    age = 0
    if out:
        _squad.respawn()
    else:
        _squad.place()
    out = true
    here = _squad.alive_count()
    clock.restart()

def take():
    _squad.remove()
    out = false
    over = true
    here = 0

def gone():
    return died

# How many still stand. Until the game says so, the ones that were sent.
def left():
    if over:
        return 0
    return here

script clock():
    while not over:
        sleep(1)
        if _squad.was_reported_alive():
            n = _squad.alive_count()
            if n > 0:
                if seen and n < here:
                    fell = fell + here - n
                here = n
                seen = true
            elif _squad.held_down(3):
                fell = fell + here
                here = 0
                died = true
                over = true
        else:
            age = age + 1
            if age > 60 and _squad.reports_flowing():
                print("FORGE lost")
                died = true
                over = true
`,
    forge_goal: `${HEAD} One line of the objective display.

player_objective _player_objective

def announce(waves, seconds):
    _player_objective.set_incoming()
    sleep(3)
    _player_objective.set_active()
    if waves > 0:
        _player_objective.progress_activate(0, waves)
    if seconds > 0:
        _player_objective.timer_activate(seconds)
        _player_objective.timer_start()

def count(n):
    _player_objective.progress_update(n)

def finish():
    _player_objective.set_complete()
    sleep(3)
    _player_objective.clear()
`,
    forge_goal_there: `${HEAD} One line of the objective display, with a marker in the level.

player_objective _player_objective
nav_point _nav_point

def announce(waves, seconds):
    _player_objective.set_incoming()
    sleep(3)
    _player_objective.nav_point_activate(_nav_point)
    _player_objective.set_active()

def count(n):
    _player_objective.progress_update(n)

def finish():
    _player_objective.set_complete()
    _player_objective.nav_point_clear()
    sleep(3)
    _player_objective.clear()
`,
};
