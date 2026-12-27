// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The flat map from above, for computers without 3D and for a quick overview.
import { $, act, app, boxOf, corners, el, place } from "./common.js";

const view = { x: 0, y: 0, zoom: 4 };
let meshLayer = null;
const canvas = $("map");
const ctx = canvas.getContext("2d");
const screen = (p) => [(p[0] - view.x) * view.zoom + canvas.width / 2, canvas.height / 2 - (p[1] - view.y) * view.zoom];
const world = (x, y) => [(x - canvas.width / 2) / view.zoom + view.x, (canvas.height / 2 - y) / view.zoom + view.y];
const slice = () => ($("slice").checked ? Number($("height").value) : null);
const inSlice = (z) => slice() === null || Math.abs(z - slice()) <= 5;
let dots = [];

function heights() {
  let low = Infinity;
  let high = -Infinity;
  for (const mesh of app.map?.mesh ?? []) {
    for (let i = 2; i < mesh.verts.length; i += 3) {
      low = Math.min(low, mesh.verts[i]);
      high = Math.max(high, mesh.verts[i]);
    }
  }
  return low < high ? [low, high] : [0, 1];
}

// The walk map, shaded by height, drawn once per view.
function meshImage(low, high) {
  const key = [view.x, view.y, view.zoom, canvas.width, canvas.height, slice()].join();
  if (meshLayer?.key === key) return meshLayer.image;
  const image = el("canvas", { width: canvas.width, height: canvas.height });
  const g = image.getContext("2d");
  for (const mesh of app.map?.mesh ?? []) {
    const v = mesh.verts;
    for (let t = 0; t + 2 < mesh.tris.length; t += 3) {
      const corners = [0, 1, 2].map((k) => 3 * mesh.tris[t + k]);
      const z = (v[corners[0] + 2] + v[corners[1] + 2] + v[corners[2] + 2]) / 3;
      if (!inSlice(z)) continue;
      g.fillStyle = `hsl(215 18% ${18 + (30 * (z - low)) / (high - low)}%)`;
      g.beginPath();
      corners.forEach((c, i) => g[i ? "lineTo" : "moveTo"](...screen([v[c], v[c + 1]])));
      g.fill();
    }
  }
  meshLayer = { key, image };
  return image;
}

function dot(p, colour, key, text, size = 5) {
  const [x, y] = screen(p);
  ctx.fillStyle = colour;
  ctx.beginPath();
  ctx.arc(x, y, key === app.selected ? size + 3 : size, 0, 7);
  ctx.fill();
  if (text) {
    ctx.fillStyle = "#dde1e7";
    ctx.fillText(text, x + size + 3, y + 4);
  }
  if (key) dots.push({ x, y, key });
}

function volume(box) {
  ctx.beginPath();
  corners(box).forEach((c, i) => ctx[i ? "lineTo" : "moveTo"](...screen(c)));
  ctx.closePath();
  ctx.stroke();
}
export function draw() {
  if (canvas.hidden) return;
  const box = canvas.getBoundingClientRect();
  if (canvas.width !== Math.round(box.width) || canvas.height !== Math.round(box.height)) {
    canvas.width = Math.round(box.width);
    canvas.height = Math.round(box.height);
  }
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.font = "11px system-ui, sans-serif";
  dots = [];
  if (app.map) ctx.drawImage(meshImage(...heights()), 0, 0);
  for (const row of app.rows) {
    const s = app.state.rows[row.key];
    const shown = app.ticked.has(row.key) || row.key === app.selected;
    const marker = row.kind === "objective" && (s?.s === "active" || s?.s === "incoming") && s.marker;
    const standing = row.kind === "squad" && s && s.s !== "none";
    if (marker) dot(s.marker, "#ffd24a", row.key, "objective", 6);
    if (!shown && !standing) continue;
    const area = boxOf(row.key);
    if (area && inSlice(area.c[2]) && shown) {
      ctx.strokeStyle = row.key === app.selected ? "#ffffff" : "#6cb2ff";
      volume(area);
    }
    const p = place(row.key);
    if (!p || !inSlice(p[2])) continue;
    if (row.kind === "squad") {
      const colour = !standing ? "#8a919c" : s.s === "dead" ? "#5a3236" : "#e5555f";
      dot(p, colour, row.key, s?.s === "alive" ? `${s.alive}${shown ? ` ${row.name}` : ""}` : shown ? row.name : "");
    } else dot(p, row.kind === "trigger" || row.kind === "monitor" ? "#6cb2ff" : "#7fd18b", row.key, row.key === app.selected ? row.name : "", 4);
  }
  if (app.state.player) {
    if (app.state.player.path?.length) {
      ctx.strokeStyle = "#ffffff55";
      ctx.beginPath();
      [app.state.player.p, ...app.state.player.path].forEach((p, i) => ctx[i ? "lineTo" : "moveTo"](...screen(p)));
      ctx.stroke();
    }
    dot(app.state.player.p, "#ffffff", null, "player", 6);
  }
}

