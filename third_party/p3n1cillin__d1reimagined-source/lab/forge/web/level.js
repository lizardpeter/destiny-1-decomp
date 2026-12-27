// SPDX-License-Identifier: GPL-2.0-or-later
// The game's own level in the 3D view: reads the file lib/levelfile.mjs writes, draws it (one instanced mesh per
// piece, the small pictures in one texture stack) and answers where a ray meets it.
import * as THREE from "three";

export function parseLevel(buffer) {
    const view = new DataView(buffer), mark = String.fromCharCode(...new Uint8Array(buffer, 0, 4));
    if (mark !== "FGL1") throw new Error("This is not a level file.");
    const size = view.getUint32(4, true), head = JSON.parse(new TextDecoder().decode(new Uint8Array(buffer, 8, size))), base = 8 + size;
    const corners = m => (m.w === 2 ? new Uint16Array(buffer, base + m.i, m.m) : new Uint32Array(buffer, base + m.i, m.m));
    return { head, statics: head.statics.map(s => ({ ...s, vertices: new Int16Array(buffer, base + s.v, 8 * s.n), index: corners(s), instances: new Float32Array(buffer, base + s.at, 15 * s.count) })),
        terrain: head.terrain.map(t => ({ ...t, places: new Float32Array(buffer, base + t.v, 3 * t.n), index: corners(t) })),
        pictures: new Uint8Array(buffer, base + head.picture, 4 * head.texels * head.texels * head.layers) };
}

export function levelMaterial(pictures, texels, layers, options = {}) {
    const stack = new THREE.DataArrayTexture(layers ? pictures : new Uint8Array(4).fill(255), layers ? texels : 1, layers ? texels : 1, Math.max(1, layers));
    stack.colorSpace = THREE.SRGBColorSpace;
    stack.wrapS = stack.wrapT = THREE.RepeatWrapping;
    stack.minFilter = THREE.LinearMipmapLinearFilter;
    stack.magFilter = THREE.LinearFilter;
    stack.generateMipmaps = true;
    stack.anisotropy = 4;
    stack.needsUpdate = true;
    const uniforms = { stack: { value: stack }, clipZ: { value: 1e9 }, look: { value: 1 }, fog: { value: new THREE.Color(0x1c272c) }, far: { value: 1400 }, mix_: { value: new THREE.Vector4(0, 0, 0, 0) }, light: { value: 1 } };
    const material = new THREE.ShaderMaterial({ glslVersion: THREE.GLSL3, uniforms, side: THREE.FrontSide, ...options,
        vertexShader: `
            in vec4 uvt; in vec4 tint; in vec2 st;
            out vec3 vUv; out vec3 vWorld; out vec4 vTint;
            void main() {
                #ifdef USE_INSTANCING
                    vec4 world = modelMatrix * instanceMatrix * vec4(position, 1.0);
                #else
                    vec4 world = modelMatrix * vec4(position, 1.0);
                #endif
                vWorld = world.xyz;
                vUv = vec3(uvt.w > -0.5 ? vec2(st.x * uvt.x + uvt.y, st.y * uvt.x + uvt.z) : world.xy * 0.25, uvt.w);
                vTint = tint;
                gl_Position = projectionMatrix * viewMatrix * world;
            }`,
        fragmentShader: `
            precision highp float; precision highp sampler2DArray;
            uniform sampler2DArray stack; uniform float clipZ; uniform float look; uniform vec3 fog; uniform float far; uniform vec4 mix_; uniform float light;
            in vec3 vUv; in vec3 vWorld; in vec4 vTint;
            out vec4 color;
            vec3 toLinear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
            vec3 toScreen(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, 0.0), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }
            void main() {
                if (vWorld.z > clipZ) discard;
                vec3 n = normalize(cross(dFdx(vWorld), dFdy(vWorld)));
                vec3 toEye = cameraPosition - vWorld;
                if (dot(n, toEye) < 0.0) n = -n;
                vec3 base = toLinear(vTint.rgb);
                if (look > 0.5 && vUv.z > -0.5) {
                    // The ground has no texture places of its own (its tint says so): it is papered from the side it faces.
                    vec3 a = abs(n);
                    vec2 uv = vTint.a > 0.5 ? vUv.xy : 0.25 * (a.z > 0.5 ? vWorld.xy : a.x > a.y ? vWorld.yz : vWorld.xz);
                    vec4 s = texture(stack, vec3(uv, vUv.z)); if (s.a < 0.4) discard; base = s.rgb; }
                if (look > 1.5) base = vec3(0.42);
                float sky = 0.5 + 0.5 * n.z, sun = max(0.0, dot(n, normalize(vec3(0.45, 0.3, 0.84)))), front = max(0.0, dot(n, normalize(toEye)));
                vec3 lit = mix(vec3(0.17, 0.17, 0.20), vec3(0.50, 0.55, 0.62), sky) + vec3(1.05, 0.96, 0.84) * sun * 0.62 + vec3(0.14) * front;
                vec3 c = base * lit * light;
                float away = clamp((length(toEye) - far * 0.35) / (far * 0.65), 0.0, 1.0);
                c = mix(c, toLinear(fog), away * away * 0.9);
                c = mix(c, mix_.rgb, mix_.a);
                color = vec4(toScreen(c), 1.0);
            }` });
    return material;
}

