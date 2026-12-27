// SPDX-License-Identifier: GPL-2.0-or-later
// The 3D view: the level, the things placed in it, the camera, and what the mouse does with them. It draws only when
// something changed, so it leaves the graphics card alone while the game runs beside it.
import * as THREE from "three";
import { TransformControls } from "../vendor/TransformControls.js";
import { Level, buildModel } from "../level.js";
import { TEAMS, bodyMembers, formation, quaternion } from "../shared/format.mjs";
import { ITEMS } from "../shared/items.mjs";

const UP = new THREE.Vector3(0, 0, 1), RAD = Math.PI / 180;
export const COLOURS = { squad: 0xd2604a, prop: 0xb9b09c, zone: 0x7cc0e8, marker: 0x9fd08f, device: 0x9fd08f, start: 0xc3a4e6, spawn: 0xe9e6df, capture: 0xe9e6df, ammo: 0x8f6fc4, relic: 0xdcb872, level: 0x90a4ab, bone: 0xe9e6df, team: [0xe9e6df, 0x5b9bd8, 0xd2604a] };
const css = n => "#" + n.toString(16).padStart(6, "0");
const v3 = a => new THREE.Vector3(a[0], a[1], a[2]);

export class View {
    // host: the element to fill. on: { pick, hover, place, move, moved, ground } callbacks; models(template) gives a model's bytes.
    constructor(host, { models, on }) {
        this.host = host; this.on = on; this.fetchModel = models;
        this.renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: "high-performance" });
        this.renderer.setClearColor(0x1c272c);
        this.renderer.setPixelRatio(Math.min(devicePixelRatio || 1, 2));
        this.canvas = this.renderer.domElement;
        this.canvas.tabIndex = 0;
        this.canvas.className = "view-canvas";
        this.labels = document.createElement("div");
        this.labels.className = "view-labels";
        host.append(this.canvas, this.labels);
        this.scene = new THREE.Scene();
        this.camera = new THREE.PerspectiveCamera(62, 1, 0.15, 9000);
        this.camera.up.copy(UP);
        this.look = { yaw: 90, pitch: -28, speed: 14 };
        this.keys = new Set();
        this.things = new Map();        // id -> { t, group, solid:[meshes], top, box }
        this.models = new Map();        // template -> promise of { geometry, material, box }
        this.boxes = new Map();         // template -> [min x, y, z, max x, y, z] of the ones that are here
        this.sides = {};                // what the two sides of a match are called
        this.selected = new Set();
        this.ghosts = new THREE.Group();
        this.scene.add(this.ghosts);
        this.snap = { grid: 0, turn: 15, floor: true };
        this.show = { labels: true, level: false, areas: false };
        this.clock = performance.now();
        this.dirty = true;
        this.lines = { bone: new THREE.LineBasicMaterial({ color: COLOURS.bone }) };
        this.gizmo = new TransformControls(this.camera, this.canvas);
        this.gizmo.setSize(0.8);
        this.gizmo.setColors(0xd2705a, 0x8fb573, 0x7cb4d6, 0xf4f1ea);
        this.scene.add(this.gizmo.getHelper());
        this.handle = new THREE.Object3D();
        this.scene.add(this.handle);
        this.gizmoMode = "translate";
        this.gizmo.addEventListener("dragging-changed", e => { this.dragging = e.value; if (!e.value && this.changed) { this.changed = false; this.on.moved?.(); } });
        this.gizmo.addEventListener("objectChange", () => this.#fromHandle());
        this.gizmo.addEventListener("change", () => this.redraw());
        this.#mouse();
        new ResizeObserver(() => this.resize()).observe(host);
        this.resize();
        const loop = now => { this.frame = requestAnimationFrame(loop); this.step(now); };
        if (!window.forgeStill) this.frame = requestAnimationFrame(loop);
    }

    redraw() { this.dirty = true; }
    resize() {
        const w = Math.max(1, this.host.clientWidth), h = Math.max(1, this.host.clientHeight);
        this.renderer.setSize(w, h, false);
        this.canvas.style.width = w + "px"; this.canvas.style.height = h + "px";
        this.camera.aspect = w / h;
        this.camera.updateProjectionMatrix();
        this.redraw();
    }

    // ---- the level

    setLevel(bytes) {
        if (this.level) { this.scene.remove(this.level.group); this.level.dispose(); }
        this.level = bytes ? new Level(bytes) : null;
        if (this.level) { this.level.material.uniforms.light.value = 1.45; this.scene.add(this.level.group); }
        this.redraw();
    }
    setLook(n) { if (this.level) this.level.look = n; this.redraw(); }
    setCut(z) { if (this.level) this.level.clip = z ?? 1e9; this.redraw(); }
    setTwoSided(on) { if (this.level) this.level.twoSided = on; this.redraw(); }

    // ---- models

    model(template) {
        if (!this.models.has(template)) this.models.set(template, this.fetchModel(template).then(b => { const m = buildModel(b); m.material.uniforms.light.value = 1.6; this.boxes.set(template, [...m.box.min.toArray(), ...m.box.max.toArray()].map(v => Math.round(v * 1000) / 1000)); return m; }).catch(() => null));
        return this.models.get(template);
    }

    // ---- things

    setThings(list) {
        const seen = new Set();
        for (const t of list) { seen.add(t.id); this.put(t); }
        for (const id of [...this.things.keys()]) if (!seen.has(id)) this.drop(id);
        this.select([...this.selected].filter(id => this.things.has(id)));
        this.redraw();
    }
    drop(id) {
        const e = this.things.get(id);
        if (!e) return;
        this.scene.remove(e.group);
        e.group.traverse(o => { if (o.userData.own) o.geometry?.dispose(); });
        e.label?.remove();
        this.things.delete(id);
        this.redraw();
    }
    // Draws a thing again when what it looks like changed; moves it otherwise.
    put(t) {
        let e = this.things.get(t.id);
        const looks = lookOf(t);
        if (!e || e.looks !== looks) {
            if (e) { this.scene.remove(e.group); e.group.traverse(o => { if (o.userData.own) o.geometry?.dispose(); }); }
            const label = e?.label ?? this.#label();
            e = { t, looks, group: new THREE.Group(), solid: [], label, top: 2 };
            e.group.userData.id = t.id;
            this.things.set(t.id, e);
            this.scene.add(e.group);
            this.#build(e);
        }
        e.t = t;
        this.#pose(e);
        this.redraw();
    }

    #label() { const el = document.createElement("div"); el.className = "view-label"; el.hidden = true; this.labels.append(el); return el; }

    #build(e) {
        const { t, group } = e, colour = t.type === "spawn" ? COLOURS.team[t.team ?? 0] : t.type === "ammo" ? (t.ammo === "heavy" ? 0x8f6fc4 : 0x7fb56a) : COLOURS[t.type] ?? COLOURS.prop;
        e.colour = colour;
        const add = (o, own = true) => { o.userData.own = own; group.add(o); return o; };
        if (t.type === "squad") {
            const who = bodyMembers(t);
            e.bodies = who.map(i => {
                const holder = add(new THREE.Group(), false), ring = new THREE.Mesh(RING, new THREE.MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.85, depthWrite: false, side: THREE.DoubleSide }));
                ring.position.z = 0.04;
                holder.add(ring, stand(colour, 0.35, 1.7));
                const m = t.members[i], template = Number.parseInt(String(m?.enemy ?? "").split(":")[0], 16);
                if (template) this.model(template).then(x => {
                    if (!x || this.things.get(t.id) !== e) return;
                    holder.children[1].visible = false;
                    const mesh = new THREE.Mesh(x.geometry, x.material);
                    mesh.position.z = -x.box.min.z;
                    holder.add(mesh);
                    e.solid.push(mesh);
                    e.top = Math.max(e.top, x.box.max.z - x.box.min.z);
                    this.redraw();
                });
                return holder;
            });
        } else if (t.type === "prop") {
            const wait = add(stand(colour, 0.4, 0.8));
            this.model(t.template).then(x => {
                if (!x || this.things.get(t.id) !== e) return;
                wait.visible = false;
                const mesh = add(new THREE.Mesh(x.geometry, x.material), false);
                e.solid.push(mesh);
                e.box = x.box;
                e.top = x.box.max.z;
                this.redraw();
            });
        } else if (t.type === "zone") {
            const shape = t.shape === "cylinder" ? new THREE.CylinderGeometry(0.5, 0.5, 1, 48).rotateX(Math.PI / 2) : new THREE.BoxGeometry(1, 1, 1);
            shape.translate(0, 0, 0.5);
            const fill = add(new THREE.Mesh(shape, new THREE.MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.13, depthWrite: false, side: THREE.DoubleSide })));
            add(new THREE.LineSegments(new THREE.EdgesGeometry(shape, 30), new THREE.LineBasicMaterial({ color: colour, transparent: true, opacity: 0.9 })));
            e.solid.push(fill);
        } else if (t.type === "device") {
            add(ring(t.reach ?? 2.5, colour)); add(ring(0.35, colour)); add(pole(colour, 1.1));
            const d = add(new THREE.Mesh(new THREE.BoxGeometry(0.42, 0.42, 0.42), new THREE.MeshBasicMaterial({ color: colour })));
            d.position.z = 1.2;
            e.top = 1.6;
        } else if (t.type === "relic") {
            const wait = add(stand(colour, 0.3, 1.5));
            add(ring(0.8, colour));
            e.top = 1.6;
            this.model(ITEMS[t.item]?.template).then(x => { if (!x || this.things.get(t.id) !== e) return; wait.visible = false; const mesh = add(new THREE.Mesh(x.geometry, x.material), false); mesh.position.z = -x.box.min.z; e.solid.push(mesh); e.top = x.box.max.z - x.box.min.z; this.redraw(); });
        } else if (t.type === "capture") {
            add(ring(4, colour)); add(ring(0.8, colour)); add(pole(colour, 4.2));
            e.top = 4.4;
        } else if (t.type === "marker") {
            const d = add(new THREE.Mesh(new THREE.OctahedronGeometry(0.42), new THREE.MeshBasicMaterial({ color: colour })));
            d.position.z = 2.2;
            add(pole(colour, 1.8));
            e.top = 2.9;
        } else if (t.type === "ammo") { add(new THREE.Mesh(new THREE.BoxGeometry(0.7, 1.2, 0.6).translate(0, 0, 0.3), new THREE.MeshBasicMaterial({ color: colour }))); add(ring(0.9, colour)); e.top = 0.9; }
        else { add(guardian(colour)); add(arrow(colour)); add(ring(0.6, colour)); e.top = 2; }
    }

    #pose(e) {
        const { t, group } = e;
        if (t.type === "squad") {
            formation(t).forEach((p, i) => {
                const b = e.bodies[i];
                if (!b) return;
                b.position.set(p[0], p[1], p[2]);
                b.rotation.set(0, 0, p[3] * RAD);
            });
        } else {
            group.position.set(...t.position);
            if (t.rotation) group.quaternion.set(...t.rotation); else group.rotation.set(0, 0, (t.yaw ?? 0) * RAD);
            if (t.type === "zone") group.scale.set(t.size[0], t.shape === "cylinder" ? t.size[0] : t.size[1], t.size[2]);
            else group.scale.setScalar(t.scale ?? 1);
        }
        group.updateMatrixWorld(true);
        e.label.textContent = t.type === "capture" ? t.letter ?? "" : t.type === "spawn" && !t.name ? (t.team ? this.sides[t.team] ?? TEAMS[t.team] : "") : t.name || "";
        e.label.style.color = css(e.colour);
    }

    select(ids) {
        this.selected = new Set(ids);
        for (const [id, e] of this.things) e.label.classList.toggle("picked", this.selected.has(id));
        this.frames?.forEach(f => { this.scene.remove(f); f.geometry.dispose(); });
        this.frames = [];
        for (const id of this.selected) { const e = this.things.get(id); if (e) { const f = new THREE.Box3Helper(this.#bounds(e), COLOURS.bone); f.raycast = () => {}; this.frames.push(f); this.scene.add(f); } }
        this.#toHandle();
        this.redraw();
    }
    #bounds(e) {
        const b = new THREE.Box3();
        if (e.t.type === "squad") { for (const h of e.bodies) { b.expandByPoint(h.position.clone().add(new THREE.Vector3(-0.7, -0.7, 0))); b.expandByPoint(h.position.clone().add(new THREE.Vector3(0.7, 0.7, e.top))); } if (b.isEmpty()) b.setFromCenterAndSize(v3(e.t.position), new THREE.Vector3(1, 1, 1)); }
        else if (e.box) b.copy(e.box).applyMatrix4(e.group.matrixWorld);
        else b.setFromObject(e.group);
        return b.expandByScalar(0.06);
    }
    refreshFrames() { this.select([...this.selected]); }

    // ---- the arrows on what is picked

    setGizmo(mode) { this.gizmoMode = mode; this.#toHandle(); this.redraw(); }
    #toHandle() {
        const one = this.selected.size === 1 && !this.placing ? this.things.get([...this.selected][0]) : null;
        if (!one || this.locked) { this.gizmo.detach(); return; }
        const t = one.t, turnAll = t.type === "prop" || t.type === "device", canSize = t.type === "zone" || t.type === "prop";
        this.handle.position.set(...t.position);
        if (t.rotation) this.handle.quaternion.set(...t.rotation); else this.handle.rotation.set(0, 0, (t.yaw ?? 0) * RAD);
        this.handle.scale.set(1, 1, 1);
        this.handle.updateMatrixWorld();
        const mode = this.gizmoMode === "scale" && !canSize ? "translate" : this.gizmoMode;
        this.gizmo.setMode(mode);
        this.gizmo.setSpace(mode === "translate" ? "world" : "local");
        this.gizmo.showX = mode !== "rotate" || turnAll; this.gizmo.showY = mode !== "rotate" || turnAll; this.gizmo.showZ = true;
        this.gizmo.setTranslationSnap(this.snap.grid || null);
        this.gizmo.setRotationSnap(this.snap.turn ? this.snap.turn * RAD : null);
        this.gizmo.setScaleSnap(null);
        this.sizeStart = t.size ? [...t.size] : t.scale ?? 1;
        this.gizmo.attach(this.handle);
    }
    #fromHandle() {
        const id = [...this.selected][0], e = this.things.get(id);
        if (!e || !this.dragging) return;
        const t = e.t, change = {};
        if (this.gizmo.mode === "translate") change.position = this.handle.position.toArray().map(r3);
        else if (this.gizmo.mode === "rotate") { if (t.rotation) change.rotation = this.handle.quaternion.toArray().map(v => Math.round(v * 1e5) / 1e5); else change.yaw = Math.round((new THREE.Euler().setFromQuaternion(this.handle.quaternion, "ZYX").z / RAD) * 10) / 10; }
        else if (t.size) change.size = [0, 1, 2].map(k => Math.max(0.5, Math.round(this.sizeStart[k] * this.handle.scale.getComponent(k) * 10) / 10));
        else change.scale = Math.max(0.1, Math.min(8, Math.round(this.sizeStart * Math.max(...this.handle.scale.toArray().map(s => (Math.abs(s - 1) > 1e-3 ? s : 0)), 0.1) * 100) / 100)) || t.scale;
        this.changed = true;
        this.on.move?.(id, change);
        this.#frameOnly();
    }
    #frameOnly() {
        this.frames?.forEach(f => { this.scene.remove(f); f.geometry.dispose(); });
        this.frames = [...this.selected].map(id => this.things.get(id)).filter(Boolean).map(e => { const f = new THREE.Box3Helper(this.#bounds(e), COLOURS.bone); f.raycast = () => {}; this.scene.add(f); return f; });
    }

    // ---- what the level itself puts here

    setLevelRows(place, on) {
        for (const c of [...this.ghosts.children]) { this.ghosts.remove(c); c.geometry?.dispose(); }
        this.ghostRows = [];
        if (on && place) {
            for (const s of place.squads) if (s.at && s.members.length) {
                const g = ring(1.1, COLOURS.level); g.position.set(s.at[0], s.at[1], s.at[2] + 0.08); this.ghosts.add(g);
                this.ghostRows.push({ kind: "squad", row: s, at: v3(s.at) });
            }
            // A Crucible map's own spots: where its teams begin and players come back, its zones and crates.
            const spot = (at, colour, r, tall) => { const g = ring(r, colour); g.position.set(at[0], at[1], at[2] + 0.08); this.ghosts.add(g); if (tall) { const p = pole(colour, tall); p.position.set(...at); this.ghosts.add(p); } };
            if (place.match) {
                for (const l of place.match.landings) if (l.team < 2) spot(l.position, COLOURS.team[l.team + 1], 0.5, 1.4);
                for (const q of place.match.points) spot(q.position, COLOURS.level, 0.45, 0.9);
                for (const o of place.objects) for (const x of o.places) { if (/^dominion\.zones/.test(o.name)) spot(x.position, COLOURS.level, 4, 3); else if (/special_ammo\[|heavy_ammo_spawner|neutral_heavy/.test(o.name)) spot(x.position, /special/.test(o.name) ? 0x7fb56a : COLOURS.ammo, 0.8, 0.5); }
            }
            for (const v of place.volumes) if (!place.match && v.base.length > 2 && !/^kv_|kill/i.test(v.name ?? "")) this.ghosts.add(prism(v.base, v.height, 0x7cc0e8, 0.45));
        }
        this.redraw();
    }
    setFightAreas(place, on) {
        this.areaLines ??= new THREE.Group();
        this.scene.add(this.areaLines);
        for (const c of [...this.areaLines.children]) { this.areaLines.remove(c); c.geometry?.dispose(); }
        if (on && place) for (const a of place.areas) if (a.base.length > 2) this.areaLines.add(prism(a.base, 0.4, 0xd9b36a, 0.55));
        this.redraw();
    }

    // ---- placing something new

    // what: { make(position, yaw) -> thing } shows the thing under the mouse until it is put down or dropped.
    startPlacing(what) {
        this.stopPlacing();
        this.placing = { ...what, yaw: what.yaw ?? Math.round(((this.look.yaw + 180) % 360) / 15) * 15 };
        this.canvas.classList.add("placing");
        this.gizmo.detach();
        if (this.mouse) this.#ghost();
        this.redraw();
    }
    stopPlacing() {
        if (!this.placing) return;
        this.placing = null;
        this.drop("ghost");
        this.canvas.classList.remove("placing");
        this.#toHandle();
        this.redraw();
    }
    turnPlacing(by) { if (this.placing) { this.placing.yaw = (this.placing.yaw + by + 360) % 360; this.#ghost(); } }
    #ghost() {
        const hit = this.groundAt(this.mouse);
        if (!hit || !this.placing) return;
        this.placing.at = hit;
        this.put({ ...this.placing.make(hit.point.toArray().map(r3), this.placing.yaw), id: "ghost", name: "" });
    }
    groundAt(m) {
        if (!m) return undefined;
        const ray = this.#ray(m);
        let hit = this.level?.raycast(ray.origin, ray.direction, 3000);
        if (!hit) {     // nothing there: a flat floor at the height the camera looks at
            const z = this.focus?.z ?? 0, t = (z - ray.origin.z) / ray.direction.z;
            if (!(t > 0 && t < 400)) return undefined;
            hit = { point: ray.origin.clone().addScaledVector(ray.direction, t), normal: UP.clone(), distance: t };
        }
        if (this.snap.grid) { const g = this.snap.grid; hit.point.x = Math.round(hit.point.x / g) * g; hit.point.y = Math.round(hit.point.y / g) * g; }
        return hit;
    }
    #ray(m) { const r = new THREE.Raycaster(); r.setFromCamera(new THREE.Vector2((m.x / this.host.clientWidth) * 2 - 1, -(m.y / this.host.clientHeight) * 2 + 1), this.camera); return r.ray; }

    // The thing under the mouse, unless a wall is in front of it.
    thingAt(m) {
        const ray = this.#ray(m), wall = this.level?.raycast(ray.origin, ray.direction, 3000)?.distance ?? Infinity;
        let best, near = Infinity;
        for (const [id, e] of this.things) {
            if (id === "ghost") continue;
            const at = new THREE.Vector3(), b = this.#bounds(e);
            if (!ray.intersectBox(b, at)) continue;
            const inside = b.containsPoint(ray.origin);
            if (e.t.type === "zone" && inside) continue;
            let d = at.distanceTo(ray.origin);
            if (d > wall + 0.6) continue;
            if (e.t.type === "zone") d += b.getSize(new THREE.Vector3()).length();     // what stands in a zone is easier to reach than the zone
            if (d < near) { near = d; best = id; }
        }
        return best;
    }

    // ---- mouse and keys

    #mouse() {
        const c = this.canvas, at = e => { const r = c.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top }; };
        let drag = null;
        c.addEventListener("contextmenu", e => e.preventDefault());
        c.addEventListener("pointerdown", e => {
            c.focus();
            this.mouse = at(e);
            if (e.button === 2 || e.button === 1) { drag = { kind: e.button === 2 && !e.shiftKey ? "look" : "pan", from: this.mouse }; c.setPointerCapture(e.pointerId); this.flying = e.button === 2; return; }
            if (e.button !== 0 || this.dragging || this.gizmo.axis) return;
            if (this.placing) { if (this.placing.at) this.on.place?.(this.placing.at.point.toArray().map(r3), this.placing.yaw, e.shiftKey || this.placing.stay); return; }
            const id = this.thingAt(this.mouse);
            if (id) {
                this.on.pick?.(id, e.shiftKey || e.ctrlKey);
                if (!e.shiftKey && !e.ctrlKey && !this.locked) { drag = { kind: "thing", id, from: this.mouse, started: false }; c.setPointerCapture(e.pointerId); }
            } else { drag = { kind: "empty", from: this.mouse }; c.setPointerCapture(e.pointerId); }
        });
        c.addEventListener("pointermove", e => {
            const m = at(e), last = this.mouse ?? m;
            this.mouse = m;
            if (drag) {
                const dx = m.x - last.x, dy = m.y - last.y;
                if (drag.kind === "look") { this.look.yaw -= dx * 0.22; this.look.pitch = Math.max(-89, Math.min(89, this.look.pitch - dy * 0.22)); this.redraw(); }
                else if (drag.kind === "pan") { const k = 0.0016 * Math.max(6, this.#reach()); this.camera.position.addScaledVector(this.#side(), -dx * k).addScaledVector(this.#top(), dy * k); this.redraw(); }
                else if (drag.kind === "empty" && Math.hypot(m.x - drag.from.x, m.y - drag.from.y) > 4) { drag.moved = true; this.look.yaw -= dx * 0.22; this.look.pitch = Math.max(-89, Math.min(89, this.look.pitch - dy * 0.22)); this.redraw(); }
                else if (drag.kind === "thing" && !this.dragging) {
                    if (!drag.started && Math.hypot(m.x - drag.from.x, m.y - drag.from.y) < 5) return;
                    drag.started = true;
                    const e2 = this.things.get(drag.id), hit = this.groundAt(m);
                    if (e2 && hit) { this.changed = true; this.on.move?.(drag.id, { position: hit.point.toArray().map(r3) }); this.refreshSoon(); }
                }
                return;
            }
            if (this.placing) this.#ghost();
            else { const id = this.thingAt(m); if (id !== this.over) { this.over = id; c.classList.toggle("over", Boolean(id)); this.on.hover?.(id); this.redraw(); } }
        });
        const end = e => {
            if (!drag) return;
            const was = drag; drag = null; this.flying = false;
            if (c.hasPointerCapture(e.pointerId)) c.releasePointerCapture(e.pointerId);
            if (was.kind === "thing" && was.started) { this.changed = false; this.on.moved?.(); }
            if (was.kind === "empty" && !was.moved && !e.shiftKey) this.on.pick?.(null);
            if (was.kind === "look" && Math.hypot(at(e).x - was.from.x, at(e).y - was.from.y) < 3 && this.placing) this.on.cancel?.();
        };
        c.addEventListener("pointerup", end);
        c.addEventListener("pointercancel", end);
        c.addEventListener("pointerleave", () => { if (!drag) this.mouse = null; });
        c.addEventListener("dblclick", e => { const id = this.thingAt(at(e)); if (id) this.focusOn(id); });
        c.addEventListener("wheel", e => {
            e.preventDefault();
            const m = at(e), ray = this.#ray(m), hit = this.groundAt(m), step = Math.max(1.2, Math.min(60, (hit?.distance ?? 20) * 0.16)) * (e.deltaY < 0 ? 1 : -1);
            if (hit && step > 0 && hit.distance < step + 0.8) return;
            this.camera.position.addScaledVector(ray.direction, step);
            this.redraw();
        }, { passive: false });
        const typing = e => /^(input|textarea|select)$/i.test(e.target?.tagName ?? "") || e.target?.isContentEditable;
        addEventListener("keydown", e => { if (!typing(e) && !e.ctrlKey && !e.metaKey && !e.altKey && FLY[e.code]) { this.keys.add(e.code); this.redraw(); } });
        addEventListener("keyup", e => this.keys.delete(e.code));
        addEventListener("blur", () => this.keys.clear());
    }
    refreshSoon() { if (this.soon) return; this.soon = requestAnimationFrame(() => { this.soon = 0; this.#frameOnly(); const e = this.things.get([...this.selected][0]); if (e) this.handle.position.set(...e.t.position); this.redraw(); }); }

    #forward() { const y = this.look.yaw * RAD, p = this.look.pitch * RAD; return new THREE.Vector3(Math.cos(y) * Math.cos(p), Math.sin(y) * Math.cos(p), Math.sin(p)); }
    #side() { const y = this.look.yaw * RAD; return new THREE.Vector3(Math.sin(y), -Math.cos(y), 0); }
    #top() { return this.#side().cross(this.#forward()); }
    #reach() { return this.level?.raycast(this.camera.position, this.#forward(), 400)?.distance ?? 40; }

    // ---- camera

    lookFrom(position, target) {
        this.camera.position.set(...position);
        const d = v3(target).sub(this.camera.position).normalize();
        this.look.yaw = Math.atan2(d.y, d.x) / RAD;
        this.look.pitch = Math.asin(Math.max(-1, Math.min(1, d.z))) / RAD;
        this.focus = v3(target);
        this.redraw();
    }
    focusOn(id) {
        const e = this.things.get(id);
        if (!e) return;
        const b = this.#bounds(e), c = b.getCenter(new THREE.Vector3()), r = Math.max(2.5, b.getSize(new THREE.Vector3()).length() / 2);
        this.showPlace(c.toArray(), r * 2.4 + 3);
    }
    // Looks at a place from the open side: tries directions around it until none of the level is in between.
    showPlace(at, distance = 18, pitch = 32) {
        const c = v3(at);
        let best;
        for (let i = 0; i < 12; i++) for (const p of [pitch, 52, 74]) {
            const yaw = (this.look.yaw + 180 + (i % 2 ? 1 : -1) * Math.ceil(i / 2) * 30) * RAD, d = new THREE.Vector3(Math.cos(yaw) * Math.cos(p * RAD), Math.sin(yaw) * Math.cos(p * RAD), Math.sin(p * RAD));
            const hit = this.level?.raycast(c.clone().addScaledVector(d, distance), d.clone().negate(), distance - 1.2), free = hit ? hit.distance : distance;
            const clear = !hit || distance - hit.distance < 2.5;
            const score = (clear ? 100 : 0) - i - (p === pitch ? 0 : p / 10) + free * 0.01;
            if (!best || score > best.score) best = { score, d };
        }
        this.lookFrom(c.clone().addScaledVector(best.d, distance).toArray(), at);
    }
    plan() { const f = this.focus ?? this.camera.position; this.lookFrom([f.x, f.y, f.z + 70], [f.x, f.y + 0.01, f.z]); this.look.yaw = 90; this.look.pitch = -89; this.redraw(); }

    // ---- drawing

    step(now) {
        const dt = Math.min(0.1, (now - this.clock) / 1000);
        this.clock = now;
        if (this.keys.size) {
            const f = this.#forward(), s = this.#side(), move = new THREE.Vector3(), fast = this.keys.has("ShiftLeft") || this.keys.has("ShiftRight");
            for (const k of this.keys) { const d = FLY[k]; if (d) move.addScaledVector(f, d[0]).addScaledVector(s, d[1]).addScaledVector(UP, d[2]); }
            if (move.lengthSq()) { this.camera.position.addScaledVector(move.normalize(), dt * this.look.speed * (fast ? 4 : 1)); this.dirty = true; }
        }
        if (this.spin) { this.spin.angle += dt * this.spin.speed; const { at, distance, height, angle } = this.spin; this.lookFrom([at[0] + Math.cos(angle) * distance, at[1] + Math.sin(angle) * distance, at[2] + height], at); }
        if (!this.dirty) return;
        this.dirty = false;
        this.draw();
    }
    draw() {
        this.camera.lookAt(this.camera.position.clone().add(this.#forward()));
        this.camera.updateMatrixWorld();
        this.renderer.render(this.scene, this.camera);
        this.#places();
        this.on.drawn?.(this.camera, this.look);
    }
    #places() {
        const w = this.host.clientWidth, h = this.host.clientHeight, p = new THREE.Vector3();
        for (const [id, e] of this.things) {
            const picked = this.selected.has(id) || this.over === id, t = e.t, el = e.label;
            const far = Math.hypot(...t.position.map((v, k) => v - this.camera.position.getComponent(k)));
            if (id === "ghost" || !el.textContent || (!picked && (!this.show.labels || far > (t.type === "prop" ? 0 : 140)))) { el.hidden = true; continue; }
            p.set(t.position[0], t.position[1], t.position[2] + (t.type === "zone" ? t.size[2] : (e.top ?? 2) * (t.scale ?? 1)) + 0.35).project(this.camera);
            if (p.z > 1 || Math.abs(p.x) > 1.1 || Math.abs(p.y) > 1.1) { el.hidden = true; continue; }
            el.hidden = false;
            el.style.transform = `translate(-50%, -100%) translate(${Math.round(((p.x + 1) / 2) * w)}px, ${Math.round(((1 - p.y) / 2) * h)}px)`;
            el.style.opacity = picked ? 1 : Math.max(0.35, 1 - far / 180);
        }
    }

    // A small picture of a model, for the lists.
    async picture(template, size = 132) {
        const m = await this.model(template);
        if (!m) return null;
        this.studio ??= (() => { const r = new THREE.WebGLRenderer({ antialias: true, alpha: true, preserveDrawingBuffer: true }); r.setPixelRatio(1); return { r, scene: new THREE.Scene(), cam: new THREE.PerspectiveCamera(30, 1, 0.01, 4000) }; })();
        const { r, scene, cam } = this.studio, material = m.material, mesh = new THREE.Mesh(m.geometry, material);
        r.setSize(size, size, false);
        scene.clear(); scene.add(mesh);
        const c = m.box.getCenter(new THREE.Vector3()), s = m.geometry.boundingSphere.radius || 1;
        cam.up.set(0, 0, 1);
        cam.position.set(c.x + s * 2.9, c.y - s * 2.3, c.z + s * 1.35);
        cam.lookAt(c);
        const far = material.uniforms.far.value, light = material.uniforms.light.value;
        material.uniforms.far.value = 1e7; material.uniforms.light.value = 2;
        r.render(scene, cam);
        material.uniforms.far.value = far; material.uniforms.light.value = light;
        return r.domElement.toDataURL("image/webp", 0.86);
    }
}

const FLY = { KeyW: [1, 0, 0], KeyS: [-1, 0, 0], KeyA: [0, -1, 0], KeyD: [0, 1, 0], KeyE: [0, 0, 1], KeyQ: [0, 0, -1], ArrowUp: [1, 0, 0], ArrowDown: [-1, 0, 0], ArrowLeft: [0, -1, 0], ArrowRight: [0, 1, 0], ShiftLeft: [0, 0, 0], ShiftRight: [0, 0, 0] };
export const r3 = v => Math.round(v * 1000) / 1000;

const lookOf = t => JSON.stringify([t.type, t.type === "squad" ? (t.members ?? []).map(m => [m.enemy, m.count]) : null, t.template, t.shape, t.team, t.ammo, t.letter, t.item, t.type === "device" ? t.reach : null]);
const RING = new THREE.RingGeometry(0.5, 0.58, 40);
function ring(r, colour) { const m = new THREE.Mesh(new THREE.RingGeometry(r - 0.07, r, 64), new THREE.MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.9, side: THREE.DoubleSide, depthWrite: false })); m.position.z = 0.06; return m; }
function stand(colour, r, h) { return new THREE.Mesh(new THREE.CylinderGeometry(r, r, h, 16).rotateX(Math.PI / 2).translate(0, 0, h / 2), new THREE.MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.35 })); }
function pole(colour, h) { return new THREE.Mesh(new THREE.CylinderGeometry(0.03, 0.03, h, 6).rotateX(Math.PI / 2).translate(0, 0, h / 2), new THREE.MeshBasicMaterial({ color: colour })); }
function arrow(colour) { const s = new THREE.Shape([new THREE.Vector2(0.7, -0.22), new THREE.Vector2(1.25, 0), new THREE.Vector2(0.7, 0.22)]); const m = new THREE.Mesh(new THREE.ShapeGeometry(s), new THREE.MeshBasicMaterial({ color: colour, side: THREE.DoubleSide })); m.position.z = 0.07; return m; }
function guardian(colour) { const g = new THREE.CapsuleGeometry(0.3, 1.25, 4, 16).rotateX(Math.PI / 2).translate(0, 0, 0.95); return new THREE.Mesh(g, new THREE.MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.55 })); }
function prism(base, height, colour, opacity) {
    const at = [];
    for (let i = 0; i < base.length; i++) { const a = base[i], b = base[(i + 1) % base.length]; at.push(...a, ...b, a[0], a[1], a[2] + height, b[0], b[1], b[2] + height, ...a, a[0], a[1], a[2] + height); }
    const g = new THREE.BufferGeometry();
    g.setAttribute("position", new THREE.Float32BufferAttribute(at, 3));
    return new THREE.LineSegments(g, new THREE.LineBasicMaterial({ color: colour, transparent: true, opacity }));
}