export function centre() {
  const p = app.state.player?.p;
  if (p) [view.x, view.y] = p;
  draw();
}

// The whole walk map in view; without one, the player.
export function fit() {
  if (canvas.hidden) return centre();
  let [x0, x1, y0, y1] = [Infinity, -Infinity, Infinity, -Infinity];
  for (const mesh of app.map?.mesh ?? []) {
    for (let i = 0; i < mesh.verts.length; i += 3) {
      [x0, x1] = [Math.min(x0, mesh.verts[i]), Math.max(x1, mesh.verts[i])];
      [y0, y1] = [Math.min(y0, mesh.verts[i + 1]), Math.max(y1, mesh.verts[i + 1])];
    }
  }
  if (x0 > x1) return centre();
  const box = canvas.getBoundingClientRect();
  Object.assign(view, { x: (x0 + x1) / 2, y: (y0 + y1) / 2, zoom: 0.95 * Math.min(box.width / (x1 - x0 || 1), box.height / (y1 - y0 || 1)) });
  draw();
}

canvas.addEventListener("wheel", (e) => {
  e.preventDefault();
  const before = world(e.offsetX, e.offsetY);
  view.zoom = Math.min(60, Math.max(0.2, view.zoom * (e.deltaY < 0 ? 1.2 : 1 / 1.2)));
  const after = world(e.offsetX, e.offsetY);
  view.x += before[0] - after[0];
  view.y += before[1] - after[1];
  draw();
}, { passive: false });

let drag = null;
canvas.addEventListener("pointerdown", (e) => {
  drag = { x: e.offsetX, y: e.offsetY, vx: view.x, vy: view.y, moved: false };
  canvas.setPointerCapture(e.pointerId);
});
canvas.addEventListener("pointermove", (e) => {
  if (!drag || (!drag.moved && Math.hypot(e.offsetX - drag.x, e.offsetY - drag.y) < 4)) return;
  drag.moved = true;
  view.x = drag.vx - (e.offsetX - drag.x) / view.zoom;
  view.y = drag.vy + (e.offsetY - drag.y) / view.zoom;
  draw();
});
canvas.addEventListener("pointerup", (e) => {
  const was = drag;
  drag = null;
  if (!was || was.moved || !app.state.world) return;
  const hit = dots.find((d) => Math.hypot(d.x - e.offsetX, d.y - e.offsetY) <= 8);
  if (hit && !e.shiftKey) return app.select(hit.key);
  const p = world(e.offsetX, e.offsetY);
  if (slice() !== null) p.push(slice());
  act(e.shiftKey ? "put" : "walk", { p });
});
canvas.addEventListener("keydown", (e) => {
  const step = 40 / view.zoom;
  const moves = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, step], ArrowDown: [0, -step] };
  if (moves[e.key]) {
    view.x += moves[e.key][0];
    view.y += moves[e.key][1];
  } else if (e.key === "+" || e.key === "=") view.zoom *= 1.2;
  else if (e.key === "-") view.zoom /= 1.2;
  else return;
  e.preventDefault();
  draw();
});

export function reset() {
  meshLayer = null;
  const [low, high] = heights();
  Object.assign($("height"), { min: low, max: high, step: 0.5, value: (low + high) / 2 });
  fit();
}

new ResizeObserver(draw).observe(canvas);