// A ray's nearest hit on one mesh: a small tree of boxes over its triangles, built when the mesh is first asked for.
class Tree {
    constructor(places, stride, index) {
        const n = index.length / 3;
        this.places = places; this.stride = stride; this.index = index;
        this.order = new Uint32Array(n);
        const centre = new Float32Array(3 * n), box = new Float32Array(6 * n);
        for (let t = 0; t < n; t++) {
            this.order[t] = t;
            for (let k = 0; k < 3; k++) {
                const a = places[stride * index[3 * t] + k], b = places[stride * index[3 * t + 1] + k], c = places[stride * index[3 * t + 2] + k];
                box[6 * t + k] = Math.min(a, b, c); box[6 * t + 3 + k] = Math.max(a, b, c); centre[3 * t + k] = a + b + c;
            }
        }
        this.nodes = [];
        const build = (from, to) => {
            const node = { box: [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity], from, to, left: null, right: null }, lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity];
            for (let i = from; i < to; i++) {
                const t = this.order[i];
                for (let k = 0; k < 3; k++) {
                    node.box[k] = Math.min(node.box[k], box[6 * t + k]); node.box[3 + k] = Math.max(node.box[3 + k], box[6 * t + 3 + k]);
                    lo[k] = Math.min(lo[k], centre[3 * t + k]); hi[k] = Math.max(hi[k], centre[3 * t + k]);
                }
            }
            if (to - from <= 12) return node;
            const axis = [0, 1, 2].reduce((a, k) => (hi[k] - lo[k] > hi[a] - lo[a] ? k : a), 0), half = (lo[axis] + hi[axis]) / 2;
            let i = from, j = to - 1;
            while (i <= j) { if (centre[3 * this.order[i] + axis] < half) i++; else { const s = this.order[i]; this.order[i] = this.order[j]; this.order[j] = s; j--; } }
            if (i === from || i === to) i = (from + to) >> 1;
            node.left = build(from, i); node.right = build(i, to);
            return node;
        };
        this.root = n ? build(0, n) : null;
    }
    // origin o, direction d (any length); returns { t, triangle } with the smallest t under `best`.
    hit(o, d, best, side = 0) {
        if (!this.root) return undefined;
        const inv = [1 / d[0], 1 / d[1], 1 / d[2]], { places: p, stride: s, index: ix } = this;
        let found;
        const enter = b => {
            let lo = 0, hi = best;
            for (let k = 0; k < 3; k++) {
                let a = (b[k] - o[k]) * inv[k], z = (b[3 + k] - o[k]) * inv[k];
                if (a > z) { const w = a; a = z; z = w; }
                if (a > lo) lo = a;
                if (z < hi) hi = z;
                if (!(lo <= hi)) return -1;
            }
            return lo;
        };
        const stack = [this.root];
        while (stack.length) {
            const node = stack.pop();
            if (enter(node.box) < 0) continue;
            if (node.left) { stack.push(node.left, node.right); continue; }
            for (let i = node.from; i < node.to; i++) {
                const t = this.order[i], a = s * ix[3 * t], b = s * ix[3 * t + 1], c = s * ix[3 * t + 2];
                const ex = p[b] - p[a], ey = p[b + 1] - p[a + 1], ez = p[b + 2] - p[a + 2], fx = p[c] - p[a], fy = p[c + 1] - p[a + 1], fz = p[c + 2] - p[a + 2];
                const qx = d[1] * fz - d[2] * fy, qy = d[2] * fx - d[0] * fz, qz = d[0] * fy - d[1] * fx, det = ex * qx + ey * qy + ez * qz;
                if (Math.abs(det) < 1e-12 || side * det < 0) continue;
                const f = 1 / det, tx = o[0] - p[a], ty = o[1] - p[a + 1], tz = o[2] - p[a + 2], u = f * (tx * qx + ty * qy + tz * qz);
                if (u < 0 || u > 1) continue;
                const rx = ty * ez - tz * ey, ry = tz * ex - tx * ez, rz = tx * ey - ty * ex, v = f * (d[0] * rx + d[1] * ry + d[2] * rz);
                if (v < 0 || u + v > 1) continue;
                const dist = f * (fx * rx + fy * ry + fz * rz);
                if (dist > 1e-6 && dist < best) { best = dist; found = { t: dist, triangle: t }; }
            }
        }
        return found;
    }
    normal(t) {
        const { places: p, stride: s, index: ix } = this, a = s * ix[3 * t], b = s * ix[3 * t + 1], c = s * ix[3 * t + 2];
        const e = [p[b] - p[a], p[b + 1] - p[a + 1], p[b + 2] - p[a + 2]], f = [p[c] - p[a], p[c + 1] - p[a + 1], p[c + 2] - p[a + 2]];
        return [e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]];
    }
}

