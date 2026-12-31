// MeshKiln - the page. SPDX-License-Identifier: MIT
(function () {
  "use strict";
  const { h, control, fault, active } = InixEditor;
  const $ = id => document.getElementById(id);
  const store = { get: k => { try { return localStorage.getItem(k); } catch (e) { return null; } }, set: (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* private window */ } } };
  // A random key kept in this browser says which requests are yours. It is not an account.
  let browser = store.get("mk-browser");
  if (!browser) { browser = [...crypto.getRandomValues(new Uint8Array(16))].map(b => b.toString(16).padStart(2, "0")).join(""); store.set("mk-browser", browser); }
  let password = "";
  try { password = sessionStorage.getItem("mk-password") || ""; } catch (e) { /* none */ }
  const headers = () => ({ "X-Browser": browser, ...(password ? { "X-Password": encodeURI(password) === password ? password : "" } : {}) });

  async function api(method, path, body) {
    let r;
    try { r = await fetch("/api" + path, { method, headers: { ...headers(), ...(body && !(body instanceof FormData) && !(body instanceof Blob) ? { "Content-Type": "application/json" } : {}) }, body: body && !(body instanceof FormData) && !(body instanceof Blob) ? JSON.stringify(body) : body }); }
    catch (e) { throw new Error("The server does not answer."); }
    const j = await r.json().catch(() => ({ error: "The server's answer could not be read." }));
    if (!r.ok) throw new Error(j.error);
    return j;
  }
  let toastTimer;
  function toast(t) { $("toast").textContent = t; $("toast").classList.add("on"); clearTimeout(toastTimer); toastTimer = setTimeout(() => $("toast").classList.remove("on"), 4500); }
  const tell = f => async (...a) => { try { await f(...a); } catch (e) { toast(e.message); } };
  function span(s) { s = Math.max(0, Math.round(s)); if (s < 90) return s + " s"; const m = Math.round(s / 60); return m < 90 ? m + " min" : Math.floor(m / 60) + " h " + (m % 60) + " min"; }
  const nice = n => n.toLocaleString("en", { maximumFractionDigits: n < 10 ? 1 : 0 });
  const gib = b => { const g = b / 2 ** 30; return g >= 9.95 ? String(Math.round(g)) : g.toFixed(1); };
  // Whether a choice fits the graphics chip of this machine, with everything else as it is set now. Pictures and 3D models take
  // turns on the chip: a picture model must fit while it draws, and the 3D models made at the same time beside the picture model that stays.
  let room = null;
  const gb1 = b => String(+(b / 2 ** 30).toFixed(1));
  const has = () => ({ chip: `this machine's graphics chip has ${gb1(room.chip)} GB`, all: `this machine has ${gb1(room.ram)} GB`, mem: x => (room.shared ? x : 0) + room.rest });
  // A picture model has to fit while it draws. One never measured is not turned away on a guess.
  function fitsPicture(painter, precision) {
    if (!room || !room.chip) return { ok: true, why: "" };
    const of = room.painters[painter] || {}, pm = of[precision] || of.standard, w = has();
    if (!pm || !of.measured) return { ok: true, why: "" };
    if (pm.each > room.chip) return { ok: false, why: `Drawing with it takes ${gb1(pm.each)} GB; ${w.chip}.` };
    if (room.ram && w.mem(pm.each) > room.ram) return { ok: false, why: `Drawing with it takes ${gb1(w.mem(pm.each))} GB of memory in all; ${w.all}.` };
    return { ok: true, why: "" };
  }
  // A 3D model has to fit, if need be without the picture model, which then leaves the chip while it is made (`alone`). How many
  // at the same time is the server's to work out, up to the setting (`n`). A kind never measured is let through.
  function fits(o) {
    if (!room || !room.chip) return { ok: true, why: "" };
    const c = { maker: room.maker, grid: room.grid, color: room.color, jobs: room.jobs, ...o }, w = has();
    const pm = (room.painters[room.painter] || {})[room.precision] || { files: 0 };
    // A finer grid never takes less than a coarser one: where its own kind was not measured, the finest one below it that was counts, as the least.
    const tail = (c.maker && c.maker !== "trellis" ? "-" + c.maker : "") + (c.color ? "-color" : ""), exact = room.peaks[c.grid + tail] !== undefined;
    const below = exact ? +c.grid : Math.max(0, ...Object.keys(room.peaks).filter(k => k.slice(String(parseInt(k)).length) === tail && parseInt(k) < +c.grid).map(k => parseInt(k)));
    if (!below) return { ok: true, why: "", unknown: true };
    const peak = room.peaks[below + tail], own = room.rams[below + tail] || 0, more = exact ? "" : "more than ";
    const onChip = (n, kept) => kept + n * peak, ok = (n, kept) => onChip(n, kept) <= room.chip && (!room.ram || w.mem(onChip(n, kept)) + n * own <= room.ram);
    const stays = room.beside ? pm.files : 0, kept = ok(1, stays) ? stays : 0;
    if (!ok(1, 0)) return { ok: false, why: peak > room.chip ? `It takes ${more}${gb1(peak)} GB; ${w.chip}.` : `It takes ${more}${gb1(w.mem(peak) + own)} GB of memory in all; ${w.all}.` };
    if (!exact) return { ok: true, why: "", unknown: true };
    let n = 1; while (n < c.jobs && ok(n + 1, kept)) ++n;
    return { ok: true, why: "", n, alone: stays > 0 && !kept, need: onChip(n, kept) };
  }
  const url = (id, kind, v) => `/api/models/${encodeURIComponent(id)}/${kind}` + (v ? "?v=" + v : "");

  let info = { view: {}, faults: [] }, schema = null, params = {}, queue = null, model = null;

  // --- new model -----------------------------------------------------------------------------
  const SIDES = ["front", "right", "back", "left"], pics = {};
  // One choice for how fine the model is. Each sets the grid of the surface, its triangles and the size of the color image, which stay settings of their own under Advanced.
  const PRESETS = [["1K", { "shape.resolution": "512", "mesh.faces": "100000", "texture.atlas": "1024" }], ["2K", { "shape.resolution": "512", "mesh.faces": "200000", "texture.atlas": "2048" }], ["4K", { "shape.resolution": "1024", "mesh.faces": "500000", "texture.atlas": "4096" }],
    ["8K", { "shape.resolution": "1024", "mesh.faces": "1000000", "texture.atlas": "8192" }], ["16K", { "shape.resolution": "1536", "mesh.faces": "2000000", "texture.atlas": "8192" }]];
  let values = {}, controls = {}, updates = [], many = false, sending = false;
  const get = k => k in values ? values[k] : "";

  // Any picture the browser can open becomes a PNG the right way up, 2048 pixels at most.
  async function toPng(file) {
    let b;
    try { b = await createImageBitmap(file); } catch (e) { throw new Error("This browser cannot open " + file.name + " as a picture."); }
    const k = Math.min(1, 2048 / Math.max(b.width, b.height)), c = h("canvas", { width: Math.round(b.width * k), height: Math.round(b.height * k) });
    c.getContext("2d").drawImage(b, 0, 0, c.width, c.height);
    const blob = await new Promise(r => c.toBlob(r, "image/png"));
    return new File([blob], (file.name || "picture").replace(/\.[^.]*$/, "") + ".png", { type: "image/png" });
  }
  const setPic = tell(async (side, file) => {
    if (pics[side]) URL.revokeObjectURL(pics[side].url);
    delete pics[side];
    if (file) { const f = await toPng(file); pics[side] = { file: f, url: URL.createObjectURL(f) }; if (side === "front" && !$("name").value) $("name").value = f.name.replace(/\.png$/, "").replace(/[_-]+/g, " ").slice(0, 60); if (side === "front") await lookFor(pics.front); }
    drawPics();
  });
  // One picture with several views of the same thing: they are found here, shown, and all used. Sharpest cannot use them.
  async function lookFor(p) {
    try { p.views = Views.find(await createImageBitmap(p.file)); } catch (e) { p.views = null; }
    if (p.views && !several()) set({ "shape.model": "trellis" });
  }
  const sheet = () => pics.front && pics.front.views && !pics.front.single ? pics.front.views.filter(v => v.side) : null;
  const asBlob = c => new Promise(r => c.toBlob(r, "image/png"));
  const NAMES = { front: "Front", right: "Right side", back: "Back", left: "Left side", "": "Leave out" };
  function drawViews() {
    const p = pics.front;
    if (!p || !p.views) return "";
    if (p.single) return h("p", { class: "sub" }, "Used as one picture. ", h("button", { type: "button", class: "link", onclick: () => { p.single = false; drawPics(); } }, `Use its ${p.views.length} views`));
    const all = several();
    return h("div", { class: "views" + (p.edit ? " edit" : "") }, h("b", {}, `${p.views.length} views of the same thing found`), h("p", { class: all ? "sub" : "warn" }, all ? "All sides will be used." + (p.edit ? " Right and left are as you see them from the front." : "") : `${aiName(get("shape.model"))} sees only the front. Everyday, under Advanced, uses all sides.`),
      h("ul", {}, p.views.map((v, i) => {
        const c = Views.turned(v), im = h("canvas", { width: Math.round(120 * c.width / c.height), height: 120, role: "img", "aria-label": NAMES[v.side] });
        im.getContext("2d").drawImage(c, 0, 0, im.width, im.height);
        const pick = h("select", { "aria-label": `View ${i + 1}`, onchange: () => { const had = v.side, other = p.views.find(o => o !== v && o.side === pick.value && pick.value); if (other) other.side = had; else if (had === "front") { toast("One view has to be the front."); drawPics(); return; } v.side = pick.value; drawPics(); } }, Object.entries(NAMES).map(([k, t]) => h("option", { value: k, selected: k === v.side }, t)));
        return p.edit ? h("li", {}, im, pick, h("button", { type: "button", class: "link", "aria-pressed": String(v.flip), title: "Turn this view over, left to right", onclick: () => { v.flip = !v.flip; drawPics(); } }, v.flip ? "Mirrored" : "Mirror")) : h("li", { class: v.side ? "" : "out" }, im, h("span", {}, v.side ? NAMES[v.side] : "Left out"));
      })), p.views.some(v => v.flip && v.side === "back") ? h("p", { class: "sub" }, "The back was mirrored, so that it fits the front.") : "", h("div", { class: "under" }, h("button", { type: "button", class: "link", onclick: () => { p.edit = !p.edit; drawPics(); } }, p.edit ? "Done" : "Change"), h("button", { type: "button", class: "link", onclick: () => { p.single = true; drawPics(); } }, "No, it is one picture")));
  }
  function drop(side, big) {
    const p = pics[side], input = h("input", { type: "file", accept: "image/*", "aria-label": "Picture of the " + side, onchange: () => input.files[0] && setPic(side, input.files[0]) });
    const el = h("div", { class: "drop" + (p ? " full" : "") }, p ? h("img", { src: p.url, alt: "Your picture of the " + side }) : big ? h("p", {}, h("b", {}, "Add a picture"), "A photo or a drawing. Tap, drop or paste it here.", h("br"), "Best with one subject, seen whole.") : h("p", {}, side[0].toUpperCase() + side.slice(1)),
      input, p ? h("button", { type: "button", onclick: e => { e.preventDefault(); setPic(side, null); } }, big ? "Remove" : "\u00d7") : null);
    el.addEventListener("dragover", e => { e.preventDefault(); el.classList.add("over"); });
    el.addEventListener("dragleave", () => el.classList.remove("over"));
    el.addEventListener("drop", e => { e.preventDefault(); el.classList.remove("over"); const f = e.dataTransfer.files[0]; if (f) setPic(side, f); });
    return el;
  }
  function drawPics() {
    drawArt();
    $("pics").replaceChildren(drop("front", true), drawViews(), sides() && !sheet() ? h("div", { class: "sides" }, SIDES.slice(1).map(s => drop(s))) : "");
    refresh();
  }
  addEventListener("paste", e => { const f = [...(e.clipboardData ? e.clipboardData.files : [])].find(f => f.type.startsWith("image/")); if (f && !$("page-create").hidden) { e.preventDefault(); if (images()) { tell(async () => addFrom(await toPng(f)))(); return; } setPic(many && pics.front ? SIDES.find(s => !pics[s]) || "front" : "front", f); } });
  addEventListener("dragover", e => e.preventDefault());
  addEventListener("drop", e => e.preventDefault());

  // Smooth to sharp, less to highly detailed: one slider with words at its ends and the value between them. Everything else uses the settings screen's own controls.
  const GAUGES = { "print.sharp": { ends: ["Smooth", "Sharp"], name: x => +x === 0 ? "As made" : `${Math.abs(x)} ${x < 0 ? "smoother" : "sharper"}` },
    "mesh.faces": { ends: ["Less", "Highly detailed"], name: x => nice(+x) } };
  const knob = (p, v, put, how) => {
    const g = GAUGES[p.key];
    if (!g) return control(p, v, put, how);
    const id = "gauge-" + Math.random().toString(36).slice(2), say = h("b");
    const r = h("input", { type: "range", id, min: p.min, max: p.max, step: p.step || 1, oninput: () => { show(); put(r.value); } }), show = () => { say.textContent = g.name(r.value); r.setAttribute("aria-valuetext", g.name(r.value)); };
    const set = x => { r.value = x === undefined || x === "" ? p.default : x; show(); };
    set(v);
    return { id, set, el: h("div", { class: "gauge" }, r, h("div", {}, h("span", {}, g.ends[0]), say, h("span", {}, g.ends[1]))) };
  };
  // The pieces as a list: a colour and what it is, one to a row. Empty means the usual pieces of a model kit.
  const paintOf = n => ((info.pieces.paints.find(c => c.name === n)) || {}).show || "#888";
  const rowsOf = list => (list || "").split(";").map(r => r.trim()).filter(Boolean).map(r => { const i = r.indexOf(":"); return { color: r.slice(0, i).trim().toUpperCase(), words: r.slice(i + 1).trim() }; });
  function piecesEdit(v, kind, put) {
    const el = h("div", { class: "kit" });
    let rows, usual;
    const out = () => { const s = rows.filter(r => r.words.trim()).map(r => `${r.color}: ${r.words.trim().replace(/[;:]/g, ",").replace(/\.+$/, "")}`).join("; "); return s === usual ? "" : s; };
    const draw = () => el.replaceChildren(h("ul", {}, rows.map((r, i) => h("li", {}, h("i", { style: `background:${paintOf(r.color)}`, title: r.color }),
        h("input", { type: "text", value: r.words, maxLength: 160, "aria-label": `The ${r.color.toLowerCase()} piece`, placeholder: "What this piece is, in your words", oninput: e => { r.words = e.target.value; put(out()); } }),
        h("button", { type: "button", class: "link", title: "Take this piece out", "aria-label": `Take the ${r.color.toLowerCase()} piece out`, disabled: rows.length <= 2, onclick: () => { rows.splice(i, 1); draw(); put(out()); } }, "\u00d7")))),
      h("div", { class: "under" }, h("button", { type: "button", class: "link", disabled: rows.length >= info.pieces.paints.length, onclick: () => { rows.push({ color: info.pieces.paints.find(c => !rows.some(r => r.color === c.name)).name, words: "" }); draw(); el.querySelector("li:last-child input").focus(); } }, "Add a piece"),
        h("button", { type: "button", class: "link", onclick: () => { rows = rowsOf(usual); draw(); put(""); } }, "The usual pieces")));
    const set = (x, k) => { usual = info.pieces[k === "many" ? "many" : "normal"]; rows = rowsOf(x || usual); draw(); };
    set(v, kind);
    return { el, set };
  }
  const KIT = "One colour for each piece. Say in your own words what belongs to it: a spear, a tail, a hat.";
  function field(p) {
    if (p.key === "parts.list") {
      const c = piecesEdit(get(p.key), get("parts.cut"), v => { values[p.key] = v; refresh(); });
      let was = get("parts.cut");
      controls[p.key] = { set: x => c.set(x, get("parts.cut")) };
      const el = h("div", { class: "field" }, h("div", { class: "name" }, h("label", {}, p.label)), h("p", { class: "sub" }, KIT), c.el);
      updates.push(() => { el.hidden = !active(p, get, params); if (get("parts.cut") !== was) { was = get("parts.cut"); if (!get(p.key)) c.set("", was); } });
      return el;
    }
    const err = h("p", { class: "err", role: "alert" }), help = h("p", { hidden: true }, p.help || "");
    const c = knob(p, get(p.key), v => { values[p.key] = v; refresh(); }, { narrow: true });
    controls[p.key] = c;
    const flat = p.type === "switch";
    const el = h("div", { class: "field" + (flat ? " flat" : "") }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label, p.help ? h("button", { type: "button", class: "why", "aria-label": "About " + p.label, onclick: e => { e.preventDefault(); help.hidden = !help.hidden; } }, "?") : null), flat ? c.el : null), flat ? null : c.el, help, err);
    updates.push(() => { el.hidden = !active(p, get, params) || (/^image\.(blend|yaw|stages)$/.test(p.key) && count() < 2); err.textContent = el.hidden ? "" : fault(p, get(p.key)); });
    return el;
  }
  // The other AI models see the front picture only.
  // Everyday takes several pictures, and Look-alike where its files for that are installed.
  const several = () => get("shape.model") === "trellis" || (get("shape.model") === "pixal3d" && !!info.look_sides);
  const sides = () => many && several(), aiName = id => (params["shape.model"].options.find(o => o.value === id) || {}).label || id, REAL = { trellis: "TRELLIS.2", pixal3d: "Pixal3D", "pixal3d-views": "Pixal3D, multi-view", direct3d: "Direct3D-V3" };
  // The three ways to make the shape: the same cards on the Create page and on the AI models page.
  const aiHere = id => id === "trellis" || ["512", "1024", "1536"].some(d => !((info.model_faults || {})[id] || {})[d]);
  // On the AI models page the choice is the server's, so every phone and computer starts with it.
  async function everyone(o) {
    const now = schema.values["shape.model"];
    if (now !== o.value) await api("PUT", "/settings", { changes: { "shape.model": { from: now, to: o.value } } });
    await getSchema(); if (editor) editor.reload(); toast(`${o.label} makes the models from now on.`);
  }
  function makers(live) {
    return h("div", { class: "presets makers", role: "group", "aria-label": "Made by" }, params["shape.model"].options.map(o => {
      const says = h("small", {}), b = h("button", { type: "button", onclick: tell(async () => { if (!live) await everyone(o); set({ "shape.model": o.value }); if (!live) drawWeights(); }) }, h("span", {}, o.label, h("small", { class: "real" }, REAL[o.value])), says);
      // On the Create page with the detail and color chosen there; on the AI models page with the server's own.
      const mark = () => {
        const f = fits(live ? { maker: o.value, grid: get("shape.resolution"), color: tinted() } : { maker: o.value });
        b.setAttribute("aria-pressed", String((live ? get("shape.model") : schema.values["shape.model"]) === o.value));
        b.disabled = !aiHere(o.value) || !f.ok; says.textContent = !aiHere(o.value) ? "Not downloaded" : f.ok ? o.help : f.why;
      };
      if (live) updates.push(mark); else mark();
      return b;
    }));
  }
  const count = () => sheet() && several() ? sheet().length : SIDES.filter(s => pics[s] && (sides() || s === "front")).length;
  // The picture becomes a grey statue first, which is looked at before the long wait. Real pictures of more sides stay as they are.
  const canStatue = () => (sheet() || count() < 2) && !!art && (art.state.online || art.state.changing);
  const statueFirst = () => get("image.statue") === "on" && canStatue();
  // The one picture drawn from all four sides; a picture that has its views already keeps them.
  const turning = () => several() && !sheet() && statueFirst() && { back: 2, all: 4 }[get("image.turn")] || 0;   // how many sides are drawn
  const based = () => get("image.base") === "on" && statueFirst();
  // Grey clay has no colors to find, so a statue gets no colored copy.
  const tinted = () => get("texture.enabled") === "on";   // with a statue first, the statue is drawn in color then
  // What stands in the way of the chosen AI model, in words.
  const aiFault = () => get("shape.model") === "pixal3d" && tinted() && get("shape.resolution") === "512" ? "Look-alike has no colors at this detail. Choose 4K or more, or turn Color off."
    : ((info.model_faults || {})[get("shape.model")] || {})[get("shape.resolution") + (tinted() ? "-color" : "")] || fits({ maker: get("shape.model"), grid: get("shape.resolution"), color: tinted() }).why;
  const SHORT = {
    image: () => ({ auto: "automatic cut-out", birefnet: "neural cut-out", threshold: "white background" })[get("image.background")],
    shape: () => `${get("shape.resolution")}, ${get("shape.steps")} steps`, mesh: () => (+get("mesh.faces") ? nice(+get("mesh.faces")) : "all") + " triangles",
    print: () => `${get("print.size")} mm` + (get("print.base") === "none" ? "" : ", " + get("print.base") + " base"), texture: () => get("texture.enabled") === "on" ? "with a colored copy" : "off" };

  function buildCreate() {
    const make = schema.params.filter(p => (p.tags || []).includes("generate"));
    const saved = (() => { try { return JSON.parse(store.get("mk-values") || "{}"); } catch (e) { return {}; } })();
    for (const p of make) { const v = p.key === "shape.model" ? undefined : saved[p.key]; values[p.key] = v !== undefined && !fault(p, v) ? v : schema.values[p.key]; }
    controls = {}; updates = [];
    const sections = schema.sections.filter(s => s.id !== "parts" && make.some(p => p.key.startsWith(s.id + "."))).map(s => {
      const mine = make.filter(p => p.key.startsWith(s.id + ".") && !["shape.model", "print.sharp", "print.size", "image.statue", "image.turn", "image.base", "texture.enabled"].includes(p.key)), more = mine.filter(p => p.advanced), short = h("span");
      updates.push(() => { short.textContent = SHORT[s.id] ? SHORT[s.id]() : ""; });
      return h("details", { class: "sec", "data-id": s.id, open: false }, h("summary", {}, s.title, short), mine.filter(p => !p.advanced).map(field), more.length ? h("details", { class: "more" }, h("summary", {}, "More"), more.map(field)) : null);
    });
    const views = h("input", { type: "checkbox", role: "switch", class: "ix-switch", id: "many", onchange: () => { many = views.checked; drawPics(); } });
    // The size of the color image counts only when a colored copy is made. What the graphics chip or the chosen AI model cannot do is greyed.
    const fine = h("p", { class: "sub" }), tight = h("p", { class: "sub warn", hidden: true }), atlas = params["texture.atlas"], colored = () => get("texture.enabled") === "on";
    const detail = h("section", { class: "cut", "aria-labelledby": "detail-title" }, h("h3", { id: "detail-title" }, "Detail"), h("div", { class: "presets five", role: "group", "aria-labelledby": "detail-title" }, PRESETS.map(([n, v]) => {
      const b = h("button", { type: "button", onclick: () => set(v) }, n), grid = v["shape.resolution"];
      updates.push(() => {
        b.setAttribute("aria-pressed", String(Object.entries(v).every(([k, x]) => (k === "texture.atlas" && !colored()) || get(k) === x)));
        const f = fits({ maker: get("shape.model"), grid, color: tinted() });
        b.disabled = !f.ok || (grid !== "512" && (get("shape.model") === "trellis" ? !info.high_detail : !!((info.model_faults || {})[get("shape.model")] || {})[grid]));
        b.title = f.why;
      });
      return b;
    })), fine, tight);
    // Said in the open, for those without a mouse: which choices this machine's memory rules out, as things are chosen now.
    updates.push(() => {
      const off = color => PRESETS.filter(([, v]) => !fits({ maker: get("shape.model"), grid: v["shape.resolution"], color }).ok).map(([n]) => n);
      const out = off(tinted()), plain = tinted() ? off(false).length : out.length;
      tight.hidden = !out.length;
      tight.textContent = out.length ? `${out[0]}${out.length > 1 ? " and up" : ""} ${out.length > 1 ? "do" : "does"} not fit this machine's memory.${plain < out.length ? plain ? " Without color more of them fit." : " Without color they do." : ""}` : "";
    });
    updates.push(() => { const g = get("shape.resolution"), f = +get("mesh.faces"), a = atlas.options.find(o => o.value === get("texture.atlas"));
      fine.textContent = `Grid ${g}, ${f ? nice(f) : "all"} triangles${colored() && a ? `, ${a.label} color image` : ""}. ${{ 512: "A few minutes.", 1024: "Several times longer.", 1536: "The longest by far." }[g] || ""}`; });
    controls["shape.model"] = { set: () => {} };
    let maker0 = get("shape.model");
    updates.push(() => { if (maker0 !== get("shape.model")) { maker0 = get("shape.model"); if (pics.front && pics.front.views) drawPics(); } });
    updates.push(() => { const off = !several(); if (views.disabled !== off) { views.disabled = off; views.checked = !off && many; drawPics(); } });
    const maker = h("section", { class: "cut", "aria-labelledby": "maker-title" }, h("h3", { id: "maker-title" }, "Made by"), makers(true));
    const others = () => {   // one choice for the statue and its sides: four plain buttons, and what the chosen one means
      const first = params["image.statue"], p = params["image.turn"], what = h("p", { class: "sub" });
      controls[first.key] = { set: () => {} }; controls[p.key] = { set: () => {} };
      const side = v => p.options.find(o => o.value === v);
      const all = [
        { id: "none", label: "None", set: { [first.key]: "off" }, help: first.lower },
        { id: "asis", label: "As is", set: { [first.key]: "on", [p.key]: "off" }, help: first.higher + " " + side("off").help },
        { id: "back", label: side("back").label, set: { [first.key]: "on", [p.key]: "back" }, help: side("back").help },
        { id: "all", label: side("all").label, set: { [first.key]: "on", [p.key]: "all" }, help: side("all").help }];
      // Why a choice cannot be made now, or "".
      const shut = o => o.id === "none" ? "" : !art || !(art.state.online || art.state.changing) ? "The picture model is not running, so no statue can be drawn."
        : !sheet() && count() > 1 ? "With several pictures there is no statue."
        : o.id === "asis" ? "" : sheet() ? "Your picture already shows its sides." : !several() ? `${aiName(get("shape.model"))} uses the front picture only.` : "";
      const now = () => !statueFirst() ? "none" : turning() === 2 ? "back" : turning() === 4 ? "all" : "asis";
      const buttons = all.map(o => h("button", { type: "button", onclick: () => set(o.set) }, o.label));
      updates.push(() => {
        const why = all.map(shut).find(Boolean) || "";
        all.forEach((o, i) => { buttons[i].setAttribute("aria-pressed", String(now() === o.id)); buttons[i].disabled = !!shut(o); });
        what.textContent = all.find(o => o.id === now()).help + (why ? " " + why : "");
      });
      return h("section", { class: "cut", "aria-labelledby": "others-title" }, h("h3", { id: "others-title" }, "Draw as a statue first"), h("div", { class: "presets four", role: "group", "aria-labelledby": "others-title" }, buttons), what);
    };
    const gauge = field(params["print.sharp"]), tall = field(params["print.size"]), turn = others(), color = field(params["texture.enabled"]), base = field(params["image.base"]);   // color right under the statue: it also says whether the statue is grey or painted
    updates.push(() => { base.hidden = base.hidden || !statueFirst(); });
    gauge.classList.add("main"); tall.classList.add("main");
    const cut = params["parts.cut"], why = h("p", { class: "sub" }), joints = h("details", { class: "more" }, h("summary", {}, "Joints"), make.filter(p => p.key.startsWith("parts.") && p !== cut).map(field));
    controls["parts.cut"] = { set: () => {} };
    updates.push(() => { why.textContent = info.splitter ? cut.options.find(o => o.value === get("parts.cut")).help : "The program that cuts is not built. On the server, run: make splitter"; joints.hidden = get("parts.cut") === "off"; });
    const pieces = h("section", { class: "cut", "aria-labelledby": "cut-title" }, h("h3", { id: "cut-title" }, "Print and paint in pieces"),
      h("div", { class: "presets four", role: "group", "aria-labelledby": "cut-title" }, cut.options.map(o => { const b = h("button", { type: "button", disabled: !info.splitter && o.value !== "off", onclick: () => set({ "parts.cut": o.value }) }, h("i", { class: "bits b-" + o.value, "aria-hidden": "true" }, h("u"), h("u"), h("u"), h("u")), o.label); updates.push(() => b.setAttribute("aria-pressed", String(get("parts.cut") === o.value))); return b; })), why, joints);
    if (!info.splitter) values["parts.cut"] = "off";
    $("create").replaceChildren(h("div", { class: "fields" }, bringBox, drawBox, h("div", { id: "pics" }), h("p", { class: "sub nopic" }, "No picture? ", h("a", { href: "#images" }, "Draw one from words"), "."), turn, color, base, detail, tall, gauge,
      h("details", { class: "advanced", open: store.get("mk-more") === "1", ontoggle: e => { if (e.target === e.currentTarget) store.set("mk-more", e.target.open ? "1" : "0"); } }, h("summary", {}, "Advanced"), h("div", { class: "toggle" }, h("label", { htmlFor: "many" }, "More sides (better backs)"), views),
      h("div", { class: "pair" }, h("div", {}, h("label", { htmlFor: "name" }, "Name of the model"), h("input", { id: "name", type: "text", maxLength: 60 })), h("div", {}, h("label", { htmlFor: "by" }, "Your name"), h("input", { id: "by", type: "text", maxLength: 40, value: store.get("mk-by") || "", placeholder: "Shown in the queue", oninput: e => store.set("mk-by", e.target.value) }))),
      maker, pieces, sections, h("button", { type: "button", class: "link", onclick: () => set(Object.fromEntries(make.map(p => [p.key, schema.values[p.key]]))) }, "Back to the server's defaults"))),
      h("div", { class: "send" }, h("p", { id: "cost" }), h("button", { id: "send", class: "go", type: "submit" }, "Make the model"), h("button", { id: "asis", class: "link", type: "button", onclick: () => send(null, true) }, "Skip the statue, use my picture as it is")));
    $("create").onsubmit = send;
    drawPics();
  }
  function set(v) { for (const [k, x] of Object.entries(v)) if (k in controls) { values[k] = x; controls[k].set(x); } refresh(); }
  function expected() { const views = turning() || count(), t = queue && queue.times && queue.times[get("shape.resolution") + (get("shape.model") === "trellis" ? "" : "-" + get("shape.model")) + (tinted() ? "-color" : "") + (several() && views > 1 ? `-${views}v` : "")]; return t ? t * get("shape.steps") / 12 + (get("parts.cut") === "off" ? 0 : queue.times[get("parts.paint") === "on" ? "pieces" : "pieces-shape"] || 0) : 0; }
  function refresh() {
    updates.forEach(f => f());
    if (!$("cost")) return;
    const bad = schema.params.some(p => p.key in controls && active(p, get, params) && fault(p, get(p.key))), own = expected(), full = queue && (queue.waiting.length || queue.running.length >= queue.concurrent), n = full ? queue.waiting.length + queue.running.length : 0;
    const ai0 = aiFault();
    const last = queue ? queue.next_in : 0, clay = statueFirst(), brush = art && art.models.find(m => m.used), draws = brush && brush.seconds, before = clay ? queue && queue.running.length ? ", after the 3D model being made" : "" : "";
    const wait = !n ? "" : n === 1 ? ", after 1 other" : `, after ${n} others`;
    $("cost").className = bad || ai0 ? "err" : "";
    $("cost").textContent = bad ? "Fix the marked settings first." : ai0 ? ai0 : !pics.front ? "Add a picture to begin." : clay ? `First a ${tinted() ? "colored" : "grey"} statue${sheet() ? " with all its views" : turning() === 2 ? " from the front and back" : turning() ? " from all sides" : ""}${based() ? " on a base" : ""}${draws ? `, about ${span(turning() ? (turning() === 2 ? brush.back_seconds : brush.turn_seconds) || turning() * draws : sheet() ? brush.sheet_seconds || 2 * draws : draws)}` : ""}${before}. You check it, then the 3D${own ? ` takes about ${span(own)}` : " starts"}.` : own ? `About ${span(own)}${wait}${n && last !== undefined ? `, ready in about ${span(last + own)}` : ""}.` : `No estimate yet: nothing like this has run here${wait}.`;
    $("send").disabled = bad || !!ai0 || !pics.front || sending || info.faults.length > 0;
    $("send").textContent = clay ? "Make the statue" : "Make the model"; $("asis").hidden = !clay || !pics.front;
    $("asis").disabled = $("send").disabled;
    store.set("mk-values", JSON.stringify(values));
    if ($("will") && $("will").now) $("will").replaceWith(will($("will").now));
  }
  // The settings go with every request for a 3D model, whether the picture or an approved statue is what it starts from.
  // Views drawn on a sheet never agree fully: the front gives the pose, the others the surface, unless "Views guide" says otherwise.
  const wishes = (f, drawn) => { for (const [k, v] of Object.entries(values)) if (active(params[k], get, params)) f.append(k, drawn && k === "image.stages" && v === schema.values[k] ? "shape,tex" : v); };
  const send = async (e, asIs) => {
    if (e) e.preventDefault();
    if (sending) return;
    sending = true; refresh();
    const f = new FormData();
    if (statueFirst() && asIs !== true) {
      f.append("statue", "on"); f.append("name", $("name").value);
      if (turning()) f.append("turn", get("image.turn"));
      if (based()) f.append("base", "on");
      if (tinted()) f.append("color", "on");   // painted, so that the colored copy has colors to find
      if (sheet()) { const s = Views.sheet(sheet().sort((a, b) => (b.side === "front") - (a.side === "front"))); f.append("picture", new File([await asBlob(s.canvas)], "views.png", { type: "image/png" })); f.append("sides", s.sides.join(",")); f.append("cols", s.cols); f.append("original", pics.front.file); }
      else f.append("picture", pics.front.file);
      try { const j = await api("POST", "/pictures", f); await pollArt(); choose("pic:" + j.id); toast("Your statue is on its way. You can close this page; it waits here for your OK."); }
      catch (x) { toast(x.message); }
      sending = false; refresh();
      return;
    }
    if (sheet()) f.append("original", pics.front.file);
    if (sheet()) for (const v of sheet()) { if (v.side === "front" || several()) f.append(v.side, new File([await asBlob(Views.turned(v))], v.side + ".png", { type: "image/png" })); }
    else for (const s of SIDES) if (pics[s] && (sides() || s === "front")) f.append(s, pics[s].file);
    f.append("name", $("name").value); f.append("by", $("by").value);
    wishes(f, !!sheet());
    try { const j = await api("POST", "/jobs", f); await poll(); choose("job:" + j.id); toast("In the queue. You can send another one, or close this page."); }
    catch (x) { toast(x.message); }
    sending = false; refresh();
  };

  // --- pictures from words ---------------------------------------------------------------------
  let art = null, from = [], artTimer, following = false;
  const artShape = () => store.get("mk-shape") || "portrait";
  const words = h("textarea", { id: "words", rows: 4, maxLength: 2000, placeholder: "A grey resin statue of an armoured dragon knight, whole figure, seen from the front, plain white background", oninput: () => { store.set("mk-words", words.value); drawArt(); } });
  words.value = store.get("mk-words") || "";
  const fromFile = h("input", { type: "file", accept: "image/*", multiple: true, hidden: true, onchange: tell(async () => { const f = [...fromFile.files]; fromFile.value = ""; for (const x of f) addFrom(await toPng(x)); }) });
  const artFrom = h("div", { class: "from" }), artShapes = h("div", { class: "pills", role: "group", "aria-label": "Shape of the picture" }), artNote = h("span");
  const artGo = h("button", { type: "button", class: "go", onclick: tell(async () => {
    const f = new FormData();
    f.append("prompt", words.value); f.append("shape", artShape());
    for (const p of from) f.append("picture", p.file);
    artGo.disabled = true;
    let j;
    try { j = await api("POST", "/pictures", f); } finally { artGo.disabled = false; }
    await pollArt(); choose("pic:" + j.id);
  }) }, "Draw it");
  const artMore = h("div", { class: "adv", id: "words-more", hidden: store.get("mk-draw") !== "1" },
    h("div", { class: "field" }, h("div", { class: "name" }, h("span", {}, "Shape")), artShapes), h("p", { class: "sub" }, artNote, " ", h("a", { href: "#model" }, "Choose another picture model")));
  const advanced = h("button", { type: "button", class: "adv-go", "aria-controls": "words-more", "aria-expanded": String(!artMore.hidden), onclick: () => { artMore.hidden = !artMore.hidden; advanced.setAttribute("aria-expanded", String(!artMore.hidden)); store.set("mk-draw", artMore.hidden ? "0" : "1"); } }, "Advanced");
  const artWarn = h("p", { class: "err", role: "alert" });
  const drawBox = h("section", { class: "say", "aria-label": "Draw a picture from words" }, h("label", { htmlFor: "words" }, "What should it show?"), words, artFrom, fromFile, artMore, artWarn, h("div", { class: "bar" }, advanced, artGo));
  drawBox.addEventListener("dragover", e => { e.preventDefault(); drawBox.classList.add("over"); });
  drawBox.addEventListener("dragleave", () => drawBox.classList.remove("over"));
  drawBox.addEventListener("drop", tell(async e => { e.preventDefault(); drawBox.classList.remove("over"); for (const f of e.dataTransfer.files) addFrom(await toPng(f)); }));
  // The page for pictures only: the same words, middle and cards, without anything of 3D.
  const images = () => location.hash === "#images";
  // The page for cutting only: an STL from elsewhere, or a model that is here, comes apart into pieces with pins.
  const cutting = () => location.hash === "#pieces";
  const bringFile = h("input", { type: "file", accept: ".stl", "aria-label": "An STL file", onchange: tell(async () => { const f = bringFile.files[0]; bringFile.value = ""; if (f) await bring(f); }) });
  const bringWords = h("p"), bringDrop = h("div", { class: "drop" }, bringWords, bringFile), bringForm = h("div", { class: "field" });
  const bringBox = h("section", { class: "bring", "aria-label": "Cut an STL into pieces" }, bringDrop, bringForm);
  bringBox.addEventListener("dragover", e => { e.preventDefault(); bringDrop.classList.add("over"); });
  bringBox.addEventListener("dragleave", () => bringDrop.classList.remove("over"));
  bringBox.addEventListener("drop", tell(async e => { e.preventDefault(); bringDrop.classList.remove("over"); if (e.dataTransfer.files[0]) await bring(e.dataTransfer.files[0]); }));
  let bringing = "", cutKey = "", cutFor = "";
  async function addStl(f) {
    if (!/\.stl$/i.test(f.name)) throw new Error("That is not an STL file.");
    if (f.size > 300 * 1048576) throw new Error("That file is larger than 300 MB.");
    const r = await api("POST", "/models?name=" + encodeURIComponent(f.name.replace(/\.stl$/i, "")), f);
    await models(); await open(r.id);
  }
  async function bring(f) { bringing = f.name; drawBring(); try { await addStl(f); } finally { bringing = ""; drawBring(); } }
  const cutV = {};
  function drawBring() {
    if (!schema) return;
    const m = chosen ? null : model, tall = m && m.stats ? m.stats.size[2] : 0, key = [bringing, m && m.id, m && m.version, info.splitter].join();
    if (key === cutKey) return;
    cutKey = key;
    bringDrop.classList.toggle("small", !!m);
    bringWords.replaceChildren(h("b", {}, bringing ? `Sending ${bringing}\u2026` : m ? "Add another STL" : "Add an STL"), bringing ? "" : "Drop it here, or click. Or pick a model from the list.");
    if (!m || bringing) { bringForm.replaceChildren(); return; }
    for (const p of schema.params) if (p.key.startsWith("parts.") && (p.tags || []).includes("generate")) if (cutFor !== m.id) cutV[p.key] = (m.params || {})[p.key] || schema.values[p.key];
    if (cutFor !== m.id && m.marked && !m.marked.done) { cutV["parts.list"] = /^(normal|many)$/.test(m.marked.key) ? "" : m.marked.key; cutV["parts.cut"] = m.marked.cut; }   // as it was marked last
    cutFor = m.id;
    if (cutV["parts.cut"] === "off") cutV["parts.cut"] = "normal";
    const may = info.anyone_deletes || host(), was = Math.round(tall * 10) / 10, size = h("input", { type: "number", id: "cut-tall", min: 1, max: 2000, step: "any", value: was, disabled: !may, oninput: () => check() });
    const cut = params["parts.cut"], why = h("p", { class: "sub" }), warn = h("p", { class: "err", role: "alert" }), rows = [];
    const send = first => tell(async () => {
      const v = { ...cutV, "parts.first": first ? "on" : "off" }, mm = +size.value;
      // A model made here may be sized along another side, so its own number is scaled.
      if (Math.abs(mm - was) > 0.04) v["print.size"] = String(+(((m.params || {})["print.size"] ? +m.params["print.size"] : tall) * mm / tall).toFixed(3));
      go.disabled = true; go.textContent = v["print.size"] ? "Setting the size\u2026" : "Sending\u2026";
      try { const j = await api("POST", `/models/${encodeURIComponent(m.id)}/cut`, v); await poll(); if (v["print.size"]) models(); choose("job:" + j.id); toast(first ? "In the queue. The model shows here in its colours, for you to look at before it is cut." : "In the queue. The pieces open here when they are ready."); }
      finally { check(); }
    });
    // By colour, the parts are shown first: a wrong piece is put right in words, before anything is cut.
    const go = h("button", { type: "button", class: "go", onclick: () => send(cutV["parts.paint"] === "on")() }), now = h("button", { type: "button", class: "link", onclick: () => send(false)() }, "Cut at once, without looking");
    const kit = piecesEdit(cutV["parts.list"], cutV["parts.cut"], x => { cutV["parts.list"] = x; }), kitBox = h("section", { class: "cut" }, h("h3", {}, "The pieces"), h("p", { class: "sub" }, KIT), kit.el);
    const some = cut.options.filter(o => o.value !== "off").map(o => { const b = h("button", { type: "button", onclick: () => { cutV["parts.cut"] = o.value; if (!cutV["parts.list"]) kit.set("", o.value); check(); } }, h("i", { class: "bits b-" + o.value, "aria-hidden": "true" }, h("u"), h("u"), h("u"), h("u")), o.label); rows.push(() => b.setAttribute("aria-pressed", String(cutV["parts.cut"] === o.value))); return b; });
    const more = schema.params.filter(p => p.key !== "parts.cut" && p.key !== "parts.list" && p.key !== "parts.first" && p.key in cutV).map(p => {
      const c = control(p, cutV[p.key], x => { cutV[p.key] = x; check(); }), err = h("p", { class: "err" }), flat = p.type === "switch";
      rows.push(() => { err.textContent = fault(p, cutV[p.key]); });
      return h("div", { class: "field" + (flat ? " flat" : "") }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label), flat ? c.el : null), flat ? null : c.el, h("p", {}, p.help || ""), err);
    });
    function check() {
      rows.forEach(r => r());
      const mm = +size.value, times = queue && queue.times || {}, t = times[cutV["parts.paint"] === "on" ? "pieces" : "pieces-shape"];
      why.textContent = cut.options.find(o => o.value === cutV["parts.cut"]).help + (t ? ` About ${span(t)}.` : "");
      const big = mm > +info.view.bed_z;
      warn.textContent = !info.splitter ? "The program that cuts is not built. On the server, run: make splitter" : !(mm >= 1 && mm <= 2000) ? "Give a height from 1 to 2000 mm." : mm < 40 ? "This is small for pins. 80 mm or more holds better." : big ? "Taller than your printer as a whole. The pieces may still fit." : "";
      const paint = cutV["parts.paint"] === "on";
      go.textContent = paint ? "Show me the parts first" : "Cut into pieces"; now.hidden = kitBox.hidden = !paint;
      go.disabled = now.disabled = !info.splitter || !(mm >= 1 && mm <= 2000) || more.some(r => r.querySelector(".err").textContent);
    }
    bringForm.replaceChildren(h("h3", {}, m.title), m.stats && !m.stats.watertight ? h("p", { class: "sub" }, "Its surface has holes. They are closed before cutting; your file stays as it is.") : "",
      h("div", { class: "field" }, h("div", { class: "name" }, h("label", { htmlFor: "cut-tall" }, "Height to print, mm")), size),
      h("section", { class: "cut" }, h("h3", { id: "bring-title" }, "How many pieces"), h("div", { class: "presets", role: "group", "aria-labelledby": "bring-title" }, some), why), kitBox, warn, go, h("p", { class: "sub alone" }, now),
      h("details", { class: "advanced" }, h("summary", {}, "Advanced"), more));
    check();
  }
  function addFrom(file) { if (from.length >= 4) throw new Error("Four pictures at most. Remove one first."); from.push({ file, url: URL.createObjectURL(file) }); drawArt(); }
  const artFile = async i => new File([await (await fetch(`/api/pictures/${i.id}/png`)).blob()], (i.prompt.slice(0, 40).trim() || "picture") + ".png", { type: "image/png" });
  async function useArt(m, precision) { following = true; art = await api("POST", "/pictures/model", precision ? { use: m.id, precision } : { use: m.id }); drawArt(); drawSwitch(); pollArt(); if (!$("page-model").hidden) drawWeights(); }
  function drawArt() {
    if (!art) return;
    const now = art.models.find(m => m.used) || {};
    artWarn.textContent = art.state.changing ? "" : art.state.error ? art.state.error : !art.state.online ? "The picture model is not on the server yet. See the AI model page." : "";
    artNote.textContent = art.state.changing ? `${now.label} is being turned on.` : `Drawn with ${now.label}${now.precise ? " at full precision" : ""}, ${art.loaded ? "ready in memory" : "loaded when needed"}` + (now.seconds ? `, about ${span(now.seconds)} for a picture.` : ".");
    artShapes.replaceChildren(...["portrait", "square", "landscape"].map(s => h("button", { type: "button", "aria-pressed": String(artShape() === s), onclick: () => { store.set("mk-shape", s); drawArt(); } }, s[0].toUpperCase() + s.slice(1))));
    artFrom.replaceChildren(...from.map((p, n) => h("span", {}, h("img", { src: p.url, alt: "Picture " + (n + 1) + " to start from" }), h("button", { type: "button", "aria-label": "Remove picture " + (n + 1), onclick: () => { URL.revokeObjectURL(p.url); from.splice(n, 1); drawArt(); } }, "\u00d7"))),
      from.length < 4 ? h("button", { type: "button", title: "Up to four. Then say above what to change, or how to put them together.", onclick: () => fromFile.click() }, from.length ? "Add another" : "Start from pictures") : "", "");
    artGo.disabled = !words.value.trim() || !(art.state.online || art.state.changing);
    drawShelf();
  }
  // The panel with every step of turning a model on, as it happens.
  function drawSwitch() {
    const s = art.state, m = art.models.find(x => x.id === s.model) || {}, box = $("switching");
    if (s.changing) following = true;
    if (!following || !s.steps.length) { box.replaceChildren(); return; }
    const secs = (s.ended || art.now) - s.since, close = () => { following = false; box.replaceChildren(); };
    box.replaceChildren(h("section", { class: "ix-kit" + (s.failed ? " failed" : s.changing ? " busy" : "") }, h("h2", {}, h("i", {}), s.failed ? `${m.label} did not start` : s.changing ? `Turning on ${m.label}` : `${m.label} is online`),
      h("ol", { class: "steps" }, s.steps.map(x => h("li", { class: "is-" + x.state }, h("b", {}, { done: "\u2713", now: "", todo: "", failed: "!" }[x.state]), h("span", {}, x.label, x.note ? h("small", {}, x.note) : "")))),
      h("div", { class: "heat", role: "progressbar", "aria-label": "Progress", "aria-valuenow": Math.round(s.progress * 100), "aria-valuemin": 0, "aria-valuemax": 100 }, h("i", { style: `width:${s.progress * 100}%` })),
      h("p", {}, s.failed ? s.error : s.changing ? `${span(secs)} so far. The page and the 3D models go on as usual.` : `Loaded and tried in ${span(secs)}. New pictures are drawn with it.`),
      s.changing ? "" : h("div", {}, h("button", { type: "button", onclick: close }, "OK"))));
  }
  async function pollArt() {
    clearTimeout(artTimer);
    try {
      const was = art; art = await api("GET", "/pictures"); drawArt(); drawSwitch(); refresh();
      const old = was && Object.fromEntries(was.items.map(i => [i.id, i.state]));
      if (old) for (const i of art.items) if (i.statue && i.state === "done" && old[i.id] && old[i.id] !== "done") { toast("The statue is ready. Does it look good?"); if (!chosen && !images()) choose("pic:" + i.id); }
    } catch (e) { /* the queue's own check says so */ }
    artTimer = setTimeout(pollArt, art && (art.state.changing || art.items.some(i => i.state === "running" || i.state === "waiting")) ? 1000 : document.hidden ? 20000 : 6000);
  }

  // --- what is being made ----------------------------------------------------------------------
  // A picture or a 3D model on its way, in the middle and as a card on the right: both show the same.
  let chosen = "", artSeen = null;
  const shots = {};   // the pictures of requests, which only their owner may fetch
  function shot(img, t) {
    if (t.from) { img.src = t.from; return; }
    if (t.kind !== "job" && !(t.item && t.item.statue)) return;
    shots[t.id] = shots[t.id] || fetch(t.kind === "job" ? `/api/jobs/${t.id}/picture` : `/api/pictures/${t.id}/from`, { headers: headers() }).then(async r => r.ok ? URL.createObjectURL(await r.blob()) : "").catch(() => "");
    shots[t.id].then(u => { if (u) img.src = u; else img.hidden = true; });
  }
  function tasks() {
    const out = [], q = queue, may = host(), at = art ? art.now : 0;
    if (q) for (const j of [...q.running, ...q.waiting, ...q.recent.filter(j => j.mine && j.state !== "done")])
      out.push({ key: "job:" + j.id, kind: "job", id: j.id, title: j.name, what: j.of ? "Pieces" : "3D model", state: j.state, stage: j.stage, progress: j.progress, elapsed: j.elapsed, left: j.left, error: j.error, may: j.mine || may, mine: j.mine, model: j.model,
        from: j.of ? url(j.of, "thumb") : "", line: j.position === 1 ? "Next in line" : `Number ${j.position} in line`, starts: j.starts_in });
    if (art) for (const i of art.items) {
      const m = art.models.find(m => m.label === i.model) || {}, gone = at - i.started, own = m.seconds ? Math.max(0, m.seconds - gone) : undefined;
      out.push({ key: "pic:" + i.id, kind: "pic", id: i.id, title: i.statue ? i.name || (i.color ? "Colored statue" : "Grey statue") : i.prompt, what: i.statue ? `Step 1 of 2: the ${i.color ? "colored" : "grey"} statue` : "Picture", check: i.statue && i.state === "done" && !i.used, state: i.state, stage: i.stage, progress: i.progress, elapsed: gone, left: i.progress > 0.3 ? gone * (1 - i.progress) / i.progress : own, error: i.error, may: true, mine: true,
        line: i.models ? "After the 3D model being made" : i.ahead ? `After ${i.ahead} other${i.ahead > 1 ? "s" : ""}` : "Starting", item: i, png: i.state === "done" ? `/api/pictures/${i.id}/png` : "" });
    }
    return out;
  }
  const live = t => t.state === "running" || t.state === "waiting";
  const says = t => t.state === "running" ? t.stage || "Starting" : t.state === "waiting" ? t.line : t.state === "failed" ? "Failed" : t.state === "cancelled" ? "Stopped" : t.check ? "Ready. Does it look good?" : "Ready";
  const clock = t => t.state === "running" ? `${span(t.elapsed || 0)} so far` + (t.left !== undefined ? `, about ${span(t.left)} left` : "") : t.state === "waiting" && t.starts !== undefined ? (t.starts < 5 ? "Starts now" : `Starts in about ${span(t.starts)}`) : "";
  const halt = (t, forget) => tell(async () => {
    await api("DELETE", `/${t.kind === "job" ? "jobs" : "pictures"}/${t.id}${forget ? "?forget" : ""}`);
    if (forget && chosen === t.key) { chosen = ""; drawStand(); about(); marks(); }
    await (t.kind === "job" ? poll() : pollArt());
  });
  // One box: picture, gauge, time, Stop and Delete. It is updated in place, so nothing flickers.
  function box(t) {
    const img = h("img", { alt: "" }), title = h("b", {}), state = h("span", { class: "state" }), pct = h("span", { class: "pct" }), fill = h("i"), gauge = h("div", { class: "heat", role: "progressbar", "aria-label": "Progress", "aria-valuemin": 0, "aria-valuemax": 100 }, fill), time = h("small", {}), err = h("p", { class: "bad" });
    const stop = h("button", { type: "button", onclick: halt(t) }, "Stop"), del = h("button", { type: "button", onclick: halt(t, true) }, "Delete");
    // On the card the same two are small signs in its corner; the bin asks first, because the card itself is one press away.
    const stopSign = h("button", { type: "button", class: "ico halt", title: "Stop", "aria-label": "Stop", onclick: halt(t) });
    const binSign = h("button", { type: "button", class: "ico bin", title: "Delete", "aria-label": "Delete", onclick: () => dialog(`Delete ${title.textContent || "this"}?`, h("p", {}, gauge.hidden ? "It is taken off the list." : "It is stopped and taken off the list."), "Delete", halt(t, true)) });
    shot(img, t);
    if (!t.from && t.kind === "pic" && !t.item.statue) img.hidden = !t.check;
    return { img, title, state, pct, gauge, time, err, stop, del, stopSign, binSign, put(t) {
      if (t.check && !img.dataset.done) { img.dataset.done = "1"; img.src = t.png; img.hidden = false; }
      const p = Math.round((t.progress || 0) * 100);
      title.textContent = title.title = t.title; state.textContent = says(t); pct.textContent = t.state === "running" ? p + "%" : "";
      fill.style.width = p + "%"; gauge.setAttribute("aria-valuenow", p); gauge.hidden = !live(t); gauge.classList.toggle("idle", t.state === "waiting");
      time.textContent = clock(t); err.textContent = t.state === "failed" ? t.error : "";
      stop.hidden = stopSign.hidden = !live(t) || !t.may || (t.kind === "pic" && t.state === "waiting"); del.hidden = binSign.hidden = !t.may;
    } };
  }
  let boxes = {}, standing = null, shelfKey = "", picKey = "";
  function drawShelf() {
    const all = tasks(), word = find.trim().toLowerCase(), fits = t => !word || t.title.toLowerCase().includes(word), order = { done: -1, running: 0, waiting: 1, failed: 2, cancelled: 3 };
    const busy = all.filter(t => (t.state !== "done" || t.check) && fits(t) && (!images() || t.kind === "pic") && (!cutting() || t.kind !== "pic")).sort((a, b) => order[a.state] - order[b.state]), key = busy.map(t => t.key).join();
    $("busy").hidden = !busy.length;
    if (key !== shelfKey) {
      shelfKey = key;
      const was = boxes; boxes = {};
      $("busy").replaceChildren(h("h3", {}, "On the way"), h("ul", { class: "models" }, busy.map(t => {
        const b = boxes[t.key] = was[t.key] || box(t);
        if (!b.card) b.card = h("li", { class: "task" }, h("button", { type: "button", class: "card", "data-key": t.key, onclick: () => choose(t.key) }, h("span", { class: "pic" }, b.img, b.pct), b.gauge, b.title, b.state, b.time), b.stopSign, b.binSign);
        return b.card;
      })));
    }
    for (const t of busy) { boxes[t.key].put(t); boxes[t.key].card.classList.toggle("check", !!t.check); }
    if (busy.length) $("busy").firstChild.textContent = busy.some(t => t.check) ? "Waiting for you" : "On the way";
    // Pictures that are ready: the newest ones among everything, or all of them on their own.
    const ready = all.filter(t => t.png && !t.check && fits(t)).reverse(), only = images() ? "pictures" : cutting() ? "models" : filter, few = only === "" ? ready.slice(0, 6) : ready, pk = few.map(t => t.key).join() + ready.length + only;
    $("drawn").hidden = !(only === "" || only === "pictures") || (!ready.length && only === ""); $("made").hidden = $("pages").hidden = only === "pictures";
    if (pk !== picKey) {
      picKey = pk;
      $("drawn").replaceChildren(h("h3", {}, "Pictures", ready.length > few.length ? h("button", { type: "button", class: "link", onclick: () => setFilter("pictures") }, `See all ${ready.length}`) : ""), h("ul", { class: "models" }, few.map(t => h("li", {}, h("button", { type: "button", class: "card", "data-key": t.key, title: t.title, onclick: () => choose(t.key) }, h("img", { src: t.png, alt: "", loading: "lazy" }), h("b", {}, t.title)), h("button", { type: "button", class: "ico bin", title: "Delete", "aria-label": "Delete " + (t.item.statue ? t.title : "this picture"), onclick: () => dialog(`Delete ${t.item.statue ? t.title : "this picture"}?`, h("p", {}, "It is deleted for good: it cannot be brought back. 3D models made from it stay."), "Delete", halt(t, true)) }))), few.length ? "" : h("li", { class: "none" }, word ? "Nothing matches." : "Pictures drawn from words are kept here.")));
    }
    markModels(); drawStand();
  }
  const newest = () => (tasks().filter(t => t.kind === "pic").pop() || { key: "" }).key;
  function choose(key) {
    chosen = key; load++; standing = null;
    drawStand(); about(); marks(); markModels();
    if (matchMedia("(max-width: 900px)").matches) $("view").scrollIntoView({ block: "start", behavior: "smooth" });
  }
  // What was chosen, in the middle, where the finished model will be.
  function drawStand() {
    const t = chosen && tasks().find(t => t.key === chosen);
    stand.hidden = !t;
    if (!t) { standing = null; stand.replaceChildren(); if (chosen) { chosen = images() ? newest() : ""; about(); marks(); if (images()) { if (chosen) drawStand(); } else if (model) open(model.id, true); } return; }
    const as = t.key + (t.png ? "+" : "");
    if (!standing || standing.as !== as) {
      const b = standing = box(t);
      b.as = as;
      if (t.png) openPicture(t);
      else opening.stop(), stand.replaceChildren(h("section", { class: "work" }, b.img, h("small", { class: "sub" }, t.what), b.title, h("div", { class: "row" }, b.state, b.pct), b.gauge, b.time, b.err, h("div", { class: "acts" }, b.stop, b.del)));
      about(); marks();
    }
    standing.put(t);
  }
  // A statue is shown beside the picture it came from, with one question: is it good?
  function aboutStatue(t) {
    const i = t.item, was = h("img", { alt: "Your picture" }), wish = h("input", { type: "text", maxLength: 300, "aria-label": "What to change", placeholder: "Something to change? For example: smiling, no hat" });
    fetch(`/api/pictures/${i.id}/from`, { headers: headers() }).then(async r => { if (r.ok) was.src = URL.createObjectURL(await r.blob()); else was.hidden = true; }).catch(() => { was.hidden = true; });
    let busy = false;
    const once = (b, f) => tell(async () => { if (busy) return; busy = b.disabled = true; try { await f(); } finally { busy = b.disabled = false; } });
    const good = h("button", { type: "button", class: "go" }, i.used ? "Make it 3D again" : "Looks good, make it 3D"), more = h("button", { type: "button" }, "Try again"), fresh = h("button", { type: "button" }, "Use for new 3D");
    // Nothing starts: the statue becomes the picture on the Create page, where its settings are chosen anew. The statue is
    // put away, so that its own "Make it 3D again", which would use it as it is and draw no other side, is not the button at hand.
    fresh.onclick = once(fresh, async () => { const f = await artFile(i); if (images()) location.hash = "create"; await setPic("front", f); chosen = ""; drawStand(); about(); marks(); $("pics").scrollIntoView({ block: "center" }); toast("Only the picture is reused. Choose its settings on the left, then press the button under them."); });
    good.onclick = once(good, async () => {
      const f = new FormData();
      f.append("statue", i.id); f.append("by", $("by").value); wishes(f, !!i.sides);
      const j = await api("POST", "/jobs", f); await poll(); await pollArt(); location.hash = "create"; choose("job:" + j.id); toast("The 3D model is on its way. You can close this page.");
    });
    more.onclick = once(more, async () => { const j = await api("POST", `/pictures/${i.id}/again`, { prompt: wish.value }); await pollArt(); choose("pic:" + j.id); });
    wish.onkeydown = e => { if (e.key === "Enter") more.click(); };
    $("about").replaceChildren(h("div", { class: "statue" }, h("figure", {}, was, h("figcaption", {}, "Your picture")), h("div", {}, h("h2", {}, i.used ? t.title : "Does it look good?"), h("p", { class: "sub" }, i.used ? `The ${i.color ? "colored" : "grey"} statue of this picture.` : i.sides ? "The 3D model will look like this, seen from " + (i.sides === "front,back" ? "the front and back" : "all sides") + ". Check that every view shows the same figure." + (i.turn !== "off" ? " What your picture does not show is made up." : "") : "The 3D model will look like this statue. Check the face, the hands, and that nothing is missing."), h("div", { class: "answer" }, good, more, i.used ? fresh : ""), wish)),
      h("div", { class: "under" }, h("button", { type: "button", class: "link", onclick: () => h("a", { href: t.png, download: (t.title.slice(0, 40).trim() || "statue") + ".png" }).click() }, "Download"), h("button", { type: "button", class: "link", onclick: halt(t, true) }, "Delete"), h("span", { class: "sub" }, `${i.model}, ${span(i.finished - i.started)}`)), i.used ? "" : will(i));
  }
  // While it is being made: what it is made with, and what can be done with it later, not to be pressed yet.
  async function aboutTask(t) {
    const as = t.key, later = (...names) => names.map(n => h("button", { type: "button", class: "link", disabled: true }, n)), src = h("img", { class: "src", alt: "The picture it is made from" });
    if (t.kind === "job" || t.item.statue) shot(src, t); else src.hidden = true;
    const box = (m, extra) => $("about").replaceChildren(h("div", { class: "top" }, src, h(t.kind === "job" || t.item.statue ? "h2" : "p", { class: t.kind === "job" || t.item.statue ? "" : "prompt" }, t.title), t.kind === "job" ? [h("button", { type: "button", disabled: true }, "OBJ"), h("button", { type: "button", class: "go", disabled: true }, "Download STL")] : t.item.statue ? h("button", { type: "button", class: "go", disabled: true }, "Looks good, make it 3D") : h("button", { type: "button", class: "go", disabled: true }, "Use for 3D")),
      h("div", { class: "under" }, t.kind === "job" ? later("Cut into pieces", "Sharpness and size", "Duplicate", "Rename") : later("Download"), extra || "", h("span", { class: "sub" }, live(t) ? "Ready to use when it is done." : "It was not finished.")), m);
    if (t.kind === "pic") {
      const i = t.item, row = (a, b) => h("div", {}, h("dt", {}, a), h("dd", {}, b));
      return box(h("div", {}, i.statue ? will(i) : "", h("div", { class: "made" }, h("h3", {}, i.statue ? "The statue" : "Made with"), h("section", {}, h("dl", {}, row("Drawn by", i.model), i.statue && i.sides ? row("Views", i.sides.split(",").map(s => NAMES[s]).join(", ")) : "", row("Seed", String(i.seed)), i.statue && i.prompt ? row("Change", i.prompt) : "")))));
    }
    box("");
    let m;
    try { m = await api("GET", "/jobs/" + t.id); } catch (e) { return; }   // it just ended: the next look at the queue says so
    if (chosen !== as) return;
    if (m.of) m.params = Object.fromEntries(Object.entries(m.params).filter(([k]) => k.startsWith("parts.")));
    box(made(m), m.of ? "" : h("button", { type: "button", class: "link", onclick: () => { set(m.params); toast("Its settings are on the left now, seed included."); } }, "Use its settings"));
  }
  function aboutPic() {
    const t = tasks().find(t => t.key === chosen);
    if (!t) { $("about").replaceChildren(); return; }
    if (!t.png) return aboutTask(t);
    const i = t.item;
    if (i.statue) return aboutStatue(t);
    $("about").replaceChildren(h("div", { class: "top" }, h("p", { class: "prompt" }, t.title), h("button", { type: "button", onclick: () => h("a", { href: t.png, download: (t.title.slice(0, 40).trim() || "picture") + ".png" }).click() }, "Download"), h("button", { type: "button", onclick: tell(async () => { addFrom(await artFile(i)); location.hash = "images"; words.focus(); }) }, "Change it"),
      h("button", { type: "button", class: "go", onclick: tell(async () => { const f = await artFile(i); if (images()) location.hash = "create"; await setPic("front", f); $("pics").scrollIntoView({ block: "center" }); toast("It is the picture for the next 3D model."); }) }, "Use for 3D")),
      h("div", { class: "under" }, h("span", { class: "sub" }, `${i.model}, ${span(i.finished - i.started)}`), h("button", { type: "button", class: "link", onclick: () => { words.value = i.prompt; store.set("mk-words", i.prompt); location.hash = "images"; drawArt(); words.focus(); } }, "Use its words"), h("button", { type: "button", class: "link", onclick: halt(t, true) }, "Delete")));
  }

  // --- the model in the middle ---------------------------------------------------------------
  let viewer = null, mode = 0, load = 0;
  const note = h("div", { class: "note" }), welcome = h("div", { class: "welcome" }, h("h2", {}, "Turn a picture into something you can hold"), h("p", {}, "Add a picture. It becomes a grey statue; if you like it, it becomes a 3D model to print."));
  const MODES = [["Solid", 0], ["Triangles", 1], ["Overhangs", 2], ["Color", 3], ["Pieces", 4]];
  const modeButtons = MODES.map(([t, m]) => h("button", { type: "button", title: m === 2 ? "Marks undersides steeper than 45\u00b0, which usually need supports" : "", onclick: () => { const was = mode; seen2D(false); mode = m; if ((was > 2 || m > 2) && was !== m) open(model.id, true); else if (viewer) { viewer.mode = m; viewer.draw(); } marks(); hint(); } }, t));
  // The picture the model was made from, in the same place, one click away.
  let flat = false, flatUrl = "", flatOf = "";
  const flatImg = h("img", { class: "whole" }), flatBox = h("div", { class: "stand under", hidden: true }, flatImg), flatButton = h("button", { type: "button", title: "The picture this model was made from", onclick: () => seen2D(!flat) }, "Original picture");
  async function seen2D(on) {
    if (flat === on) return;
    flat = on; marks();
    if (!on || !model) return;
    const as = model.id + model.version;
    if (flatOf === as) return;
    const mine = opening.start(model.title);
    flatImg.removeAttribute("src");
    try {
      const blob = await opening.get(mine, url(model.id, "source", model.version));
      if (mine.signal.aborted) return;
      if (flatUrl) URL.revokeObjectURL(flatUrl);
      flatOf = as; flatImg.alt = "The picture " + model.title + " was made from"; flatImg.src = flatUrl = URL.createObjectURL(blob);
    } catch (e) { if (!mine.signal.aborted) { flat = false; marks(); toast(e.message); } }
    opening.end(mine);
  }
  // What the colours of the overhang view mean, else how to turn the model.
  function hint() {
    if (!viewer || !viewer.count) return;
    const how = matchMedia("(pointer: coarse)").matches ? "Drag to turn, pinch to zoom." : "Drag to turn, scroll to zoom, right-drag to move.";
    if (mode === 4 && model && model.parts && (model.parts.links || []).length) { note.replaceChildren(h("span", { class: "key pin" }, "loose pin"), h("span", {}, "The others are built in.")); return; }
    if (mode !== 2) { note.replaceChildren(how); return; }
    const n = viewer.prop() || { bed: 0, own: 0 };
    note.replaceChildren(...(n.bed + n.own ? [h("span", { class: "key hang" }, "overhang"), n.own ? h("span", { class: "key own" }, "support that would stand on the model") : "", n.bed ? h("span", { class: "key bed" }, "support down to the bed") : "", h("span", {}, "Only shown here, not in the STL.")] : ["Nothing here needs support."]));
  }
  const looks = ["home", "front", "right", "back", "top", "under"].map(l => h("button", { type: "button", onclick: () => viewer && viewer.look(l) }, l === "home" ? "Reset" : l[0].toUpperCase() + l.slice(1)));
  const tools = [h("div", { class: "tools" }, modeButtons, flatButton), h("div", { class: "tools look" }, looks)];
  const apart = h("input", { type: "range", min: 0, max: 100, value: 40, "aria-label": "How far the pieces are pulled apart", oninput: () => { if (viewer) { viewer.apart = apart.value / 100; viewer.draw(); } } }), pull = h("label", { class: "pull", hidden: true }, "Together", apart, "Apart"), stand = h("div", { class: "stand", hidden: true }), empty = h("div", { class: "stand", hidden: true }, h("div", { class: "nothing" }, h("h2", {}, "Say it, and it is drawn"), h("p", {}, "Or start from your own pictures and say what to change. Every picture stays on the right, ready to use for 3D.")));
  // The original stays in the corner while a model is looked at; pressed, it fills the view.
  const refImg = h("img", { alt: "The picture this model was made from" }), ref = h("button", { type: "button", class: "ref", title: "The original picture. Click to see it large.", hidden: true, onclick: () => seen2D(true) }, refImg);
  refImg.onerror = () => { ref.hidden = true; };
  function marks() {
    const making = chosen.startsWith("job:") && !images();   // the view buttons stay in sight, for later
    modeButtons.forEach((b, i) => { b.disabled = making; b.setAttribute("aria-pressed", MODES[i][1] === mode && !flat && !making); b.hidden = (MODES[i][1] === 3 && (making || !(model && model.color))) || (MODES[i][1] === 4 && (making || !cutUp(model))); });
    looks.forEach(b => { b.disabled = making; }); stand.classList.toggle("making", making);
    tools.forEach(t => { t.hidden = making ? false : !model || !!chosen || images(); }); flatButton.disabled = making; flatButton.hidden = !making && (!model || !model.source); flatButton.setAttribute("aria-pressed", flat && !making);
    ref.hidden = !model || !model.source || !!chosen || images() || flat;
    if (!ref.hidden) { const u = url(model.id, "source", model.version); if (refImg.getAttribute("src") !== u) refImg.src = u; }
    flatBox.hidden = !flat || !model || !!chosen || images(); if (flat && !making) tools[1].hidden = true; pull.hidden = !model || !!chosen || images() || flat || mode !== 4; note.hidden = !!chosen || images() || flat; empty.hidden = !images() || !!chosen; welcome.hidden = !!model || !!chosen || images();
  }
  const cutUp = m => m && m.parts && m.parts.parts;

  // Opening something shows at once, with how much has arrived: a slow phone or link must not look stuck.
  const opening = (() => {
    const title = h("b", {}), state = h("span", { class: "state" }), pct = h("span", { class: "pct" }), fill = h("i"), gauge = h("div", { class: "heat", role: "progressbar", "aria-label": "Opening", "aria-valuemin": 0, "aria-valuemax": 100 }, fill), el = h("div", { class: "opening", role: "status", hidden: true }, h("section", { class: "work" }, title, h("div", { class: "row" }, state, pct), gauge));
    const set = (what, part) => { state.textContent = what; pct.textContent = part === null ? "" : Math.round(part * 100) + "%"; gauge.classList.toggle("idle", part === null); fill.style.width = (part === null ? 100 : Math.max(2, part * 100)) + "%"; if (part === null) gauge.removeAttribute("aria-valuenow"); else gauge.setAttribute("aria-valuenow", Math.round(part * 100)); };
    let stop = null;
    const paint = () => new Promise(r => setTimeout(r, 40));   // lets the browser draw before the heavy work
    return {
      el, paint, set,
      start(name) { if (stop) stop.abort(); stop = new AbortController(); title.textContent = name; set("Opening", null); el.hidden = false; return stop; },
      end(mine) { if (mine === stop) { el.hidden = true; stop = null; } },
      stop() { if (stop) stop.abort(); stop = null; el.hidden = true; },
      async get(mine, url) {
        const r = await fetch(url, { signal: mine.signal });
        if (!r.ok) throw new Error("The server answered " + r.status + ".");
        const all = +r.headers.get("Content-Length") || 0;
        if (!r.body) return r.blob();
        const reader = r.body.getReader(), bits = [];
        for (let have = 0; ;) {
          const { done, value } = await reader.read();
          if (done) break;
          bits.push(value); have += value.length;
          if (mine === stop) set(all ? `Loading, ${(have / 1048576).toFixed(1)} of ${(all / 1048576).toFixed(1)} MB` : `Loading, ${(have / 1048576).toFixed(1)} MB`, all ? Math.min(1, have / all) : null);
        }
        return new Blob(bits, { type: r.headers.get("Content-Type") || "" });
      } };
  })();
  let artUrl = "";   // the picture in the middle
  async function openPicture(t) {
    const as = t.key, mine = opening.start(t.title), img = h("img", { class: "whole", alt: t.title });
    stand.replaceChildren();
    try {
      const blob = await opening.get(mine, t.png);
      if (mine.signal.aborted) return;
      opening.set("Preparing", null);
      if (artUrl) URL.revokeObjectURL(artUrl);
      img.src = artUrl = URL.createObjectURL(blob);
      await img.decode().catch(() => {});
      if (!mine.signal.aborted && chosen === as) stand.replaceChildren(img);
    } catch (e) {
      if (!mine.signal.aborted && chosen === as) stand.replaceChildren(h("section", { class: "work" }, h("b", {}, "This picture could not be loaded"), h("p", { class: "err" }, e.message), h("button", { type: "button", onclick: () => openPicture(t) }, "Try again")));
    }
    opening.end(mine);
  }

  async function open(id, keep) {
    const turn = ++load, mine = opening.start((document.querySelector(`.card[data-id="${CSS.escape(id)}"]`) || { title: "3D model" }).title);
    let m;
    try { m = await api("GET", "/models/" + encodeURIComponent(id)); } catch (e) { opening.end(mine); toast(e.message); return; }
    if (turn !== load || mine.signal.aborted) return;
    chosen = ""; flat = false; drawStand();
    // The same view stays only for the same thing: another size needs another distance, and new pieces are shown.
    const same = model && model.id === m.id, bits = x => JSON.stringify(cutUp(x) ? x.parts : 0);
    if (cutUp(m) && (!keep || !same || bits(model) !== bits(m))) mode = 4;
    if (!same || !m.stats || !model.stats || Math.abs(m.stats.size[2] / model.stats.size[2] - 1) > 0.02) keep = false;
    if ((!m.color && mode === 3) || (!cutUp(m) && mode === 4)) mode = 0;
    model = m; marks(); about(); markModels();
    if (!viewer) { note.textContent = "Models cannot be shown in this browser."; opening.end(mine); return; }
    note.textContent = "Loading\u2026";
    try {
      const color = mode === 3, buf = await (await opening.get(mine, url(id, mode === 4 ? "assembled" : color ? "glb" : "stl", m.version))).arrayBuffer();
      if (turn !== load || mine.signal.aborted) return;
      opening.set("Preparing", null);
      await opening.paint();
      const base = m.params && m.params["print.base"] !== "none" && m.params["print.base_height"] ? +m.params["print.base_height"] : 0, mesh = color ? await MeshView.readGlb(buf) : MeshView.readStl(buf, mode === 4);
      if (turn !== load) return;
      viewer.bed = [+info.view.bed_x, +info.view.bed_y, +info.view.bed_z];
      viewer.mode = mode;
      viewer.show(mesh, color && m.stats ? [0, 0, m.stats.size[2] - base] : null, keep, color && Array.isArray(m.upright) ? m.upright : null);
      if (mode === 4) { viewer.links = m.parts.links || []; viewer.away = Object.fromEntries(m.parts.parts.map(p => [p.n, p.away])); viewer.apart = apart.value / 100; viewer.draw(); }
      viewer.canvas.setAttribute("aria-label", "3D view of " + m.title);
      hint();
    } catch (e) { if (!mine.signal.aborted) note.textContent = "This model could not be shown. " + e.message; }
    opening.end(mine);
  }

  // The pieces of a cut model: what each one is, how it holds, and its file.
  const parted = m => m.parts_error ? h("p", { class: "warn" }, "Not cut into pieces. " + m.parts_error) : !cutUp(m) ? "" : h("ol", { class: "bits-list" }, m.parts.parts.map(p => {
    const show = n => () => { if (viewer && mode === 4) { viewer.only = n; viewer.draw(); } }, kinds = p.joints.reduce((a, j) => { const k = (j.grown ? "built-in" : "loose") + "|" + (j.snaps === false ? "no click" : j.snaps ? "click" : ""); a[k] = (a[k] || 0) + j.pins; return a; }, {}),
      holds = Object.entries(kinds).map(([k, n]) => { const [t, c] = k.split("|"); return `${n} ${t} pin${n > 1 ? "s" : ""}${c === "click" ? (n > 1 ? " that click" : " that clicks") : c ? ", " + c : ""}`; }).join("; ");
    return h("li", {}, h("button", { type: "button", title: "Download this piece", onmouseenter: show(p.n), onmouseleave: show(0), onfocus: show(p.n), onblur: show(0), onclick: () => h("a", { href: `${url(m.id, "part")}?n=${p.n}&download`, download: "" }).click() },
      h("i", { style: `background:${MeshView.PIECES[(p.n - 1) % MeshView.PIECES.length]}` }), h("b", {}, p.n), h("span", {}, p.size.map(v => nice(v)).join(" \u00d7 ") + " mm", h("small", {}, p.glue ? "glue it on" : holds || "the others go onto it"))));
  }), m.parts.test ? h("li", {}, h("button", { type: "button", title: "Five holes with five gaps, and two pins. The tightest that clicks and holds is right for your printer.", onclick: () => h("a", { href: `${url(m.id, "part")}?n=100&download`, download: "" }).click() }, h("b", {}, "?"), h("span", {}, "Snap test", h("small", {}, "print this first")))) : "");
  // What a cut of this model starts from: its last one, or the colours it was marked with since.
  function cutValues(m) {
    const v = {};
    for (const p of schema.params) if (p.key.startsWith("parts.") && (p.tags || []).includes("generate")) v[p.key] = (m.params || {})[p.key] || schema.values[p.key];
    if (m.marked && !m.marked.done) { v["parts.list"] = /^(normal|many)$/.test(m.marked.key) ? "" : m.marked.key; v["parts.cut"] = m.marked.cut; v["parts.paint"] = "on"; }
    if (v["parts.cut"] === "off") v["parts.cut"] = "normal";
    return v;
  }
  const cutSend = async (id, v, first) => { const j = await api("POST", `/models/${encodeURIComponent(id)}/cut`, { ...v, "parts.first": first ? "on" : "off" }); await poll(); choose("job:" + j.id); toast(first ? "In the queue. The model shows here in its colours, for you to look at before it is cut." : "In the queue. The pieces open here when they are ready."); };
  function cutNow() {
    const v = cutValues(model), ps = schema.params.filter(p => p.key in v && p.key !== "parts.first"), rows = [], id = model.id;
    let kit = null;
    const body = h("div", { class: "ix-kit" }, h("p", { class: "sub" }, "The whole model stays. Its pieces are added beside it."), ps.map(p => {
      if (p.key === "parts.list") {
        kit = piecesEdit(v[p.key], v["parts.cut"], x => { v[p.key] = x; });
        const el = h("div", { class: "field" }, h("div", { class: "name" }, h("label", {}, p.label)), h("p", { class: "sub" }, KIT), kit.el);
        rows.push(() => { el.hidden = v["parts.paint"] !== "on"; });
        return el;
      }
      const q = p.key === "parts.cut" ? { ...p, options: p.options.filter(o => o.value !== "off") } : p, c = control(q, v[p.key], x => { v[p.key] = x; if (p.key === "parts.cut" && kit && !v["parts.list"]) kit.set("", x); rows.forEach(r => r()); }), err = h("p", { class: "err" });
      rows.push(() => { err.textContent = fault(q, v[p.key]); });
      return h("div", { class: "field" }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label)), c.el, err);
    }));
    rows.forEach(r => r());
    dialog("Cut into pieces", body, "Show me the parts first", () => cutSend(id, v, v["parts.paint"] === "on"), false, { name: "Cut at once", run: () => cutSend(id, v, false) });
  }
  // The model in the colours of its pieces, as the picture model marked them: to look at before the cut, and to put right in words.
  function marked(m) {
    const k = m.marked;
    if (!k || !k.list) return "";
    const src = url(m.id, "map", `${m.version}-${k.tries}-${k.use || 0}`), id = m.id, v = cutValues(m), same = { ...v, "parts.list": /^(normal|many)$/.test(k.key) ? "" : k.key, "parts.cut": k.cut || v["parts.cut"], "parts.paint": "on" };
    const large = () => dialog("The parts, as they are marked", h("img", { class: "map-large", src, alt: "The model from four sides, each piece in its colour" }), "", null, true);
    const legend = h("ul", { class: "legend" }, rowsOf(k.list).map(r => h("li", {}, h("i", { style: `background:${paintOf(r.color)}` }), r.words)));
    const picture = h("button", { type: "button", class: "map", title: "Click to see it large", onclick: large }, h("img", { src, alt: "The model from four sides, each piece in its colour", loading: "lazy" }));
    if (k.done) return h("details", { class: "marked" }, h("summary", {}, "How its parts were marked"), h("div", { class: "pair" }, picture, legend));
    // Painting it again does not throw the earlier ones away: the last few stay, to pick the best of.
    const pick = n => tell(async () => { await api("POST", `/models/${encodeURIComponent(id)}/map`, { use: n }); await poll(); await open(id); });
    const tries = (k.kept || []).length < 2 ? "" : h("div", { class: "tries" }, h("p", { class: "sub" }, "Painted more than once. Pick the one that is right:"),
      h("ul", {}, k.kept.map((n, i) => h("li", {}, h("button", { type: "button", class: "try", "aria-pressed": String(n === k.use), title: n === k.use ? "The cut follows this one" : "Cut by this one", onclick: n === k.use ? null : pick(n) },
        h("img", { src: `/api/models/${encodeURIComponent(id)}/map?n=${n}&v=${m.version}`, alt: `Painting ${i + 1}`, loading: "lazy" }))))));
    return h("section", { class: "marked", "aria-label": "The parts, marked in colours" }, h("h3", {}, "Are these the right pieces?"),
      h("p", { class: "sub" }, "Each colour becomes one piece. Nothing is cut yet."), h("div", { class: "pair" }, picture, legend), tries,
      h("div", { class: "acts" }, h("button", { type: "button", class: "go", onclick: tell(() => cutSend(id, same, false)) }, "Cut it like this"),
        h("button", { type: "button", onclick: cutNow }, "Change the pieces"), h("button", { type: "button", class: "link", title: "The same pieces, painted once more: it may come out better", onclick: tell(() => cutSend(id, same, true)) }, "Paint it again")));
  }

  // Everything a model was made with: written below it, those without effect left out.
  // What the 3D model of a statue will be made with: the settings on the left, until it is approved.
  function will(i) {
    const n = i.sides && several() ? i.sides.split(",").length : 1, el = made({ views: n, params: Object.fromEntries(Object.entries(values).map(([k, v]) => [k, k === "image.statue" ? "on" : k === "image.turn" ? i.turn : k === "image.base" ? (i.base ? "on" : "off") : k === "texture.enabled" ? (i.color ? v : "off") : k === "image.stages" && n > 1 && get("shape.model") === "trellis" && v === schema.values[k] ? "shape,tex" : v])) }, "The 3D model will use", "Change these on the left until you press \u201cLooks good\u201d.");
    el.id = "will"; el.now = i;
    return el;
  }
  function made(m, title, more) {
    if (!m.params) return "";
    const get = k => k in m.params ? m.params[k] : (schema.values[k] || ""), used = schema.params.filter(p => p.key in m.params && active(p, get, params) && !(/^image\.(blend|yaw|stages)$/.test(p.key) && !(m.views > 1)));
    const say = p => { const v = m.params[p.key], o = (p.options || []).find(o => o.value === v); return p.key === "shape.model" ? `${aiName(v)} (${REAL[v] || v})` : o ? o.label : p.type === "switch" ? (v === "on" ? "On" : "Off") : p.key === "shape.seed" ? v : (isNaN(+v) || v === "" ? v : (+v).toLocaleString("en", { maximumFractionDigits: 4 })) + (p.unit ? " " + p.unit : ""); };
    const row = (t, v) => h("div", {}, h("dt", {}, t), h("dd", {}, v));
    return h("div", { class: "made" }, h("h3", {}, title || "Made with"), more ? h("p", { class: "sub" }, more) : "", schema.sections.map(s => { const mine = used.filter(p => p.key.startsWith(s.id + ".")); return mine.length ? h("section", {}, h("h4", {}, s.title), h("dl", {}, s.id === "image" && m.views ? row("Pictures", m.views) : "", mine.map(p => row(p.label, say(p))), s.id === "shape" && m.weights ? row("Files", m.weights) : "")) : ""; }));
  }

  function about() {
    drawBring();
    if (chosen || images()) return aboutPic();
    const m = model, s = m && m.stats;
    if (!m) { $("about").replaceChildren(); return; }
    const facts = [], add = (t, v, c) => facts.push(h("div", {}, h("dt", {}, t), h("dd", { class: c }, v)));
    if (s) {
      add("Size", s.size.map(v => nice(v)).join(" \u00d7 ") + " mm");
      if (s.size.some((v, i) => v > +info.view["bed_" + "xyz"[i]])) add("Bed", "larger than the printer", "warn");
      add("Triangles", nice(s.triangles));
      add("Surface", s.watertight ? "watertight" : `${nice(s.open_edges + s.bad_edges)} faulty edges`, s.watertight ? "good" : "warn");
      if (s.watertight) add("Solid weight", nice(s.volume * info.view.density) + " g");
      if (s.pieces > 1) add("Separate shells", nice(s.pieces));
    }
    if (m.seconds) add("Made in", span(m.seconds));
    if (m.by) add("By", m.by);
    const get2 = (k, t) => h("button", { type: "button", class: k === "stl" ? "go" : "", onclick: () => { h("a", { href: url(m.id, k) + "?download", download: "" }).click(); } }, t);
    const may = info.anyone_deletes || host();
    $("about").replaceChildren(h("div", { class: "top" }, m.source ? h("img", { class: "src", src: url(m.id, "source", m.version), alt: "The picture it was made from" }) : "", h("h2", {}, m.title), m.color ? get2("glb", "GLB with color") : "", get2("obj", "OBJ"), cutUp(m) ? h("button", { type: "button", onclick: () => get2("stl").click() }, "Whole STL") : get2("stl", "Download STL"), cutUp(m) ? h("button", { type: "button", class: "go", onclick: () => h("a", { href: url(m.id, "parts"), download: "" }).click() }, "Download pieces") : ""), info.splitter ? marked(m) : "", parted(m),
      h("dl", { class: "facts" }, facts),
      h("div", { class: "under" }, info.splitter ? h("button", { type: "button", class: "link", onclick: cutNow }, cutUp(m) ? "Cut it again" : "Cut into pieces") : "", m.shape ? h("button", { type: "button", class: "link", onclick: resize }, "Sharpness and size") : "", m.params && m.params["shape.model"] ? h("button", { type: "button", class: "link", onclick: () => { set(m.params); toast("Its settings are on the left now, seed included."); } }, "Use its settings") : "",
        h("button", { type: "button", class: "link", title: "Another one just like it, whose sharpness starts at \u201cAs made\u201d", onclick: duplicate }, "Duplicate"), may ? h("button", { type: "button", class: "link", onclick: rename }, "Rename") : "", may ? h("button", { type: "button", class: "link", onclick: () => remove(model) }, "Delete") : ""), made(m));
  }
  function dialog(title, body, action, run, wide, also, says) {
    const d = h("dialog", { class: wide ? "wide" : "" }), err = h("p", { class: "bad" });
    // While it works, the window says so and takes no second click; quick things finish before anything shows.
    const doing = h("span"), since = h("span"), bar = h("div", { class: "doing", role: "status", hidden: true }, h("div", {}, doing, since), h("div", { class: "heat idle" }, h("i"))), inside = h("div", {}, body), end = h("div", { class: "end" });
    const rest = on => { bar.hidden = !on; end.hidden = inside.inert = on; };
    let busy = false;
    const act = (what, says) => async e => {
      if (e) e.preventDefault();
      if (busy) return;
      busy = true; err.textContent = "";
      const start = Date.now();
      const show = setTimeout(() => { doing.textContent = says || "Working\u2026"; rest(true); bar.scrollIntoView({ block: "nearest" }); }, 250), tick = setInterval(() => { since.textContent = Math.floor((Date.now() - start) / 1000) + " s"; }, 250);
      try { await what(); d.close(); } catch (x) { err.textContent = x.message; }
      clearTimeout(show); clearInterval(tick); rest(false); since.textContent = ""; busy = false;
    }, go = act(run, says);
    end.append(h("button", { type: "button", onclick: () => d.close() }, action ? "Cancel" : "Close"), also ? h("button", { type: "button", onclick: act(also.run, also.says) }, also.name) : "", action ? h("button", { class: "go" }, action) : "");
    d.append(h("form", { onsubmit: go }, h("h2", {}, title), inside, err, bar, end));
    d.addEventListener("cancel", e => { if (busy) e.preventDefault(); });   // Escape
    d.addEventListener("close", () => d.remove()); document.body.append(d); d.showModal();
  }
  let copying = false;
  const duplicate = tell(async () => {
    if (copying) return;
    copying = true;
    const mine = opening.start(model.title);
    opening.set("Making a copy", null);
    try { const r = await api("POST", `/models/${encodeURIComponent(model.id)}/copy`, { title: model.title.slice(0, 74) + " copy" }); await models(); await open(r.id); toast(`Saved as ${r.title}.`); } finally { copying = false; opening.end(mine); }
  });
  function rename() { const f = h("input", { type: "text", value: model.title, maxLength: 80, "aria-label": "New name" }); dialog("Rename the model", f, "Rename", async () => { model = await api("POST", `/models/${encodeURIComponent(model.id)}/rename`, { title: f.value }); about(); models(); }); }
  // The bin is on every model. Where "Anyone may delete and rename models" is off, whoever may change the settings switches it
  // on from here, told so; with a settings password that was not entered, the way leads to the Settings page.
  function remove(m) {
    const may = info.anyone_deletes || host();
    if (!may && !info.admin) return dialog("Deleting needs the settings password", h("p", {}, "Enter it on the Settings page, then delete the model."), "Open Settings", async () => { location.hash = "settings"; });
    dialog(`Delete ${m.title}?`, h("div", {}, h("p", {}, "It moves to the .trash folder on the server, where it can be brought back by hand."),
      may ? "" : h("p", {}, "Deleting is switched off on this server. This also switches on \u201cAnyone may delete and rename models\u201d in Settings, for everyone.")), may ? "Delete" : "Switch on and delete", async () => {
      if (!may) { await api("PUT", "/settings", { changes: { "access.anyone_deletes": { to: "on" } } }); await getInfo(); }
      await api("DELETE", "/models/" + encodeURIComponent(m.id));
      if (model && model.id === m.id) { model = null; load++; if (viewer) viewer.clear(); note.textContent = ""; }
      about(); marks(); models();
    });
  }
  function resize() {
    const v = { ...model.params };
    if (!("print.size" in v) && model.stats) Object.assign(v, { "print.size": String(Math.round(model.stats.size[2] * 100) / 100), "print.axis": "height", "print.base": "none" });   // an STL that was added: as it came
    const ps = schema.params.filter(p => p.key.startsWith("print.")).sort((a, b) => (b.key === "print.sharp") - (a.key === "print.sharp")), rows = [], show = () => rows.forEach(r => r());
    for (const p of ps) if (v[p.key] === undefined) v[p.key] = p.key === "print.sharp" ? "0" : schema.values[p.key];   // made before this setting existed
    // Smoother, sharper or another size is for everyone, as a new model beside this one. Writing this one again is for those who may change finished models.
    const may = info.anyone_deletes || host();
    const body = h("div", { class: "ix-kit" }, h("p", { class: "sub" }, may ? "Write it again changes this model, and you can always change it back. Save as new keeps this one and adds another, whose sharpness starts at \u201cAs made\u201d." : "Save as new keeps this model as it is and adds another one, smoother, sharper or of another size."), ps.map(p => {
      const c = knob(p, v[p.key], x => { v[p.key] = x; show(); }), err = h("p", { class: "err" }), el = h("div", { class: "field" }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label)), c.el, err);
      rows.push(() => { el.hidden = !active(p, k => v[k] || "", params); err.textContent = el.hidden ? "" : fault(p, v[p.key]); });
      return el;
    }));
    show();
    const now = () => Object.fromEntries(ps.map(p => [p.key, v[p.key]])), id = model.id, name = model.title;
    const also = { name: "Save as new", says: "Making the new model\u2026", run: async () => {
      const s = +v["print.sharp"], r = await api("POST", `/models/${encodeURIComponent(id)}/copy`, { ...now(), title: (name.slice(0, 68) + (s < 0 ? ` smooth ${-s}` : s > 0 ? ` sharp ${s}` : " new")) });
      await models(); await open(r.id); toast(`Saved as ${r.title}.`);
    } };
    if (!may) return dialog("Sharpness, size and base", body, also.name, also.run, false, null, also.says);
    dialog("Sharpness, size and base", body, "Write it again", async () => { const r = await api("POST", `/models/${encodeURIComponent(id)}/print`, now()); await open(model.id); models(); if (r.cutting) { await poll(); toast("The pieces are cut again at the new size."); } }, false, also, "Writing the model again\u2026");
  }

  // --- finished models -----------------------------------------------------------------------
  let find = "", filter = "", page = 1, shown = "";
  const FILTERS = [["", "All"], ["pictures", "Pictures"], ["models", "3D models"], ["color", "Color"], ["tight", "Watertight"]], setFilter = v => { filter = v; page = 1; drawShelf(); models(); };
  const filterButtons = FILTERS.map(([v, t]) => h("button", { type: "button", onclick: () => setFilter(v) }, t));
  function markModels() { $("cards").querySelectorAll("button.card").forEach(b => { if (chosen ? b.dataset.key === chosen : model && b.dataset.id === model.id) b.setAttribute("aria-current", "true"); else b.removeAttribute("aria-current"); }); }
  const models = tell(async () => {
    filterButtons.forEach((b, i) => b.setAttribute("aria-pressed", FILTERS[i][0] === filter));
    const r = await api("GET", `/models?q=${encodeURIComponent(find)}&filter=${filter === "models" || filter === "pictures" ? "" : filter}&page=${page}&per=${info.view.per_page || 24}`);
    page = r.page;
    const key = JSON.stringify([r.items.map(m => [m.id, m.version]), r.pages, r.page]);
    if (key !== shown) {
      shown = key;
      $("models").replaceChildren(...r.items.map(m => h("li", {}, h("button", { type: "button", class: "card", "data-id": m.id, title: m.title, onclick: () => open(m.id) }, h("img", { src: url(m.id, "thumb", m.version), alt: "", loading: "lazy" }), h("b", {}, m.title), h("small", {}, (m.stats ? nice(m.stats.size[2]) + " mm tall" : "") + (cutUp(m) ? `, ${m.parts.parts.length} pieces` : ""))), h("button", { type: "button", class: "ico bin", title: "Delete", "aria-label": "Delete " + m.title, onclick: () => remove(m) }))), r.items.length ? "" : h("li", { class: "none" }, find || filter ? "Nothing matches." : "Finished models are kept here."));
      $("pages").replaceChildren(...(r.pages > 1 ? [h("button", { type: "button", disabled: page < 2, "aria-label": "Newer", onclick: () => { page--; models(); } }, "\u2039"), `${page} of ${r.pages}`, h("button", { type: "button", disabled: page >= r.pages, "aria-label": "Older", onclick: () => { page++; models(); } }, "\u203a")] : []));
    }
    markModels();
    return r;
  });
  let findTimer;
  $("find").oninput = () => { clearTimeout(findTimer); findTimer = setTimeout(() => { find = $("find").value; page = 1; drawShelf(); models(); }, 200); };
  $("add").onclick = () => $("add-file").click();
  $("add-file").onchange = tell(async () => { const f = $("add-file").files[0]; $("add-file").value = ""; if (f) await addStl(f); });

  // --- queue ---------------------------------------------------------------------------------
  let seen = null;
  const what = j => [j.ai && j.ai !== "trellis" ? aiName(j.ai) : "", j.detail, j.steps + " steps", j.color ? "color" : "", j.views > 1 ? j.views + " sides" : "", j.by ? "by " + j.by : ""].filter(Boolean).join(", ");
  // What sort of task it is, in words anybody knows.
  const sort = t => t.statue === undefined ? (t.of ? (t.first ? "Parts marked in colours" : "Cut into pieces") : t.cut ? "3D model, cut into pieces" : "3D model") : t.statue ? (t.color ? "Colored statue" : "Grey statue") + (t.sides ? `, ${t.sides} views` : "") : t.from ? "Changed picture" : "Picture from words";
  const tag = t => h("span", { class: "sort " + (t.statue === undefined ? t.of ? "cut" : "solid" : t.statue ? "clay" : "") }, sort(t));
  const called = t => t.name ? t.name + (t.mine ? " (yours)" : "") : t.mine ? "Yours" : "Somebody else\u2019s";
  const dropPic = (p, t, link) => h("button", { type: "button", class: link ? "link" : "", onclick: tell(async () => { await api("DELETE", "/pictures/" + p.id); await poll(); pollArt(); }) }, t);
  const host = () => info.admin && (info.password || ["localhost", "127.0.0.1", "[::1]"].includes(location.hostname));
  const drop1 = (j, t) => h("button", { type: "button", onclick: tell(async () => { await api("DELETE", "/jobs/" + j.id); await poll(); }) }, t);
  function drawQueue() {
    const q = queue, r = q.running.find(j => j.mine) || q.running[0], mine = q.waiting.filter(j => j.mine), drawing = q.pictures.filter(p => p.state === "running"), next = q.pictures.filter(p => p.state === "waiting"), n = q.waiting.length + q.running.length + q.pictures.length, pic = drawing.find(p => p.mine), after = next.findIndex(p => p.mine);
    $("queue-count").textContent = n; $("queue-count").hidden = !n;
    $("mini").replaceChildren(...(r && r.mine ? [h("b", {}, r.name), ` ${Math.round(r.progress * 100)}%, ${r.stage.toLowerCase()}` + (r.left !== undefined ? `, about ${span(r.left)} left` : "")]
      : pic ? [h("b", {}, pic.name || "Your picture"), ` ${Math.round(pic.progress * 100)}%, ${sort(pic).toLowerCase()}`]
      : after >= 0 ? [h("b", {}, next[after].name || "Your picture"), after ? ` is number ${after + 1} in line` : " is next"]
      : mine.length ? [h("b", {}, mine[0].name), mine[0].position === 1 ? " is next" : ` is number ${mine[0].position} in line`, mine[0].starts_in !== undefined ? `, starts in about ${span(mine[0].starts_in)}` : ""]
      : q.running.length > 1 ? [`Making ${q.running.length} models`] : r ? [`Making ${r.name}, ${Math.round(r.progress * 100)}%`] : []));
    if ($("page-queue").hidden) return;
    const old = document.activeElement && document.activeElement.dataset.k;
    $("page-queue").replaceChildren(h("div", {},
      drawing.map(p => h("div", { class: "now" + (p.mine ? " mine" : "") }, tag(p), h("div", { class: "head" }, h("h2", {}, called(p)), h("span", { class: "sub" }, p.takes > p.elapsed ? `about ${span(p.takes - p.elapsed)} left` : p.takes ? "almost there, longer than usual" : "no estimate yet")),
        h("div", { class: "heat", role: "progressbar", "aria-label": "Progress", "aria-valuenow": Math.round(p.progress * 100), "aria-valuemin": 0, "aria-valuemax": 100 }, h("i", { style: `width:${p.progress * 100}%` })),
        h("div", { class: "head" }, h("span", {}, `${p.stage || "Starting"}, ${Math.round(p.progress * 100)}%`), h("span", { class: "sub" }, `running for ${span(p.elapsed)} `, p.mine ? dropPic(p, "Stop", true) : "")))),
      q.running.length ? q.running.map(r => h("div", { class: "now" + (r.mine ? " mine" : "") }, tag(r), h("div", { class: "head" }, h("h2", {}, r.name + (r.mine ? " (yours)" : "")), h("span", { class: "sub" }, r.left !== undefined ? `about ${span(r.left)} left` : "no estimate yet")),
        h("div", { class: "heat", role: "progressbar", "aria-label": "Progress", "aria-valuenow": Math.round(r.progress * 100), "aria-valuemin": 0, "aria-valuemax": 100 }, h("i", { style: `width:${r.progress * 100}%` })),
        h("div", { class: "head" }, h("span", {}, `${r.stage}, ${Math.round(r.progress * 100)}%`), h("span", { class: "sub" }, `${what(r)}, running for ${span(r.elapsed)} `, r.mine || host() ? h("button", { type: "button", class: "link", onclick: tell(async () => { await api("DELETE", "/jobs/" + r.id); await poll(); }) }, "Stop") : ""))))
        : drawing.length && !q.paused ? "" : h("div", { class: "now" }, h("h2", {}, q.paused ? "3D models are paused" : "Nothing is being made"), h("p", { class: "sub" }, q.paused ? "They are kept and start when the queue is resumed in Settings. Pictures and statues go on." : "A request sent now starts at once.")),
      h("p", { class: "sub" }, q.concurrent > 1 ? `This server makes up to ${q.concurrent} models at the same time.` : "This server makes one model at a time.", host() ? [" ", h("a", { href: "#settings" }, "Change it in Settings, Queue")] : ""),
      h("h3", {}, next.length + q.waiting.length ? `Waiting (${next.length + q.waiting.length})` : "Nobody is waiting"),
      h("ol", { class: "line" }, next.map((p, k) => h("li", { class: p.mine ? "mine" : "" }, h("span", { class: "n" }, k + 1), h("span", {}, tag(p), h("b", {}, called(p))), h("span", { class: "when" }), h("span", { class: "acts" }, p.mine ? dropPic(p, "Cancel") : ""))), q.waiting.map(j => h("li", { class: j.mine ? "mine" : "" }, h("span", { class: "n" }, j.position), h("span", {}, tag(j), h("b", {}, j.name + (j.mine ? " (yours)" : "")), h("small", {}, what(j))),
        h("span", { class: "when" }, j.starts_in === undefined ? "" : j.position === 1 && j.starts_in < 5 ? "starting" : `starts in ${span(j.starts_in)}`, j.ready_in !== undefined ? h("small", {}, `ready in ${span(j.ready_in)}`) : ""),
        h("span", { class: "acts" }, host() && j.last > 1 ? h("button", { type: "button", onclick: tell(async () => { await api("POST", `/jobs/${j.id}/first`); await poll(); }) }, "Make next") : "", j.mine || host() ? drop1(j, "Cancel") : "")))),
      q.recent.length ? h("h3", {}, "Finished") : "",
      h("ul", { class: "line" }, q.recent.map(j => h("li", {}, h("span", { class: "n " + (j.state === "done" ? "good" : j.state === "failed" ? "bad" : "") }, j.state === "done" ? "\u2713" : j.state === "failed" ? "!" : "\u2013"),
        h("span", {}, tag(j), h("b", {}, j.name), h("small", { class: j.state === "failed" ? "bad" : "" }, j.state === "failed" ? j.error : j.state === "cancelled" ? "Cancelled" : `${what(j)}, took ${span(j.finished - j.started)}`)), h("time", { class: "sub" }, new Date(j.finished * 1000).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" })),
        h("span", { class: "acts" }, j.state === "done" ? h("button", { type: "button", onclick: () => { location.hash = "create"; open(j.model); } }, "Show") : "", h("button", { type: "button", "data-k": "log" + j.id, onclick: tell(async () => { const t = await fetch(`/api/jobs/${j.id}/log`); dialog("Engine log: " + j.name, h("div", { class: "log" }, t.ok ? await t.text() : "There is no log."), null, () => {}, true); }) }, "Log"), j.mine || host() ? drop1(j, "Clear") : ""))))));
    if (old) { const b = document.querySelector(`[data-k="${CSS.escape(old)}"]`); if (b) b.focus(); }
  }
  // Which AI model is at work, always in view, and a panel when that changes or one has arrived.
  let ai = null;
  async function use(t) { await api("POST", "/weights", { use: t.id }); await getInfo(); await getSchema(); if (editor) editor.reload(); if (!$("page-model").hidden) await drawWeights(); await poll(); }
  function news(title, words, t) {
    const close = () => $("news").replaceChildren();
    $("news").replaceChildren(h("section", { class: "ix-kit" }, h("h2", {}, h("i", {}), title), h("p", {}, words), h("div", {}, t ? h("button", { type: "button", class: "go", onclick: tell(async () => { close(); await use(t); }) }, "Use it") : "", h("button", { type: "button", onclick: close }, t ? "Not now" : "OK"))));
  }
  function drawAi(now) {
    const was = ai, has = (a, id) => a.types.some(t => t.id === id);
    ai = now;
    $("ai").hidden = false;
    $("ai").classList.toggle("on", now.online);
    $("ai").replaceChildren(h("i", {}), h("span", {}, now.online ? "AI ready" : "AI not ready"));
    $("ai").title = now.label;
    if (!was) return;
    if ((now.id !== was.id || now.types.length !== was.types.length) && !$("page-model").hidden) drawWeights();
    if (now.online && (now.id !== was.id || !was.online)) return news(`${now.label} is online`, "New models are made with it from now on. Ones already being made finish with the type they started with.");
    const fresh = now.types.find(t => t.id !== now.id && !has(was, t.id));
    if (fresh) news(`${fresh.label} has arrived`, `It is complete on the server and ready to use. ${now.label} is in use now.`, fresh);
  }
  // How full the graphics chip and the memory are, top right, and who holds what when the mouse is over it.
  function drawMem(m) {
    const was = JSON.stringify(room);
    room = m.room || null;
    if (JSON.stringify(room) !== was) { if (schema) refresh(); if (was !== "null" && !$("page-model").hidden) drawWeights(); }
    const named = list => { const n = {}; return list.map(p => { n[p.kind] = (n[p.kind] || 0) + 1; return { c: p.kind, t: (p.kind === "picture" ? "Picture model" : "3D model being made") + (n[p.kind] > 1 ? ` (${n[p.kind]})` : ""), b: p.bytes }; }); };
    // What the work may take when all that is allowed runs at once. Pictures and 3D models take turns on the chip, so it is the larger of the two.
    const plan = m.plan || {}, pic = plan.pictures || {}, sh = plan.shapes || {}, tiny = 50 * 2 ** 20;
    const drawing = (pic.copies || 0) * (pic.each || 0), stays = sh.kept === undefined ? pic.kept || 0 : sh.kept, making = sh.each ? stays + sh.jobs * sh.each : 0;
    const ours = m.chip ? m.chip.parts.reduce((t, p) => t + p.bytes, 0) : 0, reserve = m.chip ? Math.max(0, Math.max(drawing, making) - ours) : 0;
    const kindOf = k => { const w = k.split("-"), color = w[w.length - 1] === "color", ai = w.slice(1, color ? -1 : undefined).join("-"); return [ai ? aiName(ai) : "", "grid " + w[0], color ? "color" : ""].filter(Boolean).join(", "); };
    const why = !m.chip || !drawing ? [] : [
      pic.copies > 1 ? `${pic.copies} pictures drawn at once: ${gib(drawing)} GB` : `A picture being drawn: ${gib(drawing)} GB`,
      sh.each ? `${sh.jobs > 1 ? sh.jobs + " 3D models made at once" : "A 3D model being made"} (${kindOf(sh.kind)}): ${gib(making)} GB` + (stays ? ", the picture model kept beside" : pic.kept ? ", without the picture model, which leaves the memory meanwhile" : "") : "3D models: not measured yet, the next one made here is"];
    const all = [];
    if (m.chip) {
      const c = m.chip, short = reserve - c.free;
      all.push({ short: "GPU", title: "Graphics chip (GPU)", used: c.used, total: c.total, reserve: Math.min(reserve, c.free), rows: [...named(c.parts), { c: "other", t: "Other programs", b: c.other }, { c: "held", t: "Reserved for work", b: Math.min(reserve, c.free), why }, { c: "free", t: "Free", b: Math.max(0, c.free - reserve), keep: true }],
        warn: short > tiny ? `All of it at once needs ${gib(short)} GB more than this chip has. Fewer at the same time would fit.` : "" });
    }
    if (m.ram) {
      const r = m.ram, shared = r.chip >= tiny, want = shared ? Math.min(reserve, r.kept + r.free) : 0, fromFree = Math.min(want, r.free);
      all.push({ short: "RAM", title: "Memory (RAM)", used: r.used, total: r.total, reserve: want, rows: [{ c: "chip", t: "Held by the graphics chip", b: r.chip }, ...named(r.parts), { c: "other", t: "Other programs", b: r.other }, { c: "held", t: "Reserved for work on the chip", b: want }, { c: "kept", t: "Files kept ready", b: r.kept - (want - fromFree) }, { c: "free", t: "Free", b: r.free - fromFree, keep: true }] });
    }
    $("mem").hidden = !all.length;
    if (!all.length) return;
    for (const a of all) a.rows = a.rows.filter(r => r.keep || r.b >= tiny);
    const share = (a, b) => Math.min(100, b / a.total * 100);
    $("mem").replaceChildren(...all.map(a => h("span", { class: a.used >= a.total * 0.9 ? "full" : "" }, a.short, h("i", {}, h("b", { style: `width:${share(a, a.used)}%` }), h("u", { style: `width:${share(a, a.reserve)}%` })), h("small", { class: "long" }, `${gib(a.used)} of ${gib(a.total)} GB`), h("small", { class: "short" }, Math.round(a.used / a.total * 100) + "%"))));
    $("mem").setAttribute("aria-label", all.map(a => `${a.title}: ${gib(a.used)} of ${gib(a.total)} GB in use` + (a.reserve >= tiny ? `, ${gib(a.reserve)} GB reserved for work` : "")).join(". "));
    $("mem-box").replaceChildren(...all.map(a => h("section", {}, h("h3", {}, a.title, h("small", {}, `${gib(a.used)} of ${gib(a.total)} GB in use`)),
      h("div", { class: "lay", "aria-hidden": "true" }, a.rows.map(r => h("i", { class: "c-" + r.c, style: `flex:${Math.max(r.b, a.total / 200)} 0 0` }))),
      h("ul", {}, a.rows.flatMap(r => [h("li", {}, h("i", { class: "c-" + r.c }), h("span", {}, r.t), h("b", {}, gib(r.b) + " GB")), ...(r.why || []).map(w => h("li", { class: "why" }, w))])),
      a.warn ? h("p", { class: "bad" }, a.warn) : "")),
      m.ram ? h("p", {}, (m.ram.chip >= tiny ? "This graphics chip takes its memory from the RAM. " : "") + (reserve >= tiny ? "Reserved is what the work would take with everything allowed running at once; pictures and 3D models take turns, so it is the larger of the two. " : "") + "Files kept ready are given back as soon as something needs the room.") : "");
  }
  $("mem").onclick = () => $("mem").setAttribute("aria-expanded", String($("mem").classList.toggle("open")));
  document.addEventListener("click", e => { if (!$("mem").contains(e.target)) { $("mem").classList.remove("open"); $("mem").setAttribute("aria-expanded", "false"); } });
  async function poll() {
    api("GET", "/memory").then(drawMem, () => {});
    let q;
    try { q = await api("GET", "/jobs"); } catch (e) { $("mini").textContent = e.message; return; }
    // Pictures are drawn before the next 3D model, so they stand in front of it in the line.
    const pics = q.pictures.filter(p => p.state === "waiting").length, known = q.pictures.every(p => p.takes), first = q.pictures.reduce((s, p) => s + Math.max(0, p.takes - p.elapsed), 0);
    for (const j of q.waiting) {
      j.last = j.position; j.position += pics;
      if (q.pictures.length) for (const k of ["starts_in", "ready_in"]) if (j[k] !== undefined) { if (known) j[k] += first; else delete j[k]; }
    }
    queue = q; drawAi(q.ai);
    const doneNow = q.recent.filter(j => j.state === "done"), ended = q.recent.filter(j => j.mine);
    if (seen) {
      for (const j of ended) if (!seen.has(j.id)) { if (j.state === "done") { toast(`${j.name} is ready.`); if (!images() && (!chosen || chosen === "job:" + j.id)) { chosen = ""; open(j.model); } } else if (j.state === "failed") toast(`${j.name} failed. ${j.error}`); }
      if (doneNow.some(j => !seen.has(j.id))) models();
    }
    seen = new Set(q.recent.map(j => j.id));
    drawQueue(); refresh(); drawShelf();
  }
  (async function loop() { for (;;) { await new Promise(r => setTimeout(r, document.hidden ? 10000 : queue && (queue.running.length || queue.waiting.length || queue.pictures.length) ? 1500 : 4000)); await poll(); } })();
  document.addEventListener("visibilitychange", () => { if (!document.hidden) { poll(); models(); } });

  // --- the AI model's files --------------------------------------------------------------------
  const gb = n => n >= 1e9 ? (n / 1e9).toFixed(1) + " GB" : Math.round(n / 1e6) + " MB";
  const out = (href, ...kids) => h("a", { href, target: "_blank", rel: "noopener noreferrer" }, ...kids);
  const PLAIN = { turbo: ["Faithful", "Keeps people as they are."], qwen: ["Faithful, slow", "The same, four times slower."], flux2: ["Quick", "The fastest."], flux3: ["Newer", "Larger than Quick."] };
  const opened = new Set();   // topics stay open when the page is drawn again
  const topic = (id, title, few, ...kids) => h("details", { class: "sec", open: opened.has(id), ontoggle: e => { if (e.target.open) opened.add(id); else opened.delete(id); } }, h("summary", {}, title, h("span", {}, few)), kids);
  const drawWeights = tell(async () => {
    await api("GET", "/memory").then(drawMem, () => {});   // what fits, as things are set now
    const w = await api("GET", "/weights"), name = id => (w.types.find(t => t.id === id) || {}).label, missing = w.files.filter(f => !f.have);
    const state = !w.installed && missing.length === w.files.length ? "No files are installed yet." : (name(w.installed) ? `${name(w.installed)} is installed` : w.installed === "mixed" ? "Files of different types are installed; that works" : "Files are installed") + (missing.length ? `, without ${missing.map(f => f.name).join(", ")}.` : ", complete.");
    // The picture model in use, stored smaller or more exact; only Qwen-Image has both.
    const exact = () => {
      const m = art && art.models.find(x => x.used);
      if (!m || !m.full) return "";
      const pick = (full, label, bytes, have) => { const f = fitsPicture(m.id, full ? "full" : "standard"); return h("button", { type: "button", disabled: !have || (!f.ok && m.precise !== full), title: f.why, "aria-pressed": String(m.precise === full), onclick: tell(async () => { if (m.precise !== full) await useArt(m, full ? "full" : "standard"); }) }, label, h("small", {}, !have ? "Not downloaded" : f.ok ? gb(bytes) : "Does not fit")); };
      return [h("p", {}, "The picture model, " + m.label + ": full precision gives cleaner faces and needs about half as much memory again."),
        h("div", { class: "presets makers" }, pick(false, "Standard", m.bytes, m.files.every(f => f.have)), pick(true, "Full precision", m.full.bytes, m.full.have)), tight([fitsPicture(m.id, "standard"), fitsPicture(m.id, "full")])];
    };
    // The reasons of the choices that do not fit, once each, under their row.
    const tight = list => { const why = [...new Set(list.map(f => f.why).filter(Boolean))]; return why.length ? h("p", { class: "warn" }, why.join(" ")) : ""; };
    const brush = m => fitsPicture(m.id, m.used && room ? room.precision : "standard");
    $("page-model").replaceChildren(h("div", {},
      h("h2", {}, "AI models"),
      h("h3", {}, "3D models are made by"), h("p", { class: "sub" }, "For everyone, until changed." + (fits({}).n ? ` As things are chosen now, this machine has room for ${fits({}).n === 1 ? "one at a time" : fits({}).n + " at the same time"}${fits({}).alone ? ", and the picture model leaves the memory meanwhile" : ""}.` : "")), makers(false),
      h("h3", {}, "Pictures are drawn by"),
      h("div", { class: "presets makers" }, (art ? art.models : []).map(m => h("button", { type: "button", disabled: !m.ready || (!brush(m).ok && !m.used), "aria-pressed": String(m.used), onclick: tell(async () => { if (!m.used) await useArt(m); }) }, h("span", {}, (PLAIN[m.id] || [m.label])[0], h("small", { class: "real" }, m.label)), h("small", {}, !m.ready ? "Not downloaded" : brush(m).ok ? (PLAIN[m.id] || ["", m.says])[1] : brush(m).why)))),
      missing.length ? h("p", { class: "err" }, state) : "",
      h("details", { class: "files", open: opened.has("all"), ontoggle: e => { if (e.target.open) opened.add("all"); else opened.delete("all"); } }, h("summary", {}, "Advanced"),
        topic("size", "Memory", "Smaller or more exact", h("p", {}, "The same model, stored smaller or more exact."),
          h("div", { class: "presets makers" }, w.types.map(t => h("button", { type: "button", disabled: !t.ready, "aria-pressed": String(t.used), title: t.says, onclick: tell(async () => { if (!t.used) await use(t); }) }, t.label, h("small", {}, t.ready ? gb(t.bytes) : "Not downloaded")))),
          exact()),
        topic("get", "Download more", "One line to copy", h("p", {}, "Run a line on the server, in MeshKiln's folder. install_linux.sh gets everything."),
          h("dl", { class: "cmds" }, [...w.types, ...w.extras, ...(art ? art.models : []), ...(art ? art.models.filter(m => m.full).map(m => ({ id: m.id + "-full", label: m.label + ", full precision", command: m.full.command })) : [])].map(t => [h("dt", {}, (PLAIN[t.id] || [t.label])[0]), h("dd", {}, h("code", {}, t.command), h("button", { type: "button", onclick: tell(async () => { if (!navigator.clipboard) throw new Error("Copying needs localhost or https. Select the line instead."); await navigator.clipboard.writeText(t.command); toast("Copied."); }) }, "Copy"))]))),
        topic("files", "Files", missing.length ? `${missing.length} missing` : "All here", h("p", {}, "Click a size to download. Keep the name. Folder: " + w.folder),
          h("div", { class: "scroll" }, h("table", {}, h("thead", {}, h("tr", {}, ["File", "Needed for", ...w.types.map(t => t.id), "Here"].map(x => h("th", {}, x)))),
            h("tbody", {}, w.files.map(f => h("tr", {}, h("td", {}, h("b", {}, f.name), h("small", {}, f.does)), h("td", {}, f.need), w.types.map(t => h("td", {}, out(f.links[t.id], gb(f.sizes[t.id])))), h("td", { class: f.have ? "good" : "sub" }, !f.have ? "no" : f.have === "same" ? "yes" : f.have === "other" ? "yes, other size" : f.have))),
              w.extras.map(x => x.files.map(f => h("tr", {}, h("td", {}, h("b", {}, f.name), h("small", {}, f.does)), h("td", {}, x.label), h("td", { colSpan: w.types.length }, f.link ? out(f.link, gb(f.bytes)) : gb(f.bytes)), h("td", { class: f.have ? "good" : "sub" }, f.have ? "yes" : "no")))))))),
        topic("about", "Licenses", "Who made them", h("ul", { class: "plain" },
          h("li", {}, h("b", {}, aiName("trellis")), " ", out(w.model, REAL.trellis), ", MIT"), w.extras.map(x => h("li", {}, h("b", {}, x.label), " ", out(x.page, REAL[x.id]), ", MIT")),
          (art ? art.models : []).map(m => h("li", {}, h("b", {}, (PLAIN[m.id] || [m.label])[0]), " ", out(m.page, m.label), ". " + m.license)),
          h("li", {}, "They also use DINOv3 by Meta, which has its own license."))))));
  });

  // --- settings, pages, start ----------------------------------------------------------------
  let editor = null;
  function lockBar() {
    $("unlock").hidden = !(info.password && !info.admin);
    const f = h("input", { type: "password", "aria-label": "Settings password", autocomplete: "current-password" });
    $("unlock").replaceChildren(h("form", { onsubmit: async e => { e.preventDefault(); password = f.value; await getInfo(); if (!info.admin) { password = ""; toast("That is not the password."); } else { try { sessionStorage.setItem("mk-password", password); } catch (x) { /* none */ } if (editor) editor.reload(); } lockBar(); } }, "Changes need the settings password.", f, h("button", {}, "Unlock")));
  }
  function applyTheme() { const t = info.view.theme; document.documentElement.dataset.theme = t === "auto" ? (matchMedia("(prefers-color-scheme: light)").matches ? "light" : "dark") : t || "dark"; document.title = $("title").textContent = info.view.title || "MeshKiln"; if (viewer) viewer.draw(); }
  async function getInfo() { info = await api("GET", "/info"); $("fault").hidden = !info.faults.length; $("fault").replaceChildren(info.faults.join(" "), info.faults.some(f => f.startsWith("Weights")) ? h("a", { href: "#model" }, " Where to get them") : ""); applyTheme(); }
  async function getSchema() { schema = await api("GET", "/settings"); params = Object.fromEntries(schema.params.map(p => [p.key, p])); }
  // The panels are as wide as they are dragged, and the cards as large as the slider says.
  function panels() {
    const studio = $("page-create"), wide = { left: 340, right: 380 };
    const put = (side, w, keep) => {
      const other = side === "left" ? "right" : "left", most = innerWidth - 320 - (parseInt(studio.style.getPropertyValue("--" + other)) || wide[other]);
      w = Math.round(Math.max(270, Math.min(Math.max(270, most), w)));
      studio.style.setProperty("--" + side, w + "px"); $("grip-" + side).setAttribute("aria-valuenow", w);
      if (keep) store.set("mk-" + side, w);
    };
    for (const side of ["left", "right"]) {
      const g = $("grip-" + side), sign = side === "left" ? 1 : -1, now = () => parseInt(studio.style.getPropertyValue("--" + side));
      put(side, +store.get("mk-" + side) || wide[side]);
      g.addEventListener("pointerdown", e => { e.preventDefault(); g.setPointerCapture(e.pointerId); const x = e.clientX, w = now(); g.classList.add("on"); g.onpointermove = m => put(side, w + sign * (m.clientX - x), true); });
      for (const t of ["pointerup", "pointercancel"]) g.addEventListener(t, () => { g.onpointermove = null; g.classList.remove("on"); });
      g.addEventListener("dblclick", () => put(side, wide[side], true));
      g.addEventListener("keydown", e => { const d = { ArrowLeft: -20, ArrowRight: 20 }[e.key]; if (d) { e.preventDefault(); put(side, now() + sign * d, true); } });
    }
    addEventListener("resize", () => { put("left", +store.get("mk-left") || wide.left); put("right", +store.get("mk-right") || wide.right); });
    // The model above, its details below: a share of the height, so it fits every window.
    const g = $("grip-low"), stage = g.parentElement, normal = 70;
    let share = normal;
    const split = (s, keep) => { share = Math.max(20, Math.min(88, s)); stage.style.setProperty("--low", 100 - share + "%"); g.setAttribute("aria-valuenow", Math.round(share)); if (keep) store.set("mk-share", share); };
    split(+store.get("mk-share") || normal);
    g.addEventListener("pointerdown", e => { e.preventDefault(); g.setPointerCapture(e.pointerId); const y = e.clientY, from = share; g.classList.add("on"); g.onpointermove = m => split(from + (m.clientY - y) / stage.offsetHeight * 100, true); });
    for (const t of ["pointerup", "pointercancel"]) g.addEventListener(t, () => { g.onpointermove = null; g.classList.remove("on"); });
    g.addEventListener("dblclick", () => split(normal, true));
    g.addEventListener("keydown", e => { const d = { ArrowUp: -4, ArrowDown: 4 }[e.key]; if (d) { e.preventDefault(); split(share + d, true); } });
    const zoom = $("zoom"), size = () => { $("cards").style.setProperty("--card", zoom.value + "px"); store.set("mk-card", zoom.value); };
    zoom.value = store.get("mk-card") || 150; zoom.oninput = size; size();
  }
  function route() {
    const at = ["images", "pieces", "queue", "model", "settings"].includes(location.hash.slice(1)) ? location.hash.slice(1) : "create";
    for (const p of ["create", "queue", "model", "settings"]) $("page-" + p).hidden = p !== (at === "images" || at === "pieces" ? "create" : at);
    $("page-create").classList.toggle("images", at === "images");
    $("page-create").classList.toggle("cutting", at === "pieces");
    if (at === "pieces" && chosen.startsWith("pic:")) { chosen = ""; standing = null; }
    if (at === "images" && !chosen.startsWith("pic:")) { chosen = newest(); standing = null; }
    if ((at === "create" || at === "pieces") && !chosen && model && viewer && !viewer.count) open(model.id, true);
    if (at === "images" || at === "pieces" || at === "create") { drawArt(); about(); marks(); }
    document.querySelectorAll("header nav a").forEach(a => { if (a.hash === "#" + at) a.setAttribute("aria-current", "page"); else a.removeAttribute("aria-current"); });
    if (at === "settings") { lockBar(); if (!editor) editor = InixEditor.mount($("editor"), { base: "/api/settings", headers, onSaved: async () => { await getInfo(); await getSchema(); lockBar(); shown = ""; models(); if (viewer && model) open(model.id, true); } }); }
    if (at === "queue" && queue) drawQueue();
    if (at === "model") drawWeights();
    if ((at === "create" || at === "pieces") && viewer) viewer.draw();
  }
  addEventListener("hashchange", route);
  (async () => {
    $("view").append(welcome, empty, flatBox, stand, h("div", { class: "bars" }, tools), ref, opening.el, pull, note);
    panels();
    $("filters").replaceChildren(...filterButtons);
    try { viewer = new MeshView.Viewer($("view")); } catch (e) { note.textContent = e.message; }
    marks();
    try { await getInfo(); await getSchema(); } catch (e) { $("fault").hidden = false; $("fault").textContent = e.message + " Reload the page when it is back."; return; }
    art = await api("GET", "/pictures").catch(() => null);
    buildCreate(); route();
    pollArt();
    await poll();
    const r = await api("GET", "/models?per=1").catch(() => null);
    await models();
    const ready = tasks().filter(t => t.check).pop();   // a statue that waits for an answer comes first
    if (ready && !chosen && !images() && !cutting()) choose(ready.key);
    else if (r && r.items.length && !model && !chosen && !images()) open(r.items[0].id);
  })();
})();
