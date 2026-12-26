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
    const el = h("div", { class: "drop" + (p ? " full" : "") }, p ? h("img", { src: p.url, alt: "Your picture of the " + side }) : big ? h("p", {}, h("b", {}, "Or add a picture"), "Drop it here, paste it, or click.", h("br"), "One subject, whole, plain background.") : h("p", {}, side[0].toUpperCase() + side.slice(1)),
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
  addEventListener("paste", e => { const f = [...(e.clipboardData ? e.clipboardData.files : [])].find(f => f.type.startsWith("image/")); if (f && !$("page-create").hidden) { e.preventDefault(); if (images()) { tell(async () => addFrom(await toPng(f)))(); return; } setPic(many && pics.front ? SIDES.find(s => !pics[s]) || "front" : "front", f); } });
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
    const sections = schema.sections.filter(s => s.id !== "parts" && make.some(p => p.key.startsWith(s.id + "."))).map(s => {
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
    const cut = params["parts.cut"], why = h("p", { class: "sub" }), joints = h("details", { class: "more" }, h("summary", {}, "Joints"), make.filter(p => p.key.startsWith("parts.") && p !== cut).map(field));
    controls["parts.cut"] = { set: () => {} };
    updates.push(() => { why.textContent = info.splitter ? cut.options.find(o => o.value === get("parts.cut")).help : "The program that cuts is not built. On the server, run: make splitter"; joints.hidden = get("parts.cut") === "off"; });
    const pieces = h("section", { class: "cut", "aria-labelledby": "cut-title" }, h("h3", { id: "cut-title" }, "Print and paint in pieces"),
      h("div", { class: "presets four", role: "group", "aria-labelledby": "cut-title" }, cut.options.map(o => { const b = h("button", { type: "button", disabled: !info.splitter && o.value !== "off", onclick: () => set({ "parts.cut": o.value }) }, h("i", { class: "bits b-" + o.value, "aria-hidden": "true" }, h("u"), h("u"), h("u"), h("u")), o.label); updates.push(() => b.setAttribute("aria-pressed", String(get("parts.cut") === o.value))); return b; })), why, joints);
    if (!info.splitter) values["parts.cut"] = "off";
    $("create").replaceChildren(h("div", { class: "fields" }, drawBox, h("div", { id: "pics" }), h("div", { class: "toggle" }, h("label", { htmlFor: "many" }, "More sides (better backs)"), views),
      h("div", { class: "pair" }, h("div", {}, h("label", { htmlFor: "name" }, "Name of the model"), h("input", { id: "name", type: "text", maxLength: 60 })), h("div", {}, h("label", { htmlFor: "by" }, "Your name"), h("input", { id: "by", type: "text", maxLength: 40, value: store.get("mk-by") || "", placeholder: "Shown in the queue", oninput: e => store.set("mk-by", e.target.value) }))),
      presets, pieces, sections, h("button", { type: "button", class: "link", onclick: () => set(Object.fromEntries(make.map(p => [p.key, schema.values[p.key]]))) }, "Back to the server's defaults")),
      h("div", { class: "send" }, h("p", { id: "cost" }), h("button", { id: "send", class: "go", type: "submit" }, "Make the model")));
    $("create").onsubmit = send;
    drawPics();
  }
  function set(v) { for (const [k, x] of Object.entries(v)) if (k in controls) { values[k] = x; controls[k].set(x); } refresh(); }
  function expected() { const t = queue && queue.times && queue.times[get("shape.resolution") + (get("shape.model") === "trellis" ? "" : "-" + get("shape.model")) + (get("texture.enabled") === "on" ? "-color" : "")]; return t ? t * get("shape.steps") / 12 + (get("parts.cut") === "off" ? 0 : queue.times[get("parts.paint") === "on" ? "pieces" : "pieces-shape"] || 0) : 0; }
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
  function addFrom(file) { if (from.length >= 4) throw new Error("Four pictures at most. Remove one first."); from.push({ file, url: URL.createObjectURL(file) }); drawArt(); }
  const artFile = async i => new File([await (await fetch(`/api/pictures/${i.id}/png`)).blob()], (i.prompt.slice(0, 40).trim() || "picture") + ".png", { type: "image/png" });
  async function useArt(m) { following = true; art = await api("POST", "/pictures/model", { use: m.id }); drawArt(); drawSwitch(); pollArt(); if (!$("page-model").hidden) drawWeights(); }
  function drawArt() {
    if (!art) return;
    const now = art.models.find(m => m.used) || {};
    artWarn.textContent = art.state.changing ? "" : art.state.error ? art.state.error : !art.state.online ? "The picture model is not on the server yet. See the AI model page." : "";
    artNote.textContent = art.state.changing ? `${now.label} is being turned on.` : `Drawn with ${now.label}, ${art.loaded ? "ready in memory" : "loaded when needed"}` + (now.seconds ? `, about ${span(now.seconds)} for a picture.` : ".");
    artShapes.replaceChildren(...["portrait", "square", "landscape"].map(s => h("button", { type: "button", "aria-pressed": String(artShape() === s), onclick: () => { store.set("mk-shape", s); drawArt(); } }, s[0].toUpperCase() + s.slice(1))));
    artFrom.replaceChildren(...from.map((p, n) => h("span", {}, h("img", { src: p.url, alt: "Picture " + (n + 1) + " to start from" }), h("button", { type: "button", "aria-label": "Remove picture " + (n + 1), onclick: () => { URL.revokeObjectURL(p.url); from.splice(n, 1); drawArt(); } }, "\u00d7"))),
      from.length < 4 ? h("button", { type: "button", title: "Up to four. Then say above what to change, or how to put them together.", onclick: () => fromFile.click() }, from.length ? "Add another" : "Start from pictures") : "", from.length < 4 && !images() && pics.front && !from.some(p => p.file === pics.front.file) ? h("button", { type: "button", onclick: tell(async () => addFrom(pics.front.file)) }, "Use the picture below") : "");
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
    try { art = await api("GET", "/pictures"); drawArt(); drawSwitch(); } catch (e) { /* the queue's own check says so */ }
    artTimer = setTimeout(pollArt, art && (art.state.changing || art.items.some(i => i.state === "running" || i.state === "waiting")) ? 1000 : document.hidden ? 20000 : 6000);
  }

  // --- what is being made ----------------------------------------------------------------------
  // A picture or a 3D model on its way, in the middle and as a card on the right: both show the same.
  let chosen = "", artSeen = null;
  const shots = {};   // the pictures of requests, which only their owner may fetch
  function shot(img, t) {
    if (t.from) { img.src = t.from; return; }
    if (t.kind !== "job") return;
    shots[t.id] = shots[t.id] || fetch(`/api/jobs/${t.id}/picture`, { headers: headers() }).then(async r => r.ok ? URL.createObjectURL(await r.blob()) : "").catch(() => "");
    shots[t.id].then(u => { if (u) img.src = u; else img.hidden = true; });
  }
  function tasks() {
    const out = [], q = queue, may = host(), at = art ? art.now : 0;
    if (q) for (const j of [...q.running, ...q.waiting, ...q.recent.filter(j => j.mine && j.state !== "done")])
      out.push({ key: "job:" + j.id, kind: "job", id: j.id, title: j.name, what: j.of ? "Pieces" : "3D model", state: j.state, stage: j.stage, progress: j.progress, elapsed: j.elapsed, left: j.left, error: j.error, may: j.mine || may, mine: j.mine, model: j.model,
        from: j.of ? url(j.of, "thumb") : "", line: j.position === 1 ? "Next in line" : `Number ${j.position} in line`, starts: j.starts_in });
    if (art) for (const i of art.items) {
      const m = art.models.find(m => m.label === i.model) || {}, gone = at - i.started, own = m.seconds ? Math.max(0, m.seconds - gone) : undefined;
      out.push({ key: "pic:" + i.id, kind: "pic", id: i.id, title: i.prompt, what: "Picture", state: i.state, stage: i.stage, progress: i.progress, elapsed: gone, left: i.progress > 0.3 ? gone * (1 - i.progress) / i.progress : own, error: i.error, may: true, mine: true,
        line: i.models ? "After the 3D model being made" : i.ahead ? `After ${i.ahead} other${i.ahead > 1 ? "s" : ""}` : "Starting", item: i, png: i.state === "done" ? `/api/pictures/${i.id}/png` : "" });
    }
    return out;
  }
  const live = t => t.state === "running" || t.state === "waiting";
  const says = t => t.state === "running" ? t.stage || "Starting" : t.state === "waiting" ? t.line : t.state === "failed" ? "Failed" : t.state === "cancelled" ? "Stopped" : "Ready";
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
    shot(img, t);
    if (!t.from && t.kind === "pic") img.hidden = true;
    return { img, title, state, pct, gauge, time, err, stop, del, put(t) {
      const p = Math.round((t.progress || 0) * 100);
      title.textContent = title.title = t.title; state.textContent = says(t); pct.textContent = t.state === "running" ? p + "%" : "";
      fill.style.width = p + "%"; gauge.setAttribute("aria-valuenow", p); gauge.hidden = !live(t); gauge.classList.toggle("idle", t.state === "waiting");
      time.textContent = clock(t); err.textContent = t.state === "failed" ? t.error : "";
      stop.hidden = !live(t) || !t.may || (t.kind === "pic" && t.state === "waiting"); del.hidden = !t.may;
    } };
  }
  let boxes = {}, standing = null, shelfKey = "", picKey = "";
  function drawShelf() {
    const all = tasks(), word = find.trim().toLowerCase(), fits = t => !word || t.title.toLowerCase().includes(word), order = { running: 0, waiting: 1, failed: 2, cancelled: 3 };
    const busy = all.filter(t => t.state !== "done" && fits(t) && (!images() || t.kind === "pic")).sort((a, b) => order[a.state] - order[b.state]), key = busy.map(t => t.key).join();
    $("busy").hidden = !busy.length;
    if (key !== shelfKey) {
      shelfKey = key;
      const was = boxes; boxes = {};
      $("busy").replaceChildren(h("h3", {}, "On the way"), h("ul", { class: "models" }, busy.map(t => {
        const b = boxes[t.key] = was[t.key] || box(t);
        if (!b.card) b.card = h("li", { class: "task" }, h("button", { type: "button", class: "card", "data-key": t.key, onclick: () => choose(t.key) }, h("span", { class: "pic" }, b.img, b.pct), b.gauge, b.title, b.state, b.time), h("div", { class: "acts" }, b.stop, b.del));
        return b.card;
      })));
    }
    for (const t of busy) boxes[t.key].put(t);
    // Pictures that are ready: the newest ones among everything, or all of them on their own.
    const ready = all.filter(t => t.png && fits(t)).reverse(), only = images() ? "pictures" : filter, few = only === "" ? ready.slice(0, 6) : ready, pk = few.map(t => t.key).join() + ready.length + only;
    $("drawn").hidden = !(only === "" || only === "pictures") || (!ready.length && only === ""); $("made").hidden = $("pages").hidden = only === "pictures";
    if (pk !== picKey) {
      picKey = pk;
      $("drawn").replaceChildren(h("h3", {}, "Pictures", ready.length > few.length ? h("button", { type: "button", class: "link", onclick: () => setFilter("pictures") }, `See all ${ready.length}`) : ""), h("ul", { class: "models" }, few.map(t => h("li", {}, h("button", { type: "button", class: "card", "data-key": t.key, title: t.title, onclick: () => choose(t.key) }, h("img", { src: t.png, alt: "", loading: "lazy" }), h("b", {}, t.title)), h("div", { class: "acts" }, h("button", { type: "button", onclick: halt(t, true) }, "Delete")))), few.length ? "" : h("li", { class: "none" }, word ? "Nothing matches." : "Pictures drawn from words are kept here.")));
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
  function aboutPic() {
    const t = tasks().find(t => t.key === chosen);
    if (!t || !t.png) { $("about").replaceChildren(); return; }
    const i = t.item;
    $("about").replaceChildren(h("div", { class: "top" }, h("p", { class: "prompt" }, t.title), h("button", { type: "button", onclick: () => h("a", { href: t.png, download: (t.title.slice(0, 40).trim() || "picture") + ".png" }).click() }, "Download"), h("button", { type: "button", onclick: tell(async () => { addFrom(await artFile(i)); words.focus(); }) }, "Change it"),
      h("button", { type: "button", class: "go", onclick: tell(async () => { const f = await artFile(i); if (images()) location.hash = "create"; await setPic("front", f); $("pics").scrollIntoView({ block: "center" }); toast("It is the picture for the next 3D model."); }) }, "Use for 3D")),
      h("div", { class: "under" }, h("span", { class: "sub" }, `${i.model}, ${span(i.finished - i.started)}`), h("button", { type: "button", class: "link", onclick: () => { words.value = i.prompt; store.set("mk-words", i.prompt); drawArt(); words.focus(); } }, "Use its words"), h("button", { type: "button", class: "link", onclick: halt(t, true) }, "Delete")));
  }

  // --- the model in the middle ---------------------------------------------------------------
  let viewer = null, mode = 0, load = 0;
  const note = h("div", { class: "note" }), welcome = h("div", { class: "welcome" }, h("h2", {}, "Turn a picture into something you can hold"), h("p", {}, "Say what it should show, or add a picture, on the left. What you send appears here and on the right while it is made."));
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
    note.replaceChildren(...(n.bed + n.own ? [n.bed ? h("span", { class: "key bed" }, "support down to the bed") : "", n.own ? h("span", { class: "key own" }, "support that would stand on the model") : "", h("span", {}, "Only shown here, not in the STL.")] : ["Nothing here needs support."]));
  }
  const looks = ["home", "front", "right", "back", "top", "under"].map(l => h("button", { type: "button", onclick: () => viewer && viewer.look(l) }, l === "home" ? "Reset" : l[0].toUpperCase() + l.slice(1)));
  const tools = [h("div", { class: "tools" }, modeButtons, flatButton), h("div", { class: "tools look" }, looks)];
  const apart = h("input", { type: "range", min: 0, max: 100, value: 40, "aria-label": "How far the pieces are pulled apart", oninput: () => { if (viewer) { viewer.apart = apart.value / 100; viewer.draw(); } } }), pull = h("label", { class: "pull", hidden: true }, "Together", apart, "Apart"), stand = h("div", { class: "stand", hidden: true }), empty = h("div", { class: "stand", hidden: true }, h("div", { class: "nothing" }, h("h2", {}, "Say it, and it is drawn"), h("p", {}, "Or start from your own pictures and say what to change. Every picture stays on the right, ready to use for 3D.")));
  function marks() { modeButtons.forEach((b, i) => { b.setAttribute("aria-pressed", MODES[i][1] === mode && !flat); b.hidden = (MODES[i][1] === 3 && !(model && model.color)) || (MODES[i][1] === 4 && !cutUp(model)); }); tools.forEach(t => { t.hidden = !model || !!chosen || images(); }); flatButton.hidden = !model || !model.source; flatButton.setAttribute("aria-pressed", flat); flatBox.hidden = !flat || !model || !!chosen || images(); if (flat) tools[1].hidden = true; pull.hidden = !model || !!chosen || images() || flat || mode !== 4; note.hidden = !!chosen || images() || flat; empty.hidden = !images() || !!chosen; welcome.hidden = !!model || !!chosen || images(); }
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
    if (cutUp(m) && !keep) mode = 4;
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
      viewer.show(mesh, color && m.stats ? [0, 0, m.stats.size[2] - base] : null, keep);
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
  function cutNow() {
    const v = {}, ps = schema.params.filter(p => p.key.startsWith("parts.") && (p.tags || []).includes("generate")), rows = [];
    for (const p of ps) v[p.key] = (model.params || {})[p.key] || schema.values[p.key];
    if (v["parts.cut"] === "off") v["parts.cut"] = "normal";
    const body = h("div", { class: "ix-kit" }, h("p", { class: "sub" }, "The whole model stays. Its pieces are added beside it."), ps.map(p => {
      const q = p.key === "parts.cut" ? { ...p, options: p.options.filter(o => o.value !== "off") } : p, c = control(q, v[p.key], x => { v[p.key] = x; rows.forEach(r => r()); }), err = h("p", { class: "err" });
      rows.push(() => { err.textContent = fault(q, v[p.key]); });
      return h("div", { class: "field" }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label)), c.el, err);
    })), id = model.id;
    dialog("Cut into pieces", body, "Cut it", async () => { const j = await api("POST", `/models/${encodeURIComponent(id)}/cut`, v); await poll(); choose("job:" + j.id); });
  }

  function about() {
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
    $("about").replaceChildren(h("div", { class: "top" }, m.source ? h("img", { class: "src", src: url(m.id, "source", m.version), alt: "The picture it was made from" }) : "", h("h2", {}, m.title), m.color ? get2("glb", "GLB with color") : "", get2("obj", "OBJ"), cutUp(m) ? h("button", { type: "button", onclick: () => get2("stl").click() }, "Whole STL") : get2("stl", "Download STL"), cutUp(m) ? h("button", { type: "button", class: "go", onclick: () => h("a", { href: url(m.id, "parts"), download: "" }).click() }, "Download pieces") : ""), parted(m),
      h("dl", { class: "facts" }, facts),
      h("div", { class: "under" }, info.splitter ? h("button", { type: "button", class: "link", onclick: cutNow }, cutUp(m) ? "Cut it again" : "Cut into pieces") : "", m.shape && may ? h("button", { type: "button", class: "link", onclick: resize }, "Change size or base") : "", m.params ? h("button", { type: "button", class: "link", onclick: () => { set(m.params); toast("Its settings are on the left now, seed included."); } }, "Use its settings") : "",
        may ? h("button", { type: "button", class: "link", onclick: rename }, "Rename") : "", may ? h("button", { type: "button", class: "link", onclick: () => remove(model) }, "Delete") : ""));
  }
  function dialog(title, body, action, run, wide) {
    const d = h("dialog", { class: wide ? "wide" : "" }), err = h("p", { class: "bad" });
    const go = async e => { if (e) e.preventDefault(); try { await run(); d.close(); } catch (x) { err.textContent = x.message; } };
    d.append(h("form", { onsubmit: go }, h("h2", {}, title), body, err, h("div", { class: "end" }, h("button", { type: "button", onclick: () => d.close() }, action ? "Cancel" : "Close"), action ? h("button", { class: "go" }, action) : null)));
    d.addEventListener("close", () => d.remove()); document.body.append(d); d.showModal();
  }
  function rename() { const f = h("input", { type: "text", value: model.title, maxLength: 80, "aria-label": "New name" }); dialog("Rename the model", f, "Rename", async () => { model = await api("POST", `/models/${encodeURIComponent(model.id)}/rename`, { title: f.value }); about(); models(); }); }
  function remove(m) { dialog(`Delete ${m.title}?`, h("p", {}, "It moves to the .trash folder on the server, where it can be brought back by hand."), "Delete", async () => { await api("DELETE", "/models/" + encodeURIComponent(m.id)); if (model && model.id === m.id) { model = null; load++; if (viewer) viewer.clear(); note.textContent = ""; } about(); marks(); models(); }); }
  function resize() {
    const v = { ...model.params }, ps = schema.params.filter(p => p.key.startsWith("print.")), rows = [], show = () => rows.forEach(r => r());
    const body = h("div", { class: "ix-kit" }, h("p", { class: "sub" }, "The shape stays the same and the STL is written again, in a few seconds."), ps.map(p => {
      const c = control(p, v[p.key], x => { v[p.key] = x; show(); }), err = h("p", { class: "err" }), el = h("div", { class: "field" }, h("div", { class: "name" }, h("label", { htmlFor: c.id }, p.label)), c.el, err);
      rows.push(() => { el.hidden = !active(p, k => v[k] || "", params); err.textContent = el.hidden ? "" : fault(p, v[p.key]); });
      return el;
    }));
    show();
    dialog("Change size or base", body, "Write the STL again", async () => { const r = await api("POST", `/models/${encodeURIComponent(model.id)}/print`, Object.fromEntries(ps.map(p => [p.key, v[p.key]]))); await open(model.id); models(); if (r.cutting) { await poll(); toast("The pieces are cut again at the new size."); } });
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
      $("models").replaceChildren(...r.items.map(m => h("li", {}, h("button", { type: "button", class: "card", "data-id": m.id, title: m.title, onclick: () => open(m.id) }, h("img", { src: url(m.id, "thumb", m.version), alt: "", loading: "lazy" }), h("b", {}, m.title), h("small", {}, (m.stats ? nice(m.stats.size[2]) + " mm tall" : "") + (cutUp(m) ? `, ${m.parts.parts.length} pieces` : ""))), info.anyone_deletes || host() ? h("div", { class: "acts" }, h("button", { type: "button", onclick: () => remove(m) }, "Delete")) : "")), r.items.length ? "" : h("li", { class: "none" }, find || filter ? "Nothing matches." : "Finished models are kept here."));
      $("pages").replaceChildren(...(r.pages > 1 ? [h("button", { type: "button", disabled: page < 2, "aria-label": "Newer", onclick: () => { page--; models(); } }, "\u2039"), `${page} of ${r.pages}`, h("button", { type: "button", disabled: page >= r.pages, "aria-label": "Older", onclick: () => { page++; models(); } }, "\u203a")] : []));
    }
    markModels();
    return r;
  });
  let findTimer;
  $("find").oninput = () => { clearTimeout(findTimer); findTimer = setTimeout(() => { find = $("find").value; page = 1; drawShelf(); models(); }, 200); };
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
      for (const j of ended) if (!seen.has(j.id)) { if (j.state === "done") { toast(`${j.name} is ready.`); if (!images() && (!chosen || chosen === "job:" + j.id)) open(j.model); } else if (j.state === "failed") toast(`${j.name} failed. ${j.error}`); }
      if (doneNow.some(j => !seen.has(j.id))) models();
    }
    seen = new Set(q.recent.map(j => j.id));
    drawQueue(); refresh(); drawShelf();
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
    const zoom = $("zoom"), size = () => { $("cards").style.setProperty("--card", zoom.value + "px"); store.set("mk-card", zoom.value); };
    zoom.value = store.get("mk-card") || 150; zoom.oninput = size; size();
  }
  function route() {
    const at = ["images", "queue", "model", "settings"].includes(location.hash.slice(1)) ? location.hash.slice(1) : "create";
    for (const p of ["create", "queue", "model", "settings"]) $("page-" + p).hidden = p !== (at === "images" ? "create" : at);
    $("page-create").classList.toggle("images", at === "images");
    if (at === "images" && !chosen.startsWith("pic:")) { chosen = newest(); standing = null; }
    if (at === "create" && !chosen && model && viewer && !viewer.count) open(model.id, true);
    if (at === "images" || at === "create") { drawArt(); about(); marks(); }
    document.querySelectorAll("header nav a").forEach(a => { if (a.hash === "#" + at) a.setAttribute("aria-current", "page"); else a.removeAttribute("aria-current"); });
    if (at === "settings") { lockBar(); if (!editor) editor = InixEditor.mount($("editor"), { base: "/api/settings", headers, onSaved: async () => { await getInfo(); await getSchema(); lockBar(); shown = ""; models(); if (viewer && model) open(model.id, true); } }); }
    if (at === "queue" && queue) drawQueue();
    if (at === "model") drawWeights();
    if (at === "create" && viewer) viewer.draw();
  }
  addEventListener("hashchange", route);
  (async () => {
    $("view").append(welcome, empty, flatBox, stand, opening.el, ...tools, pull, note);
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
    if (r && r.items.length && !model && !chosen && !images()) open(r.items[0].id);
  })();
})();