export class Level {
    constructor(buffer) {
        const data = parseLevel(buffer), { head } = data;
        this.head = head;
        this.group = new THREE.Group();
        this.group.name = "level";
        this.material = levelMaterial(data.pictures, head.texels, head.layers);
        this.pieces = [];
        this.box = new THREE.Box3();
        const tintOf = i => head.materials[i] ?? [-1, 128, 126, 122];
        for (const s of data.statics) {
            const [layer, r, g, b] = tintOf(s.material), geometry = new THREE.BufferGeometry(), raw = new THREE.InterleavedBuffer(s.vertices, 8);
            geometry.setAttribute("position", new THREE.InterleavedBufferAttribute(raw, 3, 0, true));
            geometry.setAttribute("st", new THREE.InterleavedBufferAttribute(raw, 2, 4, true));
            geometry.setIndex(new THREE.BufferAttribute(s.index, 1));
            const uvt = new Float32Array(4 * s.count), tint = new Uint8Array(4 * s.count), mesh = new THREE.InstancedMesh(geometry, this.material, s.count);
            const local = localBox(s.vertices, 8, 1 / 32767), boxes = [];
            for (let i = 0; i < s.count; i++) {
                const m = s.instances.subarray(15 * i, 15 * i + 15);
                mesh.instanceMatrix.array.set([m[0], m[4], m[8], 0, m[1], m[5], m[9], 0, m[2], m[6], m[10], 0, m[3], m[7], m[11], 1], 16 * i);
                uvt.set([m[12], m[13], m[14], s.uvs ? layer : -1], 4 * i);
                tint.set([r, g, b, 255], 4 * i);
                boxes.push(moved(local, m));
                this.box.expandByPoint(new THREE.Vector3(...boxes[i].slice(0, 3))); this.box.expandByPoint(new THREE.Vector3(...boxes[i].slice(3)));
            }
            geometry.setAttribute("uvt", new THREE.InstancedBufferAttribute(uvt, 4));
            geometry.setAttribute("tint", new THREE.InstancedBufferAttribute(tint, 4, true));
            mesh.frustumCulled = false;
            mesh.matrixAutoUpdate = false;
            this.group.add(mesh);
            this.pieces.push({ mesh, boxes, instances: s.instances, index: s.index, vertices: s.vertices, scale: 1 / 32767 });
        }
        for (const t of data.terrain) {
            const [layer, r, g, b] = tintOf(t.material), geometry = new THREE.BufferGeometry(), n = t.n;
            geometry.setAttribute("position", new THREE.BufferAttribute(t.places, 3));
            geometry.setIndex(new THREE.BufferAttribute(t.index, 1));
            const st = new Float32Array(2 * n), uvt = new Float32Array(4 * n), tint = new Uint8Array(4 * n);
            for (let i = 0; i < n; i++) { st[2 * i] = t.places[3 * i] / 4; st[2 * i + 1] = t.places[3 * i + 1] / 4; uvt.set([1, 0, 0, layer], 4 * i); tint.set([r, g, b, 0], 4 * i); }
            geometry.setAttribute("st", new THREE.BufferAttribute(st, 2));
            geometry.setAttribute("uvt", new THREE.BufferAttribute(uvt, 4));
            geometry.setAttribute("tint", new THREE.BufferAttribute(tint, 4, true));
            const mesh = new THREE.Mesh(geometry, this.material);
            mesh.frustumCulled = false;
            this.group.add(mesh);
            const box = localBox(t.places, 3, 1);
            this.box.expandByPoint(new THREE.Vector3(...box.slice(0, 3))); this.box.expandByPoint(new THREE.Vector3(...box.slice(3)));
            this.pieces.push({ mesh, boxes: [box], index: t.index, places: t.places });
        }
    }

