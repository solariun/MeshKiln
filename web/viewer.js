// MeshKiln - a WebGL viewer for STL and the engine's GLB. Millimetres, Z up, front toward -Y.
// No library and no network. SPDX-License-Identifier: MIT
(function () {
  "use strict";
  const VS = `attribute vec3 p, n; attribute vec2 t; attribute vec3 b; uniform mat4 m; uniform mat3 r; uniform vec3 off; varying vec3 vn, wn, vb; varying vec2 vt;
    void main() { gl_Position = m * vec4(p + off, 1.0); vn = r * n; wn = n; vt = t; vb = b; }`;
  const FS = `#extension GL_OES_standard_derivatives : enable
    precision highp float; varying vec3 vn, wn, vb; varying vec2 vt; uniform vec3 clay, mark, wire; uniform sampler2D tex; uniform int mode;
    void main() {
      vec3 n = normalize(vn); if (!gl_FrontFacing) n = -n;
      vec3 c = mode == 3 ? pow(texture2D(tex, vt).rgb, vec3(2.2)) : clay;
      if (mode == 2) c = mix(c, mark, smoothstep(0.707, 0.74, -normalize(wn).z));
      float k = max(dot(n, normalize(vec3(-0.45, 0.65, 0.62))), 0.0), f = max(dot(n, normalize(vec3(0.8, -0.1, 0.5))), 0.0), up = 0.5 + 0.5 * n.y;
      float rim = pow(1.0 - max(n.z, 0.0), 3.0);
      vec3 o = c * (0.10 + 0.14 * up + 0.86 * k + 0.20 * f) + 0.07 * rim + 0.10 * pow(max(dot(n, normalize(vec3(-0.25, 0.35, 0.9))), 0.0), 40.0);
      if (mode == 1) { vec3 d = fwidth(vb), a = smoothstep(d * 0.4, d * 1.4, vb); o = mix(wire, o, min(min(a.x, a.y), a.z)); }
      gl_FragColor = vec4(pow(o, vec3(1.0 / 2.2)), 1.0);
    }`;
  const LVS = "attribute vec3 p; uniform mat4 m; void main() { gl_Position = m * vec4(p, 1.0); }";
  const LFS = "precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }";

  const mul = (a, b) => { const o = new Float32Array(16); for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) for (let k = 0; k < 4; k++) o[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k]; return o; };

  // One colour for each piece of a cut model, the same here and in the list under it.
  const PIECES = ["#a9adb5", "#e0503f", "#3f86e0", "#45b26b", "#e9b13c", "#9a62d8", "#38b8b8", "#ee7fb0", "#a8743e", "#93c13e", "#5b62d6", "#f08a3c", "#6fc7ee", "#b5476f", "#5d8a6a", "#d8cf7a"];
  const rgb = c => [1, 3, 5].map(i => Math.pow(parseInt(c.substr(i, 2), 16) / 255, 2.2));

  function readStl(buf, pieces) {
    const d = new DataView(buf), n = buf.byteLength >= 84 ? d.getUint32(80, true) : 0;
    if (buf.byteLength === 84 + n * 50) {
      const pos = new Float32Array(n * 9), src = new Uint8Array(buf), dst = new Uint8Array(pos.buffer);
      for (let i = 0; i < n; i++) dst.set(src.subarray(96 + i * 50, 132 + i * 50), i * 36);
      if (!pieces) return { pos };
      const groups = [];   // the attribute of a face is the number of its piece; the faces of one follow each other
      for (let i = 0; i < n; i++) { const k = d.getUint16(132 + i * 50, true), g = groups[groups.length - 1]; if (g && g.n === k) g.count += 3; else groups.push({ n: k, first: i * 3, count: 3 }); }
      return { pos, groups };
    }
    const text = new TextDecoder().decode(buf), out = [], re = /vertex\s+(\S+)\s+(\S+)\s+(\S+)/g;
    for (let m; (m = re.exec(text));) out.push(+m[1], +m[2], +m[3]);
    if (!out.length || out.length % 9) throw new Error("This STL could not be read.");
    return { pos: new Float32Array(out) };
  }

  async function readGlb(buf) {
    const d = new DataView(buf), jl = d.getUint32(12, true), doc = JSON.parse(new TextDecoder().decode(new Uint8Array(buf, 20, jl))), base = 28 + jl;
    const view = (i, T, w) => { const a = doc.accessors[i], b = doc.bufferViews[a.bufferView], at = base + (b.byteOffset || 0) + (a.byteOffset || 0); return new T(buf.slice(at, at + a.count * w * T.BYTES_PER_ELEMENT)); };
    const pr = doc.meshes[0].primitives[0], p = view(pr.attributes.POSITION, Float32Array, 3), ix = view(pr.indices, doc.accessors[pr.indices].componentType === 5123 ? Uint16Array : Uint32Array, 1);
    const uv = pr.attributes.TEXCOORD_0 === undefined ? null : view(pr.attributes.TEXCOORD_0, Float32Array, 2);
    const pos = new Float32Array(ix.length * 3), tex = uv && new Float32Array(ix.length * 2);
    ix.forEach((v, i) => { pos[i * 3] = p[v * 3]; pos[i * 3 + 1] = -p[v * 3 + 2]; pos[i * 3 + 2] = p[v * 3 + 1]; if (uv) { tex[i * 2] = uv[v * 2]; tex[i * 2 + 1] = uv[v * 2 + 1]; } });
    let image = null;
    const mat = doc.materials && doc.materials[pr.material || 0], t = mat && mat.pbrMetallicRoughness && mat.pbrMetallicRoughness.baseColorTexture;
    if (t && uv) { const im = doc.images[doc.textures[t.index].source], b = doc.bufferViews[im.bufferView]; image = await createImageBitmap(new Blob([new Uint8Array(buf, base + (b.byteOffset || 0), b.byteLength)], { type: im.mimeType })); }
    return { pos, tex, image };
  }

  // Smooth shading: corners at the same place share a normal, unless the crease is sharp.
  function normals(pos) {
    const nv = pos.length / 3, size = 1 << Math.ceil(Math.log2(nv * 1.5 + 8)), table = new Int32Array(size).fill(-1), id = new Int32Array(nv), bits = new Int32Array(pos.buffer, pos.byteOffset, pos.length);
    const face = new Float32Array(nv), sum = new Float32Array(nv * 3), out = new Float32Array(nv * 3);
    for (let i = 0; i < nv; i++) {
      let h = (Math.imul(bits[i * 3], 73856093) ^ Math.imul(bits[i * 3 + 1], 19349663) ^ Math.imul(bits[i * 3 + 2], 83492791)); h = (h ^ (h >>> 15)) & (size - 1);
      for (;;) { const j = table[h]; if (j < 0) { table[h] = i; id[i] = i; break; } if (pos[j * 3] === pos[i * 3] && pos[j * 3 + 1] === pos[i * 3 + 1] && pos[j * 3 + 2] === pos[i * 3 + 2]) { id[i] = j; break; } h = (h + 1) & (size - 1); }
    }
    for (let i = 0; i < nv; i += 3) {
      const a = i * 3, ux = pos[a + 3] - pos[a], uy = pos[a + 4] - pos[a + 1], uz = pos[a + 5] - pos[a + 2], vx = pos[a + 6] - pos[a], vy = pos[a + 7] - pos[a + 1], vz = pos[a + 8] - pos[a + 2];
      const x = uy * vz - uz * vy, y = uz * vx - ux * vz, z = ux * vy - uy * vx;
      face[i] = x; face[i + 1] = y; face[i + 2] = z;
      for (let k = 0; k < 3; k++) { const j = id[i + k] * 3; sum[j] += x; sum[j + 1] += y; sum[j + 2] += z; }
    }
    for (let i = 0; i < nv; i++) {
      const f = i - i % 3, j = id[i] * 3; let x = sum[j], y = sum[j + 1], z = sum[j + 2];
      const l = Math.hypot(x, y, z) || 1, fl = Math.hypot(face[f], face[f + 1], face[f + 2]) || 1;
      if ((x * face[f] + y * face[f + 1] + z * face[f + 2]) / (l * fl) < 0.5) { x = face[f] / fl; y = face[f + 1] / fl; z = face[f + 2] / fl; } else { x /= l; y /= l; z /= l; }
      out[i * 3] = x; out[i * 3 + 1] = y; out[i * 3 + 2] = z;
    }
    return out;
  }

  // Where a print would need support: a straight line down from each steep underside to the bed, or to the part
  // of the model it lands on. One line for each square of a grid, through the lowest underside in it, so that
  // a tip narrower than the grid is found too. Only for looking at; nothing of it is in the STL.
  function supports(pos, size) {
    const step = Math.max(2, Math.hypot(...size) / 40), nx = Math.ceil(size[0] / step) + 1, ny = Math.ceil(size[1] / step) + 1, x0 = -nx * step / 2, y0 = -ny * step / 2;
    const low = new Float32Array(nx * ny).fill(1e9), sx = new Float32Array(nx * ny), sy = new Float32Array(nx * ny), hits = new Map(), out = [];
    const cell = (v, o, n) => Math.max(0, Math.min(n - 1, Math.floor((v - o) / step)));
    const steep = i => { const ux = pos[i + 3] - pos[i], uy = pos[i + 4] - pos[i + 1], uz = pos[i + 5] - pos[i + 2], vx = pos[i + 6] - pos[i], vy = pos[i + 7] - pos[i + 1], vz = pos[i + 8] - pos[i + 2], a = uy * vz - uz * vy, b = uz * vx - ux * vz, c = ux * vy - uy * vx; return -c > 0.72 * Math.hypot(a, b, c); };
    for (let i = 0; i < pos.length; i += 9) {
      const z = (pos[i + 2] + pos[i + 5] + pos[i + 8]) / 3;
      if (z < 0.4 || !steep(i)) continue;
      const x = (pos[i] + pos[i + 3] + pos[i + 6]) / 3, y = (pos[i + 1] + pos[i + 4] + pos[i + 7]) / 3, k = cell(y, y0, ny) * nx + cell(x, x0, nx);
      if (z < low[k]) { low[k] = z; sx[k] = x; sy[k] = y; }
    }
    for (let i = 0; i < pos.length; i += 9) {
      const ax = pos[i], ay = pos[i + 1], bx = pos[i + 3], by = pos[i + 4], cx = pos[i + 6], cy = pos[i + 7], area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
      if (!area) continue;
      const X = cell(Math.max(ax, bx, cx), x0, nx), Y = cell(Math.max(ay, by, cy), y0, ny);
      for (let y = cell(Math.min(ay, by, cy), y0, ny); y <= Y; y++) for (let x = cell(Math.min(ax, bx, cx), x0, nx); x <= X; x++) {
        const k = y * nx + x, px = sx[k], py = sy[k];
        if (low[k] > 1e8) continue;
        const u = ((bx - px) * (cy - py) - (cx - px) * (by - py)) / area, v = ((cx - px) * (ay - py) - (ax - px) * (cy - py)) / area;
        if (u < 0 || v < 0 || u + v > 1) continue;
        if (!hits.has(k)) hits.set(k, []);
        hits.get(k).push([u * pos[i + 2] + v * pos[i + 5] + (1 - u - v) * pos[i + 8], area > 0, area < 0 && steep(i)]);
      }
    }
    for (const [k, h] of hits) {
      h.sort((a, b) => a[0] - b[0]);
      h.forEach((t, i) => {
        if (!t[2]) return;
        const under = h.slice(0, i).reverse().find(q => q[1]), to = under ? under[0] : 0;
        if (t[0] - to > 1) out.push({ x: sx[k], y: sy[k], from: t[0], to, own: !!under });
      });
    }
    return { list: out, step };
  }
  // Six-sided arrows, down from each underside.
  function arrows(list, step) {
    const p = [], n = [], ring = [0, 1, 2, 3, 4, 5, 6].map(i => [Math.cos(i * Math.PI / 3), Math.sin(i * Math.PI / 3)]);
    for (const a of list) {
      const head = Math.min((a.from - a.to) * 0.5, step * 0.95), r = step * 0.13, w = Math.min(step * 0.36, head * 0.6), z = a.to + head;
      const at = (c, k, h) => [a.x + c[0] * k, a.y + c[1] * k, h], put = (v, m) => { p.push(...v); n.push(...m); };
      for (let i = 0; i < 6; i++) {
        const c = ring[i], d = ring[i + 1], m = [(c[0] + d[0]) / 1.732, (c[1] + d[1]) / 1.732, 0], down = [0, 0, 1], tip = [a.x, a.y, a.to], s = [m[0] * 0.94, m[1] * 0.94, -0.34];
        for (const v of [at(c, r, z), at(d, r, z), at(d, r, a.from), at(c, r, z), at(d, r, a.from), at(c, r, a.from)]) put(v, m);
        for (const v of [at(c, w, z), at(d, w, z), [a.x, a.y, z]]) put(v, down);
        for (const v of [tip, at(d, w, z), at(c, w, z)]) put(v, s);
      }
    }
    return { p: new Float32Array(p), n: new Float32Array(n), count: p.length / 3 };
  }

  class Viewer {
    constructor(box) {
      this.canvas = document.createElement("canvas");
      this.canvas.tabIndex = 0;
      this.canvas.setAttribute("role", "img");
      box.prepend(this.canvas);
      const gl = this.gl = this.canvas.getContext("webgl", { antialias: true });
      if (!gl) throw new Error("This browser has WebGL turned off, so models cannot be shown. Downloads still work.");
      gl.getExtension("OES_standard_derivatives");
      this.main = this.program(VS, FS, ["p", "n", "t", "b"], ["m", "r", "off", "clay", "mark", "wire", "tex", "mode"]);
      this.flat = this.program(LVS, LFS, ["p"], ["m", "c"]);
      this.mode = 0; this.bed = [256, 256, 256]; this.size = [0, 0, 0]; this.count = 0; this.grid = null; this.colors = {};
      this.look("home");
      this.input();
      new ResizeObserver(() => this.draw()).observe(box);
    }
    program(vs, fs, attrs, unis) {
      const gl = this.gl, p = gl.createProgram();
      for (const [t, s] of [[gl.VERTEX_SHADER, vs], [gl.FRAGMENT_SHADER, fs]]) { const h = gl.createShader(t); gl.shaderSource(h, s); gl.compileShader(h); if (!gl.getShaderParameter(h, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(h)); gl.attachShader(p, h); }
      attrs.forEach((a, i) => gl.bindAttribLocation(p, i, a));
      gl.linkProgram(p);
      return { p, u: Object.fromEntries(unis.map(u => [u, gl.getUniformLocation(p, u)])) };
    }
    buffer(data) { const gl = this.gl, b = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW); return b; }
    // mesh from readStl/readGlb; height scales a GLB to its printed size; up is what is straight up for a GLB that leans
    show(mesh, size, keep, up) {
      const gl = this.gl, pos = mesh.pos, lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9];
      const s = up ? Math.hypot(up[0], up[1]) : 0;
      if (s > 1e-6) {   // the same turn as the server's `upright`
        const c = up[2], kx = up[1] / s, ky = -up[0] / s;
        for (let i = 0; i < pos.length; i += 3) {
          const x = pos[i], y = pos[i + 1], z = pos[i + 2], along = (kx * x + ky * y) * (1 - c);
          pos[i] = x * c + ky * z * s + kx * along; pos[i + 1] = y * c - kx * z * s + ky * along; pos[i + 2] = z * c + (kx * y - ky * x) * s;
        }
      }
      const range = () => { lo.fill(1e9); hi.fill(-1e9); for (let i = 0; i < pos.length; i++) { const c = i % 3; if (pos[i] < lo[c]) lo[c] = pos[i]; if (pos[i] > hi[c]) hi[c] = pos[i]; } };
      range();
      const k = size ? size[2] / (hi[2] - lo[2]) : 1, off = [(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2]];
      for (let i = 0; i < pos.length; i++) pos[i] = (pos[i] - off[i % 3]) * k;
      range();
      const had = this.count;
      this.clear();
      const bary = new Uint8Array(pos.length);
      for (let i = 0; i < bary.length; i += 9) bary[i] = bary[i + 4] = bary[i + 8] = 255;
      this.count = pos.length / 3; this.groups = mesh.groups || null; this.apart = 0; this.only = 0;
      this.pos = mesh.groups ? null : pos;
      this.buf = { p: this.buffer(pos), n: this.buffer(normals(pos)), b: this.buffer(bary), t: mesh.tex ? this.buffer(mesh.tex) : null };
      if (mesh.image) {
        this.tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, this.tex);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, mesh.image);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      }
      this.size = hi.map((h, i) => h - lo[i]);
      this.makeGrid();
      if (keep && had) this.draw(); else this.look("home");
    }
    clear() { const gl = this.gl; if (this.buf) Object.values(this.buf).forEach(b => b && gl.deleteBuffer(b)); if (this.tex) gl.deleteTexture(this.tex); this.buf = this.tex = null; this.count = 0; this.pos = null; if (this.props) { for (const a of this.props.sets) { gl.deleteBuffer(a.p); gl.deleteBuffer(a.n); } this.props = null; } this.draw(); }
    // The virtual supports, made when they are first asked for: how many lines go to the bed and how many to the model.
    prop() {
      if (this.props || !this.pos) return this.props;
      const { list, step } = supports(this.pos, this.size), kinds = [list.filter(a => !a.own), list.filter(a => a.own)];
      this.props = { bed: kinds[0].length, own: kinds[1].length, sets: kinds.map(l => { const a = arrows(l, step); return { p: this.buffer(a.p), n: this.buffer(a.n), count: a.count }; }) };
      return this.props;
    }
    makeGrid() {
      const [x, y] = this.bed.map(v => v / 2), v = [];
      for (let a = 0; a <= x; a += 10) for (const s of [a, -a]) v.push(s, -y, 0, s, y, 0);
      for (let a = 0; a <= y; a += 10) for (const s of [a, -a]) v.push(-x, s, 0, x, s, 0);
      this.gridCount = v.length / 3;
      v.push(-x, -y, 0, x, -y, 0, x, y, 0, -x, y, 0);
      if (this.grid) this.gl.deleteBuffer(this.grid);
      this.grid = this.buffer(new Float32Array(v));
    }
    look(name) {
      const s = this.size, r = Math.hypot(...s) / 2 || 60;
      [this.yaw, this.pitch] = { home: [-0.5, 0.24], front: [0, 0], back: [Math.PI, 0], left: [Math.PI / 2, 0], right: [-Math.PI / 2, 0], top: [0, Math.PI / 2 - 0.001], under: [0, -Math.PI / 2 + 0.001] }[name];
      this.at = [0, 0, s[2] / 2]; this.dist = r * 3.4; this.draw();
    }
    draw() {
      if (this.pending) return;
      this.pending = requestAnimationFrame(() => { this.pending = 0; this.paint(); });
    }
    paint() {
      const gl = this.gl, c = this.canvas, dpr = Math.min(devicePixelRatio || 1, 2), w = Math.round(c.clientWidth * dpr), h = Math.round(c.clientHeight * dpr);
      if (!w || !h) return;
      if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
      gl.viewport(0, 0, w, h); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST);
      if (!this.count) return;
      const cy = Math.cos(this.yaw), sy = Math.sin(this.yaw), cp = Math.cos(this.pitch), sp = Math.sin(this.pitch);
      const x = [cy, sy, 0], z = [sy * cp, -cy * cp, sp], y = [z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]];
      this.axes = { x, y };
      const back = this.dist * (1 + 1.5 * (this.apart || 0));   // further away as the pieces come apart
      const eye = this.at.map((v, i) => v + z[i] * back), dot = a => -(a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]);
      const view = new Float32Array([x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, dot(x), dot(y), dot(z), 1]);
      const span = Math.hypot(...this.size) + Math.hypot(this.bed[0], this.bed[1]), near = Math.max(back / 200, back - span), far = back + span, f = 1 / Math.tan(0.31) / Math.max(1, h / w), a = w / h;
      const proj = new Float32Array([f / a, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0]), m = mul(proj, view);
      const bind = (i, b, n, type, norm) => { if (!b) { gl.disableVertexAttribArray(i); gl.vertexAttrib3f(i, 0, 0, 0); return; } gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, n, type || gl.FLOAT, !!norm, 0, 0); };
      const g = this.main, col = this.colors;
      gl.useProgram(g.p); gl.uniformMatrix4fv(g.u.m, false, m); gl.uniformMatrix3fv(g.u.r, false, new Float32Array([x[0], y[0], z[0], x[1], y[1], z[1], x[2], y[2], z[2]]));
      gl.uniform3fv(g.u.clay, col.clay || [.62, .59, .56]); gl.uniform3fv(g.u.mark, col.mark || [.92, .03, .03]); gl.uniform3fv(g.u.wire, col.wire || [.05, .05, .06]); gl.uniform1i(g.u.mode, this.mode === 3 && !this.tex ? 0 : this.mode);
      if (this.tex) { gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, this.tex); gl.uniform1i(g.u.tex, 0); }
      bind(0, this.buf.p, 3); bind(1, this.buf.n, 3); bind(2, this.buf.t, 2); bind(3, this.buf.b, 3, gl.UNSIGNED_BYTE, true);
      const still = [0, 0, 0], reach = Math.max(...this.size) * 0.45 * (this.apart || 0);
      gl.uniform3fv(g.u.off, still);
      if (!this.groups) gl.drawArrays(gl.TRIANGLES, 0, this.count);
      else for (const s of this.groups) {
        // From 1001 on: a loose pin, which hangs halfway between the two pieces it holds.
        const pin = s.n > 1000 ? (this.links || [])[s.n - 1001] || [] : null, of = n => (this.away || {})[n] || still;
        const away = pin ? of(pin[0]).map((v, i) => (v + of(pin[1])[i]) / 2) : of(s.n), dim = this.only && (pin ? !pin.includes(this.only) : this.only !== s.n);
        gl.uniform3fv(g.u.off, away.map(v => v * reach)); gl.uniform3fv(g.u.clay, dim ? [.3, .3, .32] : pin ? [1, 1, 1] : rgb(PIECES[(s.n - 1) % PIECES.length]));
        gl.drawArrays(gl.TRIANGLES, s.first, s.count);
      }
      if (this.mode === 2 && this.prop()) {
        gl.uniform1i(g.u.mode, 0);
        this.props.sets.forEach((a, i) => { if (!a.count) return; bind(0, a.p, 3); bind(1, a.n, 3); bind(2, null); bind(3, null); gl.uniform3fv(g.u.clay, i ? [1, .42, .08] : [.08, .42, .95]); gl.drawArrays(gl.TRIANGLES, 0, a.count); });
      }
      for (let i = 1; i < 4; i++) gl.disableVertexAttribArray(i);
      gl.useProgram(this.flat.p); gl.uniformMatrix4fv(this.flat.u.m, false, m); bind(0, this.grid, 3);
      gl.enable(gl.BLEND); gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA); gl.depthMask(false);
      gl.uniform4fv(this.flat.u.c, [.5, .52, .56, .35]); gl.drawArrays(gl.LINES, 0, this.gridCount);
      gl.uniform4fv(this.flat.u.c, [.5, .52, .56, .1]); gl.drawArrays(gl.TRIANGLE_FAN, this.gridCount, 4);
      gl.depthMask(true); gl.disable(gl.BLEND);
    }
    turn(dx, dy) { this.yaw -= dx * 0.008; this.pitch = Math.max(-1.57, Math.min(1.57, this.pitch + dy * 0.008)); this.draw(); }
    pan(dx, dy) { const k = this.dist * 0.64 / this.canvas.clientHeight, { x, y } = this.axes || { x: [1, 0, 0], y: [0, 0, 1] }; this.at = this.at.map((v, i) => v - x[i] * dx * k + y[i] * dy * k); this.draw(); }
    zoom(f) { const r = Math.hypot(...this.size) || 60; this.dist = Math.max(r * 0.15, Math.min(r * 12, this.dist * f)); this.draw(); }
    input() {
      const c = this.canvas, down = new Map(); let gap = 0;
      c.addEventListener("pointerdown", e => { c.setPointerCapture(e.pointerId); down.set(e.pointerId, [e.clientX, e.clientY]); gap = 0; });
      c.addEventListener("pointermove", e => {
        const was = down.get(e.pointerId); if (!was) return;
        const dx = e.clientX - was[0], dy = e.clientY - was[1]; down.set(e.pointerId, [e.clientX, e.clientY]);
        if (down.size === 2) { const [a, b] = [...down.values()], d = Math.hypot(a[0] - b[0], a[1] - b[1]); if (gap) this.zoom(gap / d); gap = d; this.pan(dx / 2, dy / 2); }
        else if (e.shiftKey || e.buttons === 2 || e.buttons === 4) this.pan(dx, dy); else this.turn(dx, dy);
      });
      for (const t of ["pointerup", "pointercancel"]) c.addEventListener(t, e => { down.delete(e.pointerId); gap = 0; });
      c.addEventListener("contextmenu", e => e.preventDefault());
      c.addEventListener("wheel", e => { e.preventDefault(); this.zoom(Math.exp(Math.max(-60, Math.min(60, e.deltaY)) * 0.004)); }, { passive: false });
      c.addEventListener("dblclick", () => this.look("home"));
      c.addEventListener("keydown", e => { const k = { ArrowLeft: [-20, 0], ArrowRight: [20, 0], ArrowUp: [0, -20], ArrowDown: [0, 20] }[e.key]; if (k) this.turn(...k); else if (e.key === "+" || e.key === "=") this.zoom(.85); else if (e.key === "-") this.zoom(1.18); else return; e.preventDefault(); });
    }
  }
  window.MeshView = { supports, Viewer, PIECES, readStl, readGlb };
})();
