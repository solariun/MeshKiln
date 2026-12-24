// MeshKiln - a WebGL viewer for STL and the engine's GLB. Millimetres, Z up, front toward -Y.
// No library and no network. SPDX-License-Identifier: MIT
(function () {
  "use strict";
  const VS = `attribute vec3 p, n; attribute vec2 t; attribute vec3 b; uniform mat4 m; uniform mat3 r; varying vec3 vn, wn, vb; varying vec2 vt;
    void main() { gl_Position = m * vec4(p, 1.0); vn = r * n; wn = n; vt = t; vb = b; }`;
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

  function readStl(buf) {
    const d = new DataView(buf), n = buf.byteLength >= 84 ? d.getUint32(80, true) : 0;
    if (buf.byteLength === 84 + n * 50) {
      const pos = new Float32Array(n * 9), src = new Uint8Array(buf), dst = new Uint8Array(pos.buffer);
      for (let i = 0; i < n; i++) dst.set(src.subarray(96 + i * 50, 132 + i * 50), i * 36);
      return { pos };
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

  class Viewer {
    constructor(box) {
      this.canvas = document.createElement("canvas");
      this.canvas.tabIndex = 0;
      this.canvas.setAttribute("role", "img");
      box.prepend(this.canvas);
      const gl = this.gl = this.canvas.getContext("webgl", { antialias: true });
      if (!gl) throw new Error("This browser has WebGL turned off, so models cannot be shown. Downloads still work.");
      gl.getExtension("OES_standard_derivatives");
      this.main = this.program(VS, FS, ["p", "n", "t", "b"], ["m", "r", "clay", "mark", "wire", "tex", "mode"]);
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
    // mesh from readStl/readGlb; height scales a GLB to its printed size
    show(mesh, size, keep) {
      const gl = this.gl, pos = mesh.pos, lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9];
      const range = () => { lo.fill(1e9); hi.fill(-1e9); for (let i = 0; i < pos.length; i++) { const c = i % 3; if (pos[i] < lo[c]) lo[c] = pos[i]; if (pos[i] > hi[c]) hi[c] = pos[i]; } };
      range();
      const k = size ? size[2] / (hi[2] - lo[2]) : 1, off = [(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2]];
      for (let i = 0; i < pos.length; i++) pos[i] = (pos[i] - off[i % 3]) * k;
      range();
      this.clear();
      const bary = new Uint8Array(pos.length);
      for (let i = 0; i < bary.length; i += 9) bary[i] = bary[i + 4] = bary[i + 8] = 255;
      this.count = pos.length / 3;
      this.buf = { p: this.buffer(pos), n: this.buffer(normals(pos)), b: this.buffer(bary), t: mesh.tex ? this.buffer(mesh.tex) : null };
      if (mesh.image) {
        this.tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, this.tex);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, mesh.image);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      }
      this.size = hi.map((h, i) => h - lo[i]);
      this.makeGrid();
      if (keep) this.draw(); else this.look("home");
    }
    clear() { const gl = this.gl; if (this.buf) Object.values(this.buf).forEach(b => b && gl.deleteBuffer(b)); if (this.tex) gl.deleteTexture(this.tex); this.buf = this.tex = null; this.count = 0; this.draw(); }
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
      const eye = this.at.map((v, i) => v + z[i] * this.dist), dot = a => -(a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]);
      const view = new Float32Array([x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, dot(x), dot(y), dot(z), 1]);
      const span = Math.hypot(...this.size) + Math.hypot(this.bed[0], this.bed[1]), near = Math.max(this.dist / 200, this.dist - span), far = this.dist + span, f = 1 / Math.tan(0.31) / Math.max(1, h / w), a = w / h;
      const proj = new Float32Array([f / a, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0]), m = mul(proj, view);
      const bind = (i, b, n, type, norm) => { if (!b) { gl.disableVertexAttribArray(i); gl.vertexAttrib3f(i, 0, 0, 0); return; } gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, n, type || gl.FLOAT, !!norm, 0, 0); };
      const g = this.main, col = this.colors;
      gl.useProgram(g.p); gl.uniformMatrix4fv(g.u.m, false, m); gl.uniformMatrix3fv(g.u.r, false, new Float32Array([x[0], y[0], z[0], x[1], y[1], z[1], x[2], y[2], z[2]]));
      gl.uniform3fv(g.u.clay, col.clay || [.62, .59, .56]); gl.uniform3fv(g.u.mark, col.mark || [.9, .18, .06]); gl.uniform3fv(g.u.wire, col.wire || [.05, .05, .06]); gl.uniform1i(g.u.mode, this.mode === 3 && !this.tex ? 0 : this.mode);
      if (this.tex) { gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, this.tex); gl.uniform1i(g.u.tex, 0); }
      bind(0, this.buf.p, 3); bind(1, this.buf.n, 3); bind(2, this.buf.t, 2); bind(3, this.buf.b, 3, gl.UNSIGNED_BYTE, true);
      gl.drawArrays(gl.TRIANGLES, 0, this.count);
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
  window.MeshView = { Viewer, readStl, readGlb };
})();