    set clip(z) { this.material.uniforms.clipZ.value = z; }
    get clip() { return this.material.uniforms.clipZ.value; }
    set look(n) { this.material.uniforms.look.value = n; }

    tree(piece) {
        if (!piece.tree) {
            if (piece.places) piece.tree = new Tree(piece.places, 3, piece.index);
            else {
                const n = piece.vertices.length / 8, places = new Float32Array(3 * n);
                for (let i = 0; i < n; i++) for (let k = 0; k < 3; k++) places[3 * i + k] = piece.vertices[8 * i + k] * piece.scale;
                piece.tree = new Tree(places, 3, piece.index);
            }
        }
        return piece.tree;
    }

    // The nearest place a ray meets the level under the clip height: { point, normal, distance }.
    // `through`: also the backs of walls, which are not drawn.
    raycast(origin, direction, most = 5000, through = false) {
        let best = most, found;
        const o = [origin.x, origin.y, origin.z], d = [direction.x, direction.y, direction.z], clip = this.clip;
        const tries = [];
        for (const piece of this.pieces) piece.boxes.forEach((b, i) => { const t = boxHit(b, o, d, best); if (t >= 0) tries.push([t, piece, i]); });
        tries.sort((a, b) => a[0] - b[0]);
        for (const [near, piece, i] of tries) {
            if (near > best) break;
            const tree = this.tree(piece), m = piece.instances?.subarray(15 * i, 15 * i + 15), inverse = m && invert(m);
            const lo = m ? apply(inverse, o, 1) : o, ld = m ? apply(inverse, d, 0) : d;
            let start = 0, from = lo, hit;
            // Skip what the clip height hides.
            for (let tries2 = 0; tries2 < 8; tries2++) {
                hit = tree.hit(from, ld, best - start, through ? 0 : m && turned(m) ? -1 : 1);
                if (!hit) break;
                const z = o[2] + d[2] * (start + hit.t);
                if (z <= clip) break;
                start += hit.t + 1e-4;
                from = [lo[0] + ld[0] * start, lo[1] + ld[1] * start, lo[2] + ld[2] * start];
                hit = undefined;
            }
            if (!hit) continue;
            best = start + hit.t;
            const n = tree.normal(hit.triangle), w = m ? [n[0] * inverse[0] + n[1] * inverse[4] + n[2] * inverse[8], n[0] * inverse[1] + n[1] * inverse[5] + n[2] * inverse[9], n[0] * inverse[2] + n[1] * inverse[6] + n[2] * inverse[10]] : n;
            const l = Math.hypot(...w) || 1, turn = w[0] * d[0] + w[1] * d[1] + w[2] * d[2] > 0 ? -1 : 1;
            found = { distance: best, normal: new THREE.Vector3((turn * w[0]) / l, (turn * w[1]) / l, (turn * w[2]) / l) };
        }
        if (found) found.point = new THREE.Vector3(o[0] + d[0] * best, o[1] + d[1] * best, o[2] + d[2] * best);
        return found;
    }

    // The floor under a place (looking down from a little above it).
    floor(x, y, z, above = 1.5, most = 200) { return this.raycast(new THREE.Vector3(x, y, z + above), new THREE.Vector3(0, 0, -1), most); }

    set twoSided(on) { this.material.side = on ? THREE.DoubleSide : THREE.FrontSide; this.material.needsUpdate = true; this.through = on; }

    dispose() {
        for (const p of this.pieces) { p.mesh.geometry.dispose(); p.mesh.dispose?.(); }
        this.material.uniforms.stack.value.dispose();
        this.material.dispose();
    }
}

