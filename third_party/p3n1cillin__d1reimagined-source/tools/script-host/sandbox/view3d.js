// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The world in 3D: the level (<world>.glb) or the walk map, with the squads, objects, trigger volumes, goal markers and
// the player in it. z is up, as in the map file.
import * as THREE from "three";
import { GLTFLoader } from "./vendor/three/examples/jsm/loaders/GLTFLoader.js";
import { act, app, boxOf, corners, el, isDoor, place, say } from "./common.js";

const EYE = 1.7;
const FACTIONS = [[/hive|thrall|acolyte|knight|wizard|ogre/i, 0x5fd35f], [/vex|goblin|hobgoblin|minotaur|harpy|hydra/i, 0xd89a3c],
  [/cabal|legionary|phalanx|centurion|psion|colossus/i, 0xc04040], [/taken/i, 0xd8d8ff], [/fallen|dreg|vandal|captain|shank|servitor|walker/i, 0x4a90ff]];
const faction = (name) => FACTIONS.find(([find]) => find.test(name))?.[1] ?? 0xe5555f;

export function createView3d(host, { drop }) {
  THREE.Object3D.DEFAULT_UP.set(0, 0, 1);
  let renderer;
  try {
    renderer = new THREE.WebGLRenderer({ antialias: true });
  } catch {
    return null; // no 3D on this computer: the flat map stays
  }
  host.append(renderer.domElement);
  const canvas = renderer.domElement;
  canvas.tabIndex = 0;
  canvas.setAttribute("aria-label", "The world in 3D. Drag orbits, right drag looks around, W A S D Q E fly, click walks there, shift-click puts the player there.");
  const names = el("div", { className: "names" });
  host.append(names);
  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x101318);
  const sky = new THREE.HemisphereLight(0xdde6ff, 0x30281c, 1.3);
  scene.add(sky);
  const sun = new THREE.DirectionalLight(0xffffff, 0.9);
  sun.position.set(1, 0.5, 2);
  scene.add(sun);
  const camera = new THREE.PerspectiveCamera(60, 1, 0.3, 20000);
  const view = { mode: "orbit", target: new THREE.Vector3(), yaw: -Math.PI / 2, pitch: 0.7, dist: 80 };
  let level = new THREE.Group(); // the game's own geometry: one batch per area
  let walk = new THREE.Group();
  const things = new THREE.Group();
  scene.add(level, walk, things);
  const shown = { layer: "level", area: "all" };
  let geometry = "none";
  let labels = [];
  let dirty = true;
  const keys = new Set();

  // Shapes and colours are made once and reused.
  const shapes = {
    body: new THREE.CapsuleGeometry(0.4, 1, 4, 8).rotateX(Math.PI / 2),
    nose: new THREE.ConeGeometry(0.2, 0.7, 8).rotateZ(-Math.PI / 2),
    box: new THREE.BoxGeometry(1, 1, 1),
    diamond: new THREE.OctahedronGeometry(1),
  };
  const materials = new Map();
  const material = (color, opacity = 1, onTop = false) => {
    const id = `${color} ${opacity} ${onTop}`;
    if (!materials.has(id)) {
      materials.set(id, new THREE.MeshLambertMaterial({ color, opacity, transparent: opacity < 1, depthWrite: opacity === 1, depthTest: !onTop, side: opacity < 1 ? THREE.DoubleSide : THREE.FrontSide }));
    }
    return materials.get(id);
  };
  const mesh = (shape, color, at, scale, more = {}) => {
    const m = new THREE.Mesh(shape, material(color, more.opacity, more.onTop));
    m.position.set(...at);
    if (scale) m.scale.set(...scale);
    if (more.yaw) m.rotation.z = (more.yaw * Math.PI) / 180;
    if (more.onTop) m.renderOrder = 10;
    m.userData.key = more.key;
    things.add(m);
    return m;
  };
  const label = (at, text) => labels.push({ at: new THREE.Vector3(...at), text });
  const line = (points, color) => {
    const g = new THREE.BufferGeometry().setFromPoints(points);
    things.add(new THREE.Line(g, new THREE.LineBasicMaterial({ color })));
  };

  function walkMesh() {
    const group = new THREE.Group();
    const [low, high] = (app.map?.mesh ?? []).reduce((r, m) => {
      for (let i = 2; i < m.verts.length; i += 3) r = [Math.min(r[0], m.verts[i]), Math.max(r[1], m.verts[i])];
      return r;
    }, [Infinity, -Infinity]);
    // Lifted a little in front so that it shows through where it lies on the level.
    const paint = new THREE.MeshLambertMaterial({ vertexColors: true, flatShading: true, side: THREE.DoubleSide, polygonOffset: true, polygonOffsetFactor: -2 });
    const color = new THREE.Color();
    for (const m of app.map?.mesh ?? []) {
      const g = new THREE.BufferGeometry();
      g.setAttribute("position", new THREE.Float32BufferAttribute(m.verts, 3));
      const colors = new Float32Array(m.verts.length);
      for (let i = 0; i < m.verts.length; i += 3) {
        color.setHSL(0.6, 0.18, 0.12 + (0.3 * (m.verts[i + 2] - low)) / (high - low || 1)).toArray(colors, i);
      }
      g.setAttribute("color", new THREE.BufferAttribute(colors, 3));
      g.setIndex(m.tris);
      g.computeVertexNormals();
      const tile = new THREE.Mesh(g, paint);
      tile.name = m.set === null || m.set === undefined ? "area_0" : `set_${m.set}`;
      group.add(tile);
    }
    return group;
  }

  const shared = new Set(Object.values(shapes));
  const clear = (group) => group.traverse((o) => {
    if (o.isBatchedMesh) o.dispose();
    else if (o.geometry && !shared.has(o.geometry)) o.geometry.dispose();
  });
  const swap = (old, next) => {
    clear(old);
    scene.remove(old);
    scene.add(next);
    return next;
  };

  // A level has thousands of meshes; each area becomes one batch (one draw call), coloured per piece.
  const paintLevel = new THREE.MeshLambertMaterial({ side: THREE.DoubleSide });
  function batch(area) {
    const parts = [];
    area.traverse((o) => o.isInstancedMesh && parts.push(o));
    const geometries = [...new Set(parts.map((p) => p.geometry))];
    const sum = (of) => geometries.reduce((n, g) => n + of(g).count, 0);
    const pieces = parts.reduce((n, p) => n + p.count, 0);
    const all = new THREE.BatchedMesh(pieces, sum((g) => g.attributes.position), sum((g) => g.index), paintLevel);
    const ids = new Map(geometries.map((g) => [g, all.addGeometry(g)]));
    const matrix = new THREE.Matrix4();
    for (const part of parts) {
      for (let i = 0; i < part.count; i++) {
        const id = all.addInstance(ids.get(part.geometry));
        part.getMatrixAt(i, matrix);
        all.setMatrixAt(id, matrix);
        all.setColorAt(id, part.material.color);
      }
    }
    all.sortObjects = false; // nothing is transparent, and sorting 100 000 pieces each frame is not free
    all.name = area.name;
    return all;
  }

  // What is visible: the level, the walk map or both, of one area or all (area_0 is what areas share).
  function show() {
    const has = level.children.length > 0;
    const layer = has ? shown.layer : "walk";
    level.visible = layer !== "walk";
    walk.visible = layer !== "level";
    for (const o of [...level.children, ...walk.children]) o.visible = shown.area === "all" || o.name === shown.area || o.name === "area_0";
    dirty = true;
  }
  function choose(what, value) {
    shown[what] = value;
    show();
  }

  async function load() {
    walk = swap(walk, walkMesh());
    level = swap(level, new THREE.Group());
    geometry = walk.children.length ? "walk map" : "none";
    shown.area = "all";
    show();
    frame();
    try {
      const res = await fetch("/api/geo");
      if (res.status !== 200) return geometry;
      const gltf = await new GLTFLoader().parseAsync(await res.arrayBuffer(), "");
      // The batches are placed in the file's z-up metres, below the node that turns them for other viewers.
      const next = new THREE.Group();
      for (const area of gltf.scene.getObjectByName("z_up").children) next.add(batch(area));
      level = swap(level, next);
      geometry = "level";
      show();
      frame();
    } catch (error) {
      say(`the level geometry could not be read: ${error.message}`);
    }
    return geometry;
  }

  const areas = () => [...new Set([...level.children, ...walk.children].map((o) => o.name))]
    .sort((a, b) => a.localeCompare(b, "en", { numeric: true }));

  // Without any geometry the places of the rows still give the camera something to look at.
  function frame() {
    const box = new THREE.Box3().setFromObject(walk.children.length ? walk : level);
    const player = app.state.player?.p;
    if (player && (player[0] || player[1])) view.target.set(...player);
    else if (!box.isEmpty()) box.getCenter(view.target);
    view.dist = box.isEmpty() ? 60 : Math.min(250, box.getSize(new THREE.Vector3()).length() / 2 || 60);
    draw();
  }

  const volume = (box, color, key) => {
    const points = corners(box).map(([x, y]) => new THREE.Vector2(x, y));
    const g = new THREE.ExtrudeGeometry(new THREE.Shape(points), { depth: 2 * box.h[2], bevelEnabled: false });
    mesh(g, color, [0, 0, box.c[2] - box.h[2]], null, { opacity: 0.16, key });
    const edges = new THREE.LineSegments(new THREE.EdgesGeometry(g), new THREE.LineBasicMaterial({ color }));
    edges.position.z = box.c[2] - box.h[2];
    things.add(edges);
  };

  function squad(row, s, shown) {
    const places = app.map?.rows?.[row.key]?.places ?? [];
    if (places.length === 0) return;
    const standing = s && s.s !== "none";
    const dead = s?.s === "dead";
    const count = Math.min(12, standing ? Math.max(1, dead ? s.want : s.alive) : 1);
    for (let i = 0; i < count; i++) {
      const at = places[i % places.length];
      const p = [at.p[0] + Math.floor(i / places.length) * 1.2, at.p[1], at.p[2] + (dead ? 0.4 : 0.9)];
      const color = !standing ? 0x767d88 : dead ? 0x4a3034 : faction(row.name);
      const body = mesh(shapes.body, color, p, null, { opacity: standing ? 1 : 0.55, key: row.key });
      if (dead) body.rotation.x = Math.PI / 2;
      else {
        const a = ((at.yaw ?? 0) * Math.PI) / 180;
        mesh(shapes.nose, color, [p[0] + 0.55 * Math.cos(a), p[1] + 0.55 * Math.sin(a), p[2] + 0.5], null, { yaw: at.yaw, key: row.key });
      }
    }
    const first = places[0].p;
    if (standing || shown) label([first[0], first[1], first[2] + 2.4], `${row.name}${s?.s === "alive" ? ` x${s.alive}` : dead ? " (dead)" : ""}`);
  }

  function thing(row, s) {
    const at = app.map?.rows?.[row.key]?.places?.[0];
    if (!at) return;
    const picked = row.key === app.selected;
    if (isDoor(row.name) || row.kind === "device") {
      const open = (s?.position ?? 0) > 0.5;
      mesh(shapes.box, picked ? 0xffffff : 0xb08850, [at.p[0], at.p[1], at.p[2] + (open ? 4.2 : 1.5)], [0.5, 4, 3], { opacity: open ? 0.3 : 0.95, yaw: at.yaw, key: row.key });
    } else {
      mesh(shapes.box, picked ? 0xffffff : s?.usable ? 0xffd24a : 0x7fd18b, [at.p[0], at.p[1], at.p[2] + 0.6], [0.8, 0.8, 1.2], { opacity: s?.present || s?.usable ? 1 : 0.45, yaw: at.yaw, key: row.key });
    }
    if (picked || s?.usable) label([at.p[0], at.p[1], at.p[2] + 2], `${row.name}${s?.usable ? " (usable)" : ""}`);
  }

  function draw() {
    clear(things);
    things.clear();
    labels = [];
    const player = app.state.player?.p;
    for (const row of app.rows) {
      const s = app.state.rows[row.key];
      const shown = app.ticked.has(row.key) || row.key === app.selected;
      if (row.kind === "objective") {
        if ((s?.s === "active" || s?.s === "incoming") && s.marker) {
          const [x, y, z] = s.marker;
          mesh(shapes.diamond, 0xffd24a, [x, y, z + 2.5], [0.5, 0.5, 0.8], { onTop: true, key: row.key });
          label([x, y, z + 4], player ? `${Math.round(Math.hypot(x - player[0], y - player[1], z - player[2]))} m` : "goal");
        }
      } else if (row.kind === "squad") {
        if (shown || (s && s.s !== "none")) squad(row, s, shown);
      } else if (["trigger", "monitor", "volume"].includes(row.kind)) {
        const box = boxOf(row.key);
        if (box && (shown || s?.armed || s?.inside)) {
          volume(box, row.key === app.selected ? 0xffffff : s?.fired || s?.inside ? 0x7fd18b : 0x6cb2ff, row.key);
          if (row.key === app.selected) label([box.c[0], box.c[1], box.c[2] + box.h[2]], row.name);
        } else if (!box && shown && place(row.key)) mesh(shapes.diamond, 0x6cb2ff, place(row.key), [0.5, 0.5, 0.5], { key: row.key });
      } else if ((row.kind === "object" || row.kind === "device") && (shown || s?.present || s?.usable)) thing(row, s);
    }
    if (player) {
      const way = app.state.player.path;
      const next = way?.[0];
      if (next && Math.hypot(next[0] - player[0], next[1] - player[1]) > 0.1) view.heading = Math.atan2(next[1] - player[1], next[0] - player[0]);
      if (view.mode !== "walk") {
        mesh(shapes.body, 0xffffff, [player[0], player[1], player[2] + 0.9]);
        const h = view.heading ?? 0;
        mesh(shapes.nose, 0xffffff, [player[0] + 0.6 * Math.cos(h), player[1] + 0.6 * Math.sin(h), player[2] + 1.4], null, { yaw: (h * 180) / Math.PI });
        label([player[0], player[1], player[2] + 2.6], "player");
      }
      if (way?.length) line([player, ...way].map((p) => new THREE.Vector3(p[0], p[1], p[2] + 0.3)), 0xffffff);
    }
    dirty = true;
  }

  // ---- Camera ---------------------------------------------------------------------------------------------------

  const direction = () => new THREE.Vector3(Math.cos(view.pitch) * Math.cos(view.yaw), Math.cos(view.pitch) * Math.sin(view.yaw), Math.sin(view.pitch));

  function aim() {
    const player = app.state.player?.p;
    if (view.mode === "follow" && player) view.target.set(...player);
    // Indoors and from eye height most faces are turned from the sun: more light there, also from below.
    const eye = view.mode === "walk";
    sky.intensity = eye ? 2.4 : 1.3;
    sky.groundColor.set(eye ? 0x8a8070 : 0x30281c);
    if (eye && player) {
      camera.position.set(player[0], player[1], player[2] + EYE);
      camera.lookAt(camera.position.clone().sub(direction()));
      return;
    }
    camera.position.copy(view.target).addScaledVector(direction(), view.dist);
    camera.lookAt(view.target);
  }

  function setMode(mode) {
    view.mode = mode;
    if (mode === "top") view.pitch = Math.PI / 2 - 0.001;
    else if (mode === "walk") {
      view.pitch = 0;
      view.yaw = (view.heading ?? 0) + Math.PI;
    } else if (view.pitch > 1.5 || view.pitch === 0) view.pitch = 0.7;
    if (mode === "follow") view.dist = Math.min(view.dist, 30);
    draw();
  }

  function cut(height) {
    renderer.clippingPlanes = height === null ? [] : [new THREE.Plane(new THREE.Vector3(0, 0, -1), height)];
    dirty = true;
  }

  function fly(seconds) {
    const speed = (keys.has("shift") ? 60 : 15) * seconds * Math.max(1, view.dist / 60);
    const forward = direction().negate();
    const right = forward.clone().cross(camera.up).normalize();
    const moves = { w: forward, s: forward.clone().negate(), d: right, a: right.clone().negate(), e: camera.up, q: camera.up.clone().negate() };
    let moved = false;
    for (const key of keys) {
      if (!moves[key]) continue;
      view.target.addScaledVector(moves[key], speed);
      moved = true;
    }
    if (moved && (view.mode === "follow" || view.mode === "walk")) view.mode = "orbit";
    dirty ||= moved;
  }

  // ---- Pointer and keys -------------------------------------------------------------------------------------------

  const ray = new THREE.Raycaster();
  const under = (event, objects) => {
    const r = canvas.getBoundingClientRect();
    ray.setFromCamera(new THREE.Vector2(((event.clientX - r.left) / r.width) * 2 - 1, 1 - ((event.clientY - r.top) / r.height) * 2), camera);
    const plane = renderer.clippingPlanes[0];
    return ray.intersectObjects(objects, true).find((hit) => !plane || plane.distanceToPoint(hit.point) >= 0);
  };
  let drag;
  canvas.addEventListener("contextmenu", (e) => e.preventDefault());
  canvas.addEventListener("pointerdown", (e) => {
    canvas.focus();
    canvas.setPointerCapture(e.pointerId);
    drag = { x: e.clientX, y: e.clientY, button: e.button, moved: false };
  });
  canvas.addEventListener("pointermove", (e) => {
    if (!drag || (!drag.moved && Math.hypot(e.clientX - drag.x, e.clientY - drag.y) < 4)) return;
    const [dx, dy] = [e.clientX - drag.x, e.clientY - drag.y];
    Object.assign(drag, { x: e.clientX, y: e.clientY, moved: true });
    if (drag.button === 1) {
      const forward = direction().negate();
      const right = forward.clone().cross(camera.up).normalize();
      view.target.addScaledVector(right, (-dx * view.dist) / 700).addScaledVector(right.cross(forward), (dy * view.dist) / 700);
    } else {
      const eye = drag.button === 2 && view.mode !== "walk" ? camera.position.clone() : undefined;
      view.yaw -= dx * 0.006;
      view.pitch = Math.max(-1.5, Math.min(1.55, view.pitch + dy * 0.006));
      // Right drag turns the camera where it stands.
      if (eye) view.target.copy(eye).addScaledVector(direction(), -view.dist);
    }
    dirty = true;
  });
  canvas.addEventListener("pointerup", (e) => {
    const was = drag;
    drag = undefined;
    if (!was || was.moved || was.button !== 0 || !app.state.world) return;
    const picked = !e.shiftKey && under(e, things.children.filter((o) => o.userData.key));
    if (picked) return app.select(picked.object.userData.key);
    // Walking goes by the walk map, also while only the level is shown. Where the game has no walk map (some spawns:
    // strike_vampire's), the level is taken: Shift-click still puts the player there, and a click says there is no path.
    const hit = under(e, walk.children.filter((o) => o.visible)) ?? under(e, [level]);
    if (hit) act(e.shiftKey ? "put" : "walk", { p: hit.point.toArray() });
    return undefined;
  });
  canvas.addEventListener("wheel", (e) => {
    e.preventDefault();
    view.dist = Math.max(2, Math.min(4000, view.dist * (e.deltaY > 0 ? 1.15 : 1 / 1.15)));
    dirty = true;
  }, { passive: false });
  canvas.addEventListener("keydown", (e) => {
    const key = e.key.toLowerCase();
    if (e.ctrlKey || e.metaKey || !["w", "a", "s", "d", "q", "e", "shift", "f"].includes(key)) return;
    e.preventDefault();
    if (key !== "f") keys.add(key);
    else if (app.selected && place(app.selected)) view.target.set(...place(app.selected));
    dirty = true;
  });
  canvas.addEventListener("keyup", (e) => keys.delete(e.key.toLowerCase()));
  canvas.addEventListener("blur", () => keys.clear());
  canvas.addEventListener("dragover", (e) => e.preventDefault());
  canvas.addEventListener("drop", (e) => {
    e.preventDefault();
    drop(e.dataTransfer.getData("text/plain"));
  });

  // Orbit around what was picked.
  function focus(key) {
    look(place(key));
  }
  function look(at) {
    if (at) {
      view.target.set(...at);
      if (view.mode !== "top") view.mode = "orbit";
      view.dist = Math.min(view.dist, 40);
    }
    draw();
  }

  let size = "";
  let last = performance.now();
  const projected = new THREE.Vector3();
  renderer.setAnimationLoop((now) => {
    const seconds = Math.min(0.1, (now - last) / 1000);
    last = now;
    const { width, height } = host.getBoundingClientRect();
    if (width === 0 || height === 0) return;
    if (size !== `${width} ${height}`) {
      size = `${width} ${height}`;
      renderer.setSize(width, height);
      camera.aspect = width / height;
      camera.updateProjectionMatrix();
      dirty = true;
    }
    if (keys.size > 0) fly(seconds);
    if (!dirty) return;
    dirty = false;
    aim();
    renderer.render(scene, camera);
    names.replaceChildren(...labels.slice(0, 80).flatMap((l) => {
      projected.copy(l.at).project(camera);
      if (projected.z > 1 || Math.abs(projected.x) > 1 || Math.abs(projected.y) > 1) return [];
      const span = el("span", { textContent: l.text });
      span.style.left = `${((projected.x + 1) / 2) * width}px`;
      span.style.top = `${((1 - projected.y) / 2) * height}px`;
      return [span];
    }));
  });

  return { load, draw, frame, focus, look, setMode, cut, choose, areas, layered: () => level.children.length > 0 };
}
