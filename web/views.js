// MeshKiln - several views of one thing in one picture: found, told apart and named. SPDX-License-Identifier: MIT
// Works on pictures whose edge has one colour, as drawn sheets have. Anything else is taken as one picture.
// Sides are as seen from the front: "right" is the side of the thing that is on the right of its front view.
(function () {
  "use strict";
  const canvas = (w, h) => { const c = document.createElement("canvas"); c.width = Math.max(1, Math.round(w)); c.height = Math.max(1, Math.round(h)); return c; };
  const pixels = c => c.getContext("2d", { willReadFrequently: true }).getImageData(0, 0, c.width, c.height);

  // Makes a mask larger (on) or smaller by r pixels, first along rows, then along columns.
  function spread(m, W, H, r, on) {
    const line = (src, n, step, count, next) => {
      const out = new Uint8Array(src.length);
      for (let k = 0; k < count; ++k) for (let i = 0, p = k * next; i < n; ++i, p += step) {
        let v = on ? 0 : 1;
        for (let d = -r; d <= r; ++d) { const q = i + d, a = q < 0 || q >= n ? 0 : src[p + d * step]; if (on ? a : !a) { v = on ? 1 : 0; break; } }
        out[p] = v;
      }
      return out;
    };
    return line(line(m, W, 1, H, W), H, W, W, 1);
  }

  // What is not background: far from the colour of the edge, thin lines and specks gone, holes filled. Null if the edge is not one colour.
  function mask(d, W, H) {
    const edge = [[], [], []], at = [];
    for (let x = 0; x < W; ++x) at.push(x, (H - 1) * W + x);
    for (let y = 0; y < H; ++y) at.push(y * W, y * W + W - 1);
    for (const p of at) for (let c = 0; c < 3; ++c) edge[c].push(d[p * 4 + c]);
    const bg = edge.map(e => [...e].sort((a, b) => a - b)[e.length >> 1]);
    const far = p => Math.max(Math.abs(d[p * 4] - bg[0]), Math.abs(d[p * 4 + 1] - bg[1]), Math.abs(d[p * 4 + 2] - bg[2]));
    if (at.filter(p => far(p) > 38).length > 0.1 * at.length) return null;
    let m = new Uint8Array(W * H);
    for (let p = 0; p < W * H; ++p) m[p] = far(p) > 38 ? 1 : 0;
    m = spread(spread(m, W, H, 1, false), W, H, 1, true);
    m = spread(spread(m, W, H, 2, true), W, H, 2, false);
    const out = new Uint8Array(W * H), todo = at.filter(p => !m[p]);
    for (const p of todo) out[p] = 1;
    while (todo.length) {
      const p = todo.pop(), x = p % W;
      for (const q of [x ? p - 1 : -1, x < W - 1 ? p + 1 : -1, p - W, p + W]) if (q >= 0 && q < W * H && !m[q] && !out[q]) { out[q] = 1; todo.push(q); }
    }
    for (let p = 0; p < W * H; ++p) m[p] = out[p] ? 0 : 1;
    return m;
  }

  function things(m, W, H) {
    const id = new Int32Array(W * H), all = [];
    for (let s = 0; s < W * H; ++s) if (m[s] && !id[s]) {
      const t = { n: all.length + 1, area: 0, x0: W, y0: H, x1: 0, y1: 0 }, todo = [s];
      id[s] = t.n;
      while (todo.length) {
        const p = todo.pop(), x = p % W, y = (p - x) / W;
        ++t.area; t.x0 = Math.min(t.x0, x); t.x1 = Math.max(t.x1, x + 1); t.y0 = Math.min(t.y0, y); t.y1 = Math.max(t.y1, y + 1);
        for (let dy = -1; dy <= 1; ++dy) for (let dx = -1; dx <= 1; ++dx) { const X = x + dx, Y = y + dy, q = Y * W + X; if (X >= 0 && Y >= 0 && X < W && Y < H && m[q] && !id[q]) { id[q] = t.n; todo.push(q); } }
      }
      all.push(t);
    }
    return { id, all };
  }

  // How much of each colour there is, in all or between two shares of the width.
  function colours(d, id, W, t, from, to) {
    const h = new Float64Array(64); let n = 0;
    const a = t.x0 + (t.x1 - t.x0) * from, b = t.x0 + (t.x1 - t.x0) * to;
    for (let y = t.y0; y < t.y1; ++y) for (let x = Math.floor(a); x < b; ++x) { const p = y * W + x; if (id[p] === t.n) { ++h[(d[p * 4] >> 6) * 16 + (d[p * 4 + 1] >> 6) * 4 + (d[p * 4 + 2] >> 6)]; ++n; } }
    return h.map(v => v / Math.max(1, n));
  }
  const alike = (a, b) => a.reduce((s, v, i) => s + Math.min(v, b[i]), 0);

  const GW = 24, GH = 36;   // a thing on a small grid: is it there, and in which colour
  function grid(d, id, W, t) {
    const g = [], w = t.x1 - t.x0, h = t.y1 - t.y0;
    for (let j = 0; j < GH; ++j) for (let i = 0; i < GW; ++i) {
      let n = 0, all = 0; const c = [0, 0, 0];
      for (let y = Math.floor(t.y0 + h * j / GH); y < t.y0 + h * (j + 1) / GH; ++y) for (let x = Math.floor(t.x0 + w * i / GW); x < t.x0 + w * (i + 1) / GW; ++x) { const p = y * W + x; ++all; if (id[p] === t.n) { ++n; for (let k = 0; k < 3; ++k) c[k] += d[p * 4 + k]; } }
      g.push(n * 2 > all ? c.map(v => v / n) : null);
    }
    return g;
  }
  const cell = (g, i, j, flip) => g[j * GW + (flip ? GW - 1 - i : i)];
  function overlap(a, b, flip) { let both = 0, any = 0; for (let j = 0; j < GH; ++j) for (let i = 0; i < GW; ++i) { const x = !!cell(a, i, j), y = !!cell(b, i, j, flip); both += x && y; any += x || y; } return both / Math.max(1, any); }
  function differ(a, b, flip) { let s = 0, n = 0; for (let j = 0; j < GH; ++j) for (let i = 0; i < GW; ++i) { const x = cell(a, i, j), y = cell(b, i, j, flip); if (x && y) { s += Math.abs(x[0] - y[0]) + Math.abs(x[1] - y[1]) + Math.abs(x[2] - y[2]); ++n; } } return s / Math.max(1, n); }

  // The views in a picture (a canvas or bitmap): [{side, flip, picture: canvas}], front first; or null when it is one picture.
  function find(pic) {
    const k = Math.min(1, 800 / Math.max(pic.width, pic.height)), small = canvas(pic.width * k, pic.height * k), W = small.width, H = small.height, g = small.getContext("2d", { willReadFrequently: true });
    g.fillStyle = "#fff"; g.fillRect(0, 0, W, H); g.drawImage(pic, 0, 0, W, H);
    const d = pixels(small).data, m = mask(d, W, H);
    if (!m) return null;
    const { id, all } = things(m, W, H), most = Math.max(0, ...all.map(t => t.area)), big = all.filter(t => t.area > 0.25 * most), tall = Math.max(0, ...big.map(t => t.y1 - t.y0));
    if (big.length < 2 || big.length > 6 || most < 0.01 * W * H || big.some(t => t.y1 - t.y0 < 0.72 * tall)) return null;
    // Read like a page: rows from the top, each from the left.
    big.sort((a, b) => Math.abs((a.y0 + a.y1) - (b.y0 + b.y1)) > tall ? a.y0 - b.y0 : a.x0 - b.x0);
    const front = big[0], whole = big.map(t => colours(d, id, W, t, 0, 1));
    if (whole.some(c => alike(c, whole[0]) < 0.5)) return null;   // not the same thing
    const maps = big.map(t => grid(d, id, W, t)), wide = t => (t.x1 - t.x0) / (t.y1 - t.y0), rest = big.map((t, i) => i).slice(1), sides = { 0: "front" };
    // The back has the outline of the front, mirrored.
    const back = i => overlap(maps[0], maps[i], true) - Math.abs(Math.log(wide(big[i]) / wide(front)));
    let best = rest.reduce((a, i) => back(i) > back(a) ? i : a, rest[0]);
    if (rest.length === 1 && back(best) < 0.6) best = -1;
    if (best > 0) sides[best] = "back";
    // A side shows most of what is on its half of the front. Alike on both halves: the first one is the right, as sheets are drawn.
    const left = colours(d, id, W, front, 0, 0.5), right = colours(d, id, W, front, 0.5, 1), lean = i => alike(whole[i], right) - alike(whole[i], left), flank = rest.filter(i => i !== best).slice(0, 2);
    if (flank.length === 2) { const swap = lean(flank[1]) - lean(flank[0]) > 0.06; sides[flank[swap ? 1 : 0]] = "right"; sides[flank[swap ? 0 : 1]] = "left"; }
    else if (flank.length) sides[flank[0]] = lean(flank[0]) < -0.03 ? "left" : "right";
    const about = [];
    const views = big.map((t, i) => {
      const pad = Math.round(0.02 * tall), x0 = Math.max(0, t.x0 - pad), y0 = Math.max(0, t.y0 - pad), w = Math.min(W, t.x1 + pad) - x0, h = Math.min(H, t.y1 + pad) - y0, c = canvas(w / k, h / k), cut = canvas(w, h), cg = cut.getContext("2d"), a = cg.createImageData(w, h), q = c.getContext("2d");
      for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) a.data[(y * w + x) * 4 + 3] = near(id, W, H, x0 + x, y0 + y, t.n) ? 255 : 0;
      cg.putImageData(a, 0, 0);
      q.imageSmoothingEnabled = true; q.drawImage(cut, 0, 0, c.width, c.height); q.globalCompositeOperation = "source-in"; q.drawImage(pic, -x0 / k, -y0 / k, pic.width, pic.height);
      q.globalCompositeOperation = "destination-over"; q.fillStyle = "#fff"; q.fillRect(0, 0, c.width, c.height);
      // Seen from behind, what was on the left is on the right. Drawn sheets get this wrong; the colours tell.
      const v = { side: sides[i] || "", flip: false, picture: c };
      if (sides[i] === "back") { const same = differ(maps[0], maps[i], false), turned = differ(maps[0], maps[i], true); v.flip = same < 0.85 * turned; about.push({ same, turned }); }
      return v;
    });
    find.about = { sides, back: rest.map(back), lean: rest.map(lean), alike: whole.map(c => alike(c, whole[0])), about };
    return views;
  }
  function near(id, W, H, x, y, n) { for (let dy = -1; dy <= 1; ++dy) for (let dx = -1; dx <= 1; ++dx) { const X = x + dx, Y = y + dy; if (X >= 0 && Y >= 0 && X < W && Y < H && id[Y * W + X] === n) return true; } return false; }

  // One view, turned over if need be.
  function turned(v) { if (!v.flip) return v.picture; const c = canvas(v.picture.width, v.picture.height), g = c.getContext("2d"); g.translate(c.width, 0); g.scale(-1, 1); g.drawImage(v.picture, 0, 0); return c; }

  // The views in equal cells on white, all as tall: {canvas, sides, cols}. The server cuts what is drawn from it along the same cells.
  function sheet(views) {
    const use = views.filter(v => v.side).map(v => ({ side: v.side, c: turned(v) })), a = Math.max(...use.map(u => u.c.width / u.c.height)) / 0.94 * 0.92, row = use.length * a, cols = use.length === 4 && row > 2.6 ? 2 : use.length, rows = Math.ceil(use.length / cols);
    const r = cols * a / rows, H = Math.sqrt(2.2e6 / r) / rows, W = H * a, o = canvas(Math.round(W) * cols, Math.round(H) * rows), g = o.getContext("2d");
    g.fillStyle = "#fff"; g.fillRect(0, 0, o.width, o.height); g.imageSmoothingQuality = "high";
    use.forEach((u, i) => { const h = 0.92 * H, w = h * u.c.width / u.c.height; g.drawImage(u.c, (i % cols + 0.5) * Math.round(W) - w / 2, (Math.floor(i / cols) + 0.5) * Math.round(H) - h / 2, w, h); });
    return { canvas: o, sides: use.map(u => u.side), cols };
  }
  window.Views = { find, sheet, turned };
})();