function localBox(places, stride, scale) {
    const b = [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
    for (let i = 0; i < places.length; i += stride) for (let k = 0; k < 3; k++) { const v = places[i + k] * scale; if (v < b[k]) b[k] = v; if (v > b[3 + k]) b[3 + k] = v; }
    return b;
}
function moved(b, m) {
    const out = [Infinity, Infinity, Infinity, -Infinity, -Infinity, -Infinity];
    for (let c = 0; c < 8; c++) {
        const x = b[c & 1 ? 3 : 0], y = b[c & 2 ? 4 : 1], z = b[c & 4 ? 5 : 2];
        for (let k = 0; k < 3; k++) { const v = m[4 * k] * x + m[4 * k + 1] * y + m[4 * k + 2] * z + m[4 * k + 3]; if (v < out[k]) out[k] = v; if (v > out[3 + k]) out[3 + k] = v; }
    }
    return out;
}
function boxHit(b, o, d, best) {
    let lo = 0, hi = best;
    for (let k = 0; k < 3; k++) {
        if (Math.abs(d[k]) < 1e-12) { if (o[k] < b[k] || o[k] > b[3 + k]) return -1; continue; }
        let a = (b[k] - o[k]) / d[k], z = (b[3 + k] - o[k]) / d[k];
        if (a > z) { const w = a; a = z; z = w; }
        if (a > lo) lo = a;
        if (z < hi) hi = z;
        if (lo > hi) return -1;
    }
    return lo;
}
// The inverse of a 3 x 4 placement, rows first.
function invert(m) {
    const [a, b, c, x, d, e, f, y, g, h, i, z] = m, A = e * i - f * h, B = f * g - d * i, C = d * h - e * g, t = 1 / (a * A + b * B + c * C);
    const r = [A * t, (c * h - b * i) * t, (b * f - c * e) * t, 0, B * t, (a * i - c * g) * t, (c * d - a * f) * t, 0, C * t, (b * g - a * h) * t, (a * e - b * d) * t, 0];
    r[3] = -(r[0] * x + r[1] * y + r[2] * z); r[7] = -(r[4] * x + r[5] * y + r[6] * z); r[11] = -(r[8] * x + r[9] * y + r[10] * z);
    return r;
}
const turned = m => m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]) < 0;
const apply = (m, v, w) => [m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3] * w, m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7] * w, m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11] * w];

// A template's model as one mesh: { geometry, material, box }. The pieces are put in their places and share one texture stack.
export function buildModel(buffer) {
    const data = parseLevel(buffer), { head } = data, pieces = data.statics;
    let n = 0, m = 0;
    for (const s of pieces) { n += s.n; m += s.m; }
    const position = new Float32Array(3 * n), st = new Float32Array(2 * n), uvt = new Float32Array(4 * n), tint = new Uint8Array(4 * n), index = new Uint32Array(m);
    let v = 0, i = 0;
    for (const s of pieces) {
        const [layer, r, g, b] = head.materials[s.material] ?? [-1, 128, 126, 122], t = s.instances;
        for (let k = 0; k < s.n; k++) {
            const a = 8 * k, x = s.vertices[a] / 32767, y = s.vertices[a + 1] / 32767, z = s.vertices[a + 2] / 32767, o = v + k;
            for (let row = 0; row < 3; row++) position[3 * o + row] = t[4 * row] * x + t[4 * row + 1] * y + t[4 * row + 2] * z + t[4 * row + 3];
            st[2 * o] = s.vertices[a + 4] / 32767; st[2 * o + 1] = s.vertices[a + 5] / 32767;
            uvt.set([t[12], t[13], t[14], s.uvs ? layer : -1], 4 * o); tint.set([r, g, b, 255], 4 * o);
        }
        for (let k = 0; k < s.m; k++) index[i + k] = s.index[k] + v;
        v += s.n; i += s.m;
    }
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute("position", new THREE.BufferAttribute(position, 3));
    geometry.setAttribute("st", new THREE.BufferAttribute(st, 2));
    geometry.setAttribute("uvt", new THREE.BufferAttribute(uvt, 4));
    geometry.setAttribute("tint", new THREE.BufferAttribute(tint, 4, true));
    geometry.setIndex(new THREE.BufferAttribute(index, 1));
    geometry.computeBoundingBox();
    geometry.computeBoundingSphere();
    return { geometry, material: levelMaterial(data.pictures, head.texels, head.layers, { side: THREE.DoubleSide }), box: geometry.boundingBox.clone() };
}
