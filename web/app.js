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
  const url = (id, kind, v) => `/api/models/${encodeURIComponent(id)}/${kind}` + (v ? "?v=" + v : "");

  let info = { view: {}, faults: [] }, schema = null, params = {}, queue = null, model = null;

  // --- new model -----------------------------------------------------------------------------
  const SIDES = ["front", "right", "back", "left"], pics = {};
  const PRESETS = [["Quick", "rough, fastest", { "shape.resolution": "512", "shape.steps": "8", "mesh.faces": "100000" }], ["Balanced", "good prints", { "shape.resolution": "512", "shape.steps": "12", "mesh.faces": "200000" }], ["Fine", "slow, big", { "shape.resolution": "1024", "shape.steps": "12", "mesh.faces": "500000" }]];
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
    if (file) { const f = await toPng(file); pics[side] = { file: f, url: URL.createObjectURL(f) }; if (side === "front" && !$("name").value) $("name").value = f.name.replace(/\.png$/, "").replace(/[_-]+/g, " ").slice(0, 60); }
    drawPics();
  });
  function drop(side, big) {
    const p = pics[side], input = h("input", { type: "file", accept: "image/*", "aria-label": "Picture of the " + side, onchange: () => input.files[0] && setPic(side, input.files[0]) });
    const el = h("div", { class: "drop" + (p ? " full" : "") }, p ? h("img", { src: p.url, alt: "Your picture of the " + side }) : big ? h("p", {}, h("b", {}, "Add a picture"), "Drop it here, paste it, or click.", h("br"), "One subject, whole, plain background.") : h("p", {}, side[0].toUpperCase() + side.slice(1)),
      input, p ? h("button", { type: "button", onclick: e => { e.preventDefault(); setPic(side, null); } }, big ? "Remove" : "\u00d7") : null);
    el.addEventListener("dragover", e => { e.preventDefault(); el.classList.add("over"); });
    el.addEventListener("dragleave", () => el.classList.remove("over"));
    el.addEventListener("drop", e => { e.preventDefault(); el.classList.remove("over"); const f = e.dataTransfer.files[0]; if (f) setPic(side, f); });
    return el;
  }
  function drawPics() {
    drawArt();
    $("pics").replaceChildren(drop("front", true), sides() ? h("div", { class: "sides" }, SIDES.slice(1).map(s => drop(s))) : "");
    refresh();
  }
  addEventListener("paste", e => { const f = [...(e.clipboardData ? e.clipboardData.files : [])].find(f => f.type.startsWith("image/")); if (f && !$("page-create").hidden) { e.preventDefault(); setPic(many && pics.front ? SIDES.find(s => !pics[s]) || "front" : "front", f); } });
  addEventListener("dragover", e => e.preventDefault());
  addEventListener("drop", e => e.preventDefault());

  function field(p) {
    const err = h("p", { class: "err", role: "alert" }), help = h("p", { hidden: true }, p.help || "");
    const c = control(p, get(p.key), v => { values[p.key] = v; refresh(); }, { narrow: true });
    controls[p.key] = c;
    const flat = p.type === "switch";
    const el = h("div", { class: "field" + (flat ? " flat" : "") }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label, p.help ? h("button", { type: "button", class: "why", "aria-label": "About " + p.label, onclick: e => { e.preventDefault(); help.hidden = !help.hidden; } }, "?") : null), flat ? c.el : null), flat ? null : c.el, help, err);
    if (p.key === "shape.model") updates.push(() => { const v = $("many"); if (!v) return; const off = get("shape.model") !== "trellis"; if (v.disabled !== off) { v.disabled = off; v.checked = !off && many; drawPics(); } });
    updates.push(() => { el.hidden = !active(p, get, params) || (/^image\.(blend|yaw|stages)$/.test(p.key) && count() < 2); err.textContent = el.hidden ? "" : fault(p, get(p.key)); });
    return el;
  }
  // The other AI models see the front picture only.
  const sides = () => many && get("shape.model") === "trellis", aiName = id => ({ direct3d: "Direct3D-V3", pixal3d: "Pixal3D" })[id] || "TRELLIS.2";
  const count = () => SIDES.filter(s => pics[s] && (sides() || s === "front")).length;
  // What stands in the way of the chosen AI model, in words.
  const aiFault = () => get("shape.model") === "pixal3d" && get("texture.enabled") === "on" && get("shape.resolution") === "512" ? "Pixal3D has no colors at Detail 512. Choose Detail 1024, or turn Color off."
    : ((info.model_faults || {})[get("shape.model")] || {})[get("shape.resolution") + (get("texture.enabled") === "on" ? "-color" : "")] || "";
  const SHORT = {
    image: () => ({ auto: "automatic cut-out", birefnet: "neural cut-out", threshold: "white background" })[get("image.background")],
    shape: () => `${get("shape.model") === "trellis" ? "" : aiName(get("shape.model")) + ", "}${get("shape.resolution")}, ${get("shape.steps")} steps`, mesh: () => (+get("mesh.faces") ? nice(+get("mesh.faces")) : "all") + " triangles",
    print: () => `${get("print.size")} mm` + (get("print.base") === "none" ? "" : ", " + get("print.base") + " base"), texture: () => get("texture.enabled") === "on" ? "with a colored copy" : "off" };

  function buildCreate() {
    const make = schema.params.filter(p => (p.tags || []).includes("generate"));
    const saved = (() => { try { return JSON.parse(store.get("mk-values") || "{}"); } catch (e) { return {}; } })();
    for (const p of make) { const v = saved[p.key]; values[p.key] = v !== undefined && !fault(p, v) ? v : schema.values[p.key]; }
    controls = {}; updates = [];
    const sections = schema.sections.filter(s => make.some(p => p.key.startsWith(s.id + "."))).map(s => {
      const mine = make.filter(p => p.key.startsWith(s.id + ".")), more = mine.filter(p => p.advanced), short = h("span");
      updates.push(() => { short.textContent = SHORT[s.id] ? SHORT[s.id]() : ""; });
      return h("details", { class: "sec", open: s.id === "print" }, h("summary", {}, s.title, short), mine.filter(p => !p.advanced).map(field), more.length ? h("details", { class: "more" }, h("summary", {}, "More"), more.map(field)) : null);
    });
    const views = h("input", { type: "checkbox", role: "switch", class: "ix-switch", id: "many", onchange: () => { many = views.checked; drawPics(); } });
    const presets = h("div", { class: "presets", role: "group", "aria-label": "Quality" }, PRESETS.map(([n, s, v]) => {
      const b = h("button", { type: "button", onclick: () => set(v) }, n, h("small", {}, s));
      updates.push(() => { b.setAttribute("aria-pressed", Object.entries(v).every(([k, x]) => get(k) === x)); b.disabled = v["shape.resolution"] !== "512" && get("shape.model") === "trellis" && !info.high_detail; });
      return b;
    }));
    $("create").replaceChildren(h("div", { class: "fields" }, drawBox, h("div", { id: "pics" }), h("div", { class: "toggle" }, h("label", { htmlFor: "many" }, "More sides (better backs)"), views),
      h("div", { class: "pair" }, h("div", {}, h("label", { htmlFor: "name" }, "Name of the model"), h("input", { id: "name", type: "text", maxLength: 60 })), h("div", {}, h("label", { htmlFor: "by" }, "Your name"), h("input", { id: "by", type: "text", maxLength: 40, value: store.get("mk-by") || "", placeholder: "Shown in the queue", oninput: e => store.set("mk-by", e.target.value) }))),
      presets, sections, h("button", { type: "button", class: "link", onclick: () => set(Object.fromEntries(make.map(p => [p.key, schema.values[p.key]]))) }, "Back to the server's defaults")),
      h("div", { class: "send" }, h("p", { id: "cost" }), h("button", { id: "send", class: "go", type: "submit" }, "Make the model")));
    $("create").onsubmit = send;
    drawPics();
  }
  function set(v) { for (const [k, x] of Object.entries(v)) if (k in controls) { values[k] = x; controls[k].set(x); } refresh(); }
  function expected() { const t = queue && queue.times && queue.times[get("shape.resolution") + (get("shape.model") === "trellis" ? "" : "-" + get("shape.model")) + (get("texture.enabled") === "on" ? "-color" : "")]; return t ? t * get("shape.steps") / 12 : 0; }
  function refresh() {
    updates.forEach(f => f());
    if (!$("cost")) return;
    const bad = schema.params.some(p => p.key in controls && active(p, get, params) && fault(p, get(p.key))), own = expected(), full = queue && (queue.waiting.length || queue.running.length >= queue.concurrent), n = full ? queue.waiting.length + queue.running.length : 0;
    const ai0 = aiFault();
    const last = queue ? queue.next_in : 0;
    const wait = !n ? "" : n === 1 ? ", after 1 other" : `, after ${n} others`;
    $("cost").className = bad || ai0 ? "err" : "";
    $("cost").textContent = bad ? "Fix the marked settings first." : ai0 ? ai0 : !pics.front ? "Add a picture to begin." : own ? `About ${span(own)}${wait}${n && last !== undefined ? `, ready in about ${span(last + own)}` : ""}.` : `No estimate yet: nothing like this has run here${wait}.`;
    $("send").disabled = bad || !!ai0 || !pics.front || sending || info.faults.length > 0;
    store.set("mk-values", JSON.stringify(values));
  }
  const send = async e => {
    e.preventDefault();
    if (sending) return;
    sending = true; refresh();
    const f = new FormData();
    for (const s of SIDES) if (pics[s] && (sides() || s === "front")) f.append(s, pics[s].file);
    f.append("name", $("name").value); f.append("by", $("by").value);
    for (const [k, v] of Object.entries(values)) if (active(params[k], get, params)) f.append(k, v);
    try { await api("POST", "/jobs", f); toast("In the queue. You can send another one, or close this page."); await poll(); }
    catch (x) { toast(x.message); }
    sending = false; refresh();
  };

  // --- pictures from words ---------------------------------------------------------------------
  let art = null, from = [], artTimer, following = false;
  const artShape = () => store.get("mk-shape") || "portrait";
  const words = h("textarea", { id: "words", rows: 4, maxLength: 2000, placeholder: "A grey resin statue of an armoured dragon knight, whole figure, seen from the front, plain white background", oninput: () => { store.set("mk-words", words.value); drawArt(); } });
  words.value = store.get("mk-words") || "";
  const fromFile = h("input", { type: "file", accept: "image/*", multiple: true, hidden: true, onchange: tell(async () => { const f = [...fromFile.files]; fromFile.value = ""; for (const x of f) addFrom(await toPng(x)); }) });
  const artModels = h("div", { class: "pills", role: "group", "aria-label": "Picture model" }), artFrom = h("div", { class: "from" }), artShapes = h("div", { class: "pills", role: "group", "aria-label": "Shape of the picture" }), artNote = h("p", { class: "sub" }), artList = h("ul", { class: "art" });
  const artGo = h("button", { type: "button", class: "go", onclick: tell(async () => {
    const f = new FormData();
    f.append("prompt", words.value); f.append("shape", artShape());
    for (const p of from) f.append("picture", p.file);
    artGo.disabled = true;
    try { await api("POST", "/pictures", f); } finally { artGo.disabled = false; }
    await pollArt();
  }) }, "Draw the picture");
  const drawBox = h("details", { class: "sec draw", open: store.get("mk-draw") === "1", ontoggle: () => store.set("mk-draw", drawBox.open ? "1" : "0") }, h("summary", {}, "Draw a picture from words", h("span", {}, "optional")),
    h("div", { class: "field" }, h("label", { htmlFor: "words" }, "What should it show?"), words),
    h("div", { class: "field" }, h("div", { class: "name" }, h("span", {}, "Start from pictures")), artFrom, fromFile, h("p", {}, "Up to four, or none. Say what to change, or how to put them together.")),
    h("div", { class: "field" }, artShapes), h("div", { class: "field" }, h("div", { class: "name" }, h("span", {}, "Picture model")), artModels, artNote), artGo, artList);
  function addFrom(file) { if (from.length >= 4) throw new Error("Four pictures at most. Remove one first."); from.push({ file, url: URL.createObjectURL(file) }); drawArt(); }
  const artFile = async i => new File([await (await fetch(`/api/pictures/${i.id}/png`)).blob()], (i.prompt.slice(0, 40).trim() || "picture") + ".png", { type: "image/png" });
  async function useArt(m) { following = true; art = await api("POST", "/pictures/model", { use: m.id }); drawArt(); drawSwitch(); pollArt(); if (!$("page-model").hidden) drawWeights(); }
  const artButton = m => h("button", { type: "button", disabled: !m.ready || (art.state.changing && m.used), "aria-pressed": String(m.used), title: m.ready ? m.says : "Not downloaded. See the AI model page.", onclick: tell(() => m.used ? null : useArt(m)) }, m.label);
  let artKey = "";
  function drawArt() {
    if (!art) return;
    const now = art.models.find(m => m.used) || {};
    artModels.replaceChildren(...art.models.map(artButton));
    artNote.className = art.state.failed || (!art.state.online && !art.state.changing) ? "err" : "sub";
    artNote.textContent = art.state.changing ? `${now.label} is being turned on.` : art.state.error ? art.state.error : !art.state.online ? "Its files are not on the server yet. See the AI model page." : now.says + (now.seconds ? ` About ${span(now.seconds)} for a picture.` : "");
    artShapes.replaceChildren(...["portrait", "square", "landscape"].map(s => h("button", { type: "button", "aria-pressed": String(artShape() === s), onclick: () => { store.set("mk-shape", s); drawArt(); } }, s[0].toUpperCase() + s.slice(1))));
    artFrom.replaceChildren(...from.map((p, n) => h("span", {}, h("img", { src: p.url, alt: "Picture " + (n + 1) + " to start from" }), h("button", { type: "button", "aria-label": "Remove picture " + (n + 1), onclick: () => { URL.revokeObjectURL(p.url); from.splice(n, 1); drawArt(); } }, "\u00d7"))),
      from.length < 4 ? h("button", { type: "button", onclick: () => fromFile.click() }, "Add") : "", from.length < 4 && pics.front && !from.some(p => p.file === pics.front.file) ? h("button", { type: "button", onclick: tell(async () => addFrom(pics.front.file)) }, "Use the one below") : "");
    artGo.disabled = !words.value.trim() || !(art.state.online || art.state.changing);
    const key = JSON.stringify(art.items.map(i => [i.id, i.state, i.stage, Math.round(i.progress * 100), i.ahead, i.models]));
    if (key === artKey) return;
    artKey = key;
    artList.replaceChildren(...[...art.items].reverse().map(i => h("li", {}, i.state === "done" ? h("a", { href: `/api/pictures/${i.id}/png`, target: "_blank", rel: "noopener" }, h("img", { src: `/api/pictures/${i.id}/png`, alt: i.prompt, loading: "lazy" })) : "",
      h("p", { title: i.prompt }, i.prompt), h("small", { class: i.state === "failed" ? "bad" : "sub" }, i.state === "failed" ? i.error : i.state === "running" ? `${i.stage}, ${Math.round(i.progress * 100)}%` : i.state === "waiting" ? (i.models ? "After the 3D model being made" : i.ahead ? `After ${i.ahead} other${i.ahead > 1 ? "s" : ""}` : "Starting") : i.state === "cancelled" ? "Stopped" : `${i.model}, ${span(i.finished - i.started)}`),
      i.state === "running" ? h("div", { class: "heat" }, h("i", { style: `width:${i.progress * 100}%` })) : "",
      h("div", { class: "acts" }, i.state === "done" ? [h("button", { type: "button", class: "go", onclick: tell(async () => { await setPic("front", await artFile(i)); $("pics").scrollIntoView({ block: "center" }); }) }, "Use for 3D"), h("button", { type: "button", onclick: tell(async () => { addFrom(await artFile(i)); words.focus(); }) }, "Change it")] : "",
        h("button", { type: "button", onclick: tell(async () => { await api("DELETE", "/pictures/" + i.id); await pollArt(); }) }, i.state === "running" ? "Stop" : i.state === "waiting" ? "Cancel" : "Delete")))));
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
    try { art = await api("GET", "/pictures"); drawArt(); drawSwitch(); } catch (e) { /* the queue's own check says so */ }
    artTimer = setTimeout(pollArt, art && (art.state.changing || art.items.some(i => i.state === "running" || i.state === "waiting")) ? 1000 : document.hidden ? 20000 : 6000);
  }

  // --- the model in the middle ---------------------------------------------------------------
  let viewer = null, mode = 0, load = 0;
  const note = h("div", { class: "note" }), welcome = h("div", { class: "welcome" }, h("h2", {}, "Turn a picture into something you can hold"), h("p", {}, "Add a picture on the left. The finished STL appears here and in the list on the right."));
  const MODES = [["Solid", 0], ["Triangles", 1], ["Overhangs", 2], ["Color", 3]];
  const modeButtons = MODES.map(([t, m]) => h("button", { type: "button", title: m === 2 ? "Marks undersides steeper than 45\u00b0, which usually need supports" : "", onclick: () => { const was = mode; mode = m; if ((was === 3) !== (m === 3)) open(model.id, true); else if (viewer) { viewer.mode = m; viewer.draw(); } marks(); } }, t));
  const looks = ["home", "front", "right", "back", "top", "under"].map(l => h("button", { type: "button", onclick: () => viewer && viewer.look(l) }, l === "home" ? "Reset" : l[0].toUpperCase() + l.slice(1)));
  const tools = [h("div", { class: "tools" }, modeButtons), h("div", { class: "tools look" }, looks)];
  function marks() { modeButtons.forEach((b, i) => { b.setAttribute("aria-pressed", MODES[i][1] === mode); b.hidden = MODES[i][1] === 3 && !(model && model.color); }); tools.forEach(t => { t.hidden = !model; }); welcome.hidden = !!model; }

  async function open(id, keep) {
    const turn = ++load;
    let m;
    try { m = await api("GET", "/models/" + encodeURIComponent(id)); } catch (e) { toast(e.message); return; }
    if (turn !== load) return;
    if (!m.color && mode === 3) mode = 0;
    model = m; marks(); about(); markModels();
    if (!viewer) { note.textContent = "Models cannot be shown in this browser."; return; }
    note.textContent = "Loading\u2026";
    try {
      const color = mode === 3, buf = await (await fetch(url(id, color ? "glb" : "stl", m.version))).arrayBuffer();
      if (turn !== load) return;
      const base = m.params && m.params["print.base"] !== "none" && m.params["print.base_height"] ? +m.params["print.base_height"] : 0, mesh = color ? await MeshView.readGlb(buf) : MeshView.readStl(buf);
      if (turn !== load) return;
      viewer.bed = [+info.view.bed_x, +info.view.bed_y, +info.view.bed_z];
      viewer.mode = mode;
      viewer.show(mesh, color && m.stats ? [0, 0, m.stats.size[2] - base] : null, keep);
      viewer.canvas.setAttribute("aria-label", "3D view of " + m.title);
      note.textContent = matchMedia("(pointer: coarse)").matches ? "Drag to turn, pinch to zoom." : "Drag to turn, scroll to zoom, right-drag to move.";
    } catch (e) { note.textContent = "This model could not be shown. " + e.message; }
  }

  function about() {
    const m = model, s = m && m.stats;
    if (!m) { $("about").replaceChildren(); return; }
    const facts = [], add = (t, v, c) => facts.push(h("div", {}, h("dt", {}, t), h("dd", { class: c }, v)));
    if (s) {
      add("Size", s.size.map(v => nice(v)).join(" \u00d7 ") + " mm");
      if (s.size.some((v, i) => v > +info.view["bed_" + "xyz"[i]])) add("Bed", "larger than the printer", "warn");
      add("Triangles", nice(s.triangles));
      add("Surface", s.watertight ? "watertight" : `${nice(s.open_edges + s.bad_edges)} faulty edges`, s.watertight ? "good" : "warn");
      if (s.watertight) add("Solid weight", nice(s.volume * info.view.density) + " g");
      if (s.pieces > 1) add("Pieces", nice(s.pieces));
    }
    if (m.seconds) add("Made in", span(m.seconds));
    if (m.by) add("By", m.by);
    const get2 = (k, t) => h("button", { type: "button", class: k === "stl" ? "go" : "", onclick: () => { h("a", { href: url(m.id, k) + "?download", download: "" }).click(); } }, t);
    const may = info.anyone_deletes || host();
    $("about").replaceChildren(h("div", { class: "top" }, m.source ? h("img", { class: "src", src: url(m.id, "source", m.version), alt: "The picture it was made from" }) : "", h("h2", {}, m.title), m.color ? get2("glb", "GLB with color") : "", get2("obj", "OBJ"), get2("stl", "Download STL")),
      h("dl", { class: "facts" }, facts),
      h("div", { class: "under" }, m.shape && may ? h("button", { type: "button", class: "link", onclick: resize }, "Change size or base") : "", m.params ? h("button", { type: "button", class: "link", onclick: () => { set(m.params); toast("Its settings are on the left now, seed included."); } }, "Use its settings") : "",
        may ? h("button", { type: "button", class: "link", onclick: rename }, "Rename") : "", may ? h("button", { type: "button", class: "link", onclick: remove }, "Delete") : ""));
  }
  function dialog(title, body, action, run, wide) {
    const d = h("dialog", { class: wide ? "wide" : "" }), err = h("p", { class: "bad" });
    const go = async e => { if (e) e.preventDefault(); try { await run(); d.close(); } catch (x) { err.textContent = x.message; } };
    d.append(h("form", { onsubmit: go }, h("h2", {}, title), body, err, h("div", { class: "end" }, h("button", { type: "button", onclick: () => d.close() }, action ? "Cancel" : "Close"), action ? h("button", { class: "go" }, action) : null)));
    d.addEventListener("close", () => d.remove()); document.body.append(d); d.showModal();
  }
  function rename() { const f = h("input", { type: "text", value: model.title, maxLength: 80, "aria-label": "New name" }); dialog("Rename the model", f, "Rename", async () => { model = await api("POST", `/models/${encodeURIComponent(model.id)}/rename`, { title: f.value }); about(); models(); }); }
  function remove() { const m = model; dialog(`Delete ${m.title}?`, h("p", {}, "It moves to the .trash folder on the server, where it can be brought back by hand."), "Delete", async () => { await api("DELETE", "/models/" + encodeURIComponent(m.id)); model = null; load++; if (viewer) viewer.clear(); note.textContent = ""; about(); marks(); models(); }); }
  function resize() {
    const v = { ...model.params }, ps = schema.params.filter(p => p.key.startsWith("print.")), rows = [], show = () => rows.forEach(r => r());
    const body = h("div", { class: "ix-kit" }, h("p", { class: "sub" }, "The shape stays the same and the STL is written again, in a few seconds."), ps.map(p => {
      const c = control(p, v[p.key], x => { v[p.key] = x; show(); }), err = h("p", { class: "err" }), el = h("div", { class: "field" }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label)), c.el, err);
      rows.push(() => { el.hidden = !active(p, k => v[k] || "", params); err.textContent = el.hidden ? "" : fault(p, v[p.key]); });
      return el;
    }));
    show();
    dialog("Change size or base", body, "Write the STL again", async () => { await api("POST", `/models/${encodeURIComponent(model.id)}/print`, Object.fromEntries(ps.map(p => [p.key, v[p.key]]))); await open(model.id); models(); });
  }

  // --- finished models -----------------------------------------------------------------------
  let find = "", filter = "", page = 1, shown = "";
  const FILTERS = [["", "All"], ["plain", "Plain"], ["color", "Color"], ["tight", "Watertight"]];
  const filterButtons = FILTERS.map(([v, t]) => h("button", { type: "button", onclick: () => { filter = v; page = 1; models(); } }, t));
  function markModels() { $("models").querySelectorAll("button").forEach(b => { if (model && b.dataset.id === model.id) b.setAttribute("aria-current", "true"); else b.removeAttribute("aria-current"); }); }
  const models = tell(async () => {
    filterButtons.forEach((b, i) => b.setAttribute("aria-pressed", FILTERS[i][0] === filter));
    const r = await api("GET", `/models?q=${encodeURIComponent(find)}&filter=${filter}&page=${page}&per=${info.view.per_page || 24}`);
    page = r.page;
    const key = JSON.stringify([r.items.map(m => [m.id, m.version]), r.pages, r.page]);
    if (key !== shown) {
      shown = key;
      $("models").replaceChildren(...r.items.map(m => h("li", {}, h("button", { type: "button", "data-id": m.id, title: m.title, onclick: () => open(m.id) }, h("img", { src: url(m.id, "thumb", m.version), alt: "", loading: "lazy" }), h("b", {}, m.title), h("small", {}, m.stats ? nice(m.stats.size[2]) + " mm tall" : "")))), r.items.length ? "" : h("li", { class: "none" }, find || filter ? "Nothing matches." : "Finished models are kept here."));
      $("pages").replaceChildren(...(r.pages > 1 ? [h("button", { type: "button", disabled: page < 2, "aria-label": "Newer", onclick: () => { page--; models(); } }, "\u2039"), `${page} of ${r.pages}`, h("button", { type: "button", disabled: page >= r.pages, "aria-label": "Older", onclick: () => { page++; models(); } }, "\u203a")] : []));
    }
    markModels();
    return r;
  });
  let findTimer;
  $("find").oninput = () => { clearTimeout(findTimer); findTimer = setTimeout(() => { find = $("find").value; page = 1; models(); }, 200); };
  $("add").onclick = () => $("add-file").click();
  $("add-file").onchange = tell(async () => { const f = $("add-file").files[0]; $("add-file").value = ""; if (!f) return; const r = await api("POST", "/models?name=" + encodeURIComponent(f.name.replace(/\.stl$/i, "")), f); await models(); open(r.id); });

  // --- queue ---------------------------------------------------------------------------------
  let seen = null;
  const what = j => [j.ai && j.ai !== "trellis" ? aiName(j.ai) : "", j.detail, j.steps + " steps", j.color ? "color" : "", j.views > 1 ? j.views + " sides" : "", j.by ? "by " + j.by : ""].filter(Boolean).join(", ");
  const host = () => info.admin && (info.password || ["localhost", "127.0.0.1", "[::1]"].includes(location.hostname));
  const drop1 = (j, t) => h("button", { type: "button", onclick: tell(async () => { await api("DELETE", "/jobs/" + j.id); await poll(); }) }, t);
  function drawQueue() {
    const q = queue, r = q.running.find(j => j.mine) || q.running[0], mine = q.waiting.filter(j => j.mine), n = q.waiting.length + q.running.length;
    $("queue-count").textContent = n; $("queue-count").hidden = !n;
    $("mini").replaceChildren(...(r && r.mine ? [h("b", {}, r.name), ` ${Math.round(r.progress * 100)}%, ${r.stage.toLowerCase()}` + (r.left !== undefined ? `, about ${span(r.left)} left` : "")]
      : mine.length ? [h("b", {}, mine[0].name), mine[0].position === 1 ? " is next" : ` is number ${mine[0].position} in line`, mine[0].starts_in !== undefined ? `, starts in about ${span(mine[0].starts_in)}` : ""]
      : q.running.length > 1 ? [`Making ${q.running.length} models`] : r ? [`Making ${r.name}, ${Math.round(r.progress * 100)}%`] : []));
    if ($("page-queue").hidden) return;
    const old = document.activeElement && document.activeElement.dataset.k;
    $("page-queue").replaceChildren(h("div", {},
      q.running.length ? q.running.map(r => h("div", { class: "now" + (r.mine ? " mine" : "") }, h("div", { class: "head" }, h("h2", {}, r.name + (r.mine ? " (yours)" : "")), h("span", { class: "sub" }, r.left !== undefined ? `about ${span(r.left)} left` : "no estimate yet")),
        h("div", { class: "heat", role: "progressbar", "aria-label": "Progress", "aria-valuenow": Math.round(r.progress * 100), "aria-valuemin": 0, "aria-valuemax": 100 }, h("i", { style: `width:${r.progress * 100}%` })),
        h("div", { class: "head" }, h("span", {}, `${r.stage}, ${Math.round(r.progress * 100)}%`), h("span", { class: "sub" }, `${what(r)}, running for ${span(r.elapsed)} `, r.mine || host() ? h("button", { type: "button", class: "link", onclick: tell(async () => { await api("DELETE", "/jobs/" + r.id); await poll(); }) }, "Stop") : ""))))
        : h("div", { class: "now" }, h("h2", {}, q.paused ? "Paused" : "Nothing is being made"), h("p", { class: "sub" }, q.paused ? "Requests are kept and start when the queue is resumed in Settings." : "A request sent now starts at once.")),
      h("p", { class: "sub" }, q.concurrent > 1 ? `This server makes up to ${q.concurrent} models at the same time.` : "This server makes one model at a time.", host() ? [" ", h("a", { href: "#settings" }, "Change it in Settings, Queue")] : ""),
      h("h3", {}, q.waiting.length ? `Waiting (${q.waiting.length})` : "Nobody is waiting"),
      h("ol", { class: "line" }, q.waiting.map(j => h("li", { class: j.mine ? "mine" : "" }, h("span", { class: "n" }, j.position), h("span", {}, h("b", {}, j.name + (j.mine ? " (yours)" : "")), h("small", {}, what(j))),
        h("span", { class: "when" }, j.starts_in === undefined ? "" : j.position === 1 && j.starts_in < 5 ? "starting" : `starts in ${span(j.starts_in)}`, j.ready_in !== undefined ? h("small", {}, `ready in ${span(j.ready_in)}`) : ""),
        h("span", { class: "acts" }, host() && j.position > 1 ? h("button", { type: "button", onclick: tell(async () => { await api("POST", `/jobs/${j.id}/first`); await poll(); }) }, "Make next") : "", j.mine || host() ? drop1(j, "Cancel") : "")))),
      q.recent.length ? h("h3", {}, "Finished") : "",
      h("ul", { class: "line" }, q.recent.map(j => h("li", {}, h("span", { class: "n " + (j.state === "done" ? "good" : j.state === "failed" ? "bad" : "") }, j.state === "done" ? "\u2713" : j.state === "failed" ? "!" : "\u2013"),
        h("span", {}, h("b", {}, j.name), h("small", { class: j.state === "failed" ? "bad" : "" }, j.state === "failed" ? j.error : j.state === "cancelled" ? "Cancelled" : `${what(j)}, took ${span(j.finished - j.started)}`)), h("time", { class: "sub" }, new Date(j.finished * 1000).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" })),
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
    $("ai").replaceChildren(h("i", {}), h("span", {}, now.label), h("small", {}, now.online ? "online" : "not ready"));
    if (!was) return;
    if ((now.id !== was.id || now.types.length !== was.types.length) && !$("page-model").hidden) drawWeights();
    if (now.online && (now.id !== was.id || !was.online)) return news(`${now.label} is online`, "New models are made with it from now on. Ones already being made finish with the type they started with.");
    const fresh = now.types.find(t => t.id !== now.id && !has(was, t.id));
    if (fresh) news(`${fresh.label} has arrived`, `It is complete on the server and ready to use. ${now.label} is in use now.`, fresh);
  }
  async function poll() {
    let q;
    try { q = await api("GET", "/jobs"); } catch (e) { $("mini").textContent = e.message; return; }
    queue = q; drawAi(q.ai);
    const doneNow = q.recent.filter(j => j.state === "done"), ended = q.recent.filter(j => j.mine);
    if (seen) {
      for (const j of ended) if (!seen.has(j.id)) { if (j.state === "done") { toast(`${j.name} is ready.`); open(j.model); } else if (j.state === "failed") toast(`${j.name} failed. ${j.error}`); }
      if (doneNow.some(j => !seen.has(j.id))) models();
    }
    seen = new Set(q.recent.map(j => j.id));
    drawQueue(); refresh();
  }
  (async function loop() { for (;;) { await new Promise(r => setTimeout(r, document.hidden ? 10000 : queue && (queue.running.length || queue.waiting.length) ? 1500 : 4000)); await poll(); } })();
  document.addEventListener("visibilitychange", () => { if (!document.hidden) { poll(); models(); } });

  // --- the AI model's files --------------------------------------------------------------------
  const gb = n => n >= 1e9 ? (n / 1e9).toFixed(1) + " GB" : Math.round(n / 1e6) + " MB";
  const out = (href, ...kids) => h("a", { href, target: "_blank", rel: "noopener noreferrer" }, ...kids);
  const drawWeights = tell(async () => {
    const w = await api("GET", "/weights"), name = id => (w.types.find(t => t.id === id) || {}).label, missing = w.files.filter(f => !f.have);
    const state = !w.installed && missing.length === w.files.length ? "No files are installed yet." : (name(w.installed) ? `${name(w.installed)} is installed` : w.installed === "mixed" ? "Files of different types are installed; that works" : "Files are installed") + (missing.length ? `, without ${missing.map(f => f.name).join(", ")}.` : ", complete.");
    $("page-model").replaceChildren(h("div", {},
      h("h2", {}, "The AI model"), h("p", {}, "MeshKiln uses ", out(w.model, "TRELLIS.2-4B"), " by Microsoft, a set of networks that work one after another. The files come from ", out(w.source, "Hugging Face"), ", ready for the ", out(w.engine, "engine"), ". All types hold the same networks, stored more or less exactly. Click one to use it."),
      h("p", { class: "have" }, h("b", {}, state), h("small", {}, "Folder on the server: " + w.folder)),
      h("div", { class: "kinds" }, w.types.map(t => h("section", { class: t.used ? "on" : "" }, h("h3", {}, t.label), h("p", { class: "big" }, gb(t.bytes)), h("p", {}, t.says),
        h("button", { type: "button", class: t.ready && !t.used ? "go" : "", disabled: !t.ready || t.used, "aria-pressed": String(t.used), onclick: tell(() => use(t)) }, t.used ? "In use" : t.ready ? "Use this" : "Not downloaded"),
        h("small", {}, t.ready && t.have < w.files.length ? `${w.files.length - t.have} files for color, cut-out or high detail are missing. ` : "", out(t.page, "See the files"))))),
      h("h3", {}, "Other AI models"), h("p", {}, "They work beside the type in use. Choose one for each request, under Shape."),
      h("div", { class: "kinds" }, w.extras.map(x => h("section", { class: x.ready ? "on" : "" }, h("h3", {}, x.label), h("p", { class: "big" }, gb(x.bytes)), h("p", {}, x.says),
        h("p", { class: x.ready ? "good" : "" }, x.ready ? "Complete on this server" : x.have ? `${x.have} of ${x.files.length} files are here` : "Not downloaded"),
        x.files.map(f => h("small", {}, out(f.link, f.name), `, ${gb(f.bytes)}. ${f.does}${f.have ? "" : " Not here."}`)), h("small", {}, out(x.page, "See the files"))))),
      h("h3", {}, "Picture models"), h("p", {}, "They draw a picture from words, or change yours, before it becomes 3D. One is on at a time; click another to turn it on."),
      h("div", { class: "kinds" }, (art ? art.models : []).map(m => h("section", { class: m.used ? "on" : "" }, h("h3", {}, m.label), h("p", { class: "big" }, gb(m.bytes)), h("p", {}, m.says),
        h("button", { type: "button", class: m.ready && !m.used ? "go" : "", disabled: !m.ready || m.used, "aria-pressed": String(m.used), onclick: tell(() => useArt(m)) }, m.used ? "In use" : m.ready ? "Use this" : "Not downloaded"),
        h("small", {}, m.license + ". ", out(m.page, "About it"))))),
      h("h3", {}, "Download on the server"), h("p", {}, "In MeshKiln's folder, run the line for the type you want. It checks every file and continues where it stopped."),
      h("dl", { class: "cmds" }, [...w.types, ...w.extras, ...(art ? art.models : [])].map(t => [h("dt", {}, t.label), h("dd", {}, h("code", {}, t.command), h("button", { type: "button", onclick: tell(async () => { if (!navigator.clipboard) throw new Error("Copying needs localhost or https. Select the line instead."); await navigator.clipboard.writeText(t.command); toast("Copied."); }) }, "Copy"))])),
      h("p", {}, "Then click the type above. Run install_linux.sh again to get every type and model at once."),
      h("h3", {}, "Or download single files"), h("p", {}, "Click a size to download. Put the files, with their names unchanged, into one folder on the server."),
      h("div", { class: "scroll" }, h("table", {}, h("thead", {}, h("tr", {}, ["File", "Needed for", ...w.types.map(t => t.id), "Installed"].map(x => h("th", {}, x)))),
        h("tbody", {}, w.files.map(f => h("tr", {}, h("td", {}, h("b", {}, f.name), h("small", {}, f.does)), h("td", {}, f.need), w.types.map(t => h("td", {}, out(f.links[t.id], gb(f.sizes[t.id])))), h("td", { class: f.have ? "good" : "sub" }, !f.have ? "no" : f.have === "same" ? "yes" : f.have === "other" ? "yes, other size" : f.have)))))),
      h("p", { class: "sub" }, "The files include DINOv3 by Meta, which has its own license; read it before commercial use.")));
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
  function route() {
    const at = ["queue", "model", "settings"].includes(location.hash.slice(1)) ? location.hash.slice(1) : "create";
    for (const p of ["create", "queue", "model", "settings"]) $("page-" + p).hidden = p !== at;
    document.querySelectorAll("header nav a").forEach(a => { if (a.hash === "#" + at) a.setAttribute("aria-current", "page"); else a.removeAttribute("aria-current"); });
    if (at === "settings") { lockBar(); if (!editor) editor = InixEditor.mount($("editor"), { base: "/api/settings", headers, onSaved: async () => { await getInfo(); await getSchema(); lockBar(); shown = ""; models(); if (viewer && model) open(model.id, true); } }); }
    if (at === "queue" && queue) drawQueue();
    if (at === "model") drawWeights();
    if (at === "create" && viewer) viewer.draw();
  }
  addEventListener("hashchange", route);
  (async () => {
    $("view").append(welcome, ...tools, note);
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
    if (r && r.items.length && !model) open(r.items[0].id);
  })();
})();
