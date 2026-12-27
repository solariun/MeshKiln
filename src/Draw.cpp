// SPDX-License-Identifier: MIT
#include "Draw.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unistd.h>

#include "Process.h"
#include "Stb.h"
#include "Util.h"

namespace mk {

namespace {
long long now() { return (long long)std::time(NULL); }

struct File { const char* option; const char* name; double bytes; };
struct Painter {
    const char* id; const char* label; const char* says; const char* page; const char* license;
    const char* get; int steps; const char* cfg; const char* sigmas; File files[4];
};
const Painter kPainters[] = {
    {"turbo", "Qwen-Image 2.1 Turbo", "Faithful: keeps people, clothes and things as they are in your pictures, in eight steps.",
     "https://huggingface.co/Qwen/Qwen-Image-2.1-Turbo", "Qwen Research License: research and evaluation, not commercial", "qwen-turbo", 8, "1.0", "qwen-image-2.1-turbo",
     {{"--diffusion-model", "qwen-image-2.1-turbo-Q8_0.gguf", 7.64e9}, {"--llm", "Qwen3VL-8B-Instruct-Q4_K_M.gguf", 5.03e9},
      {"--llm_vision", "mmproj-Qwen3VL-8B-Instruct-F16.gguf", 1.16e9}, {"--vae", "qwen_image_2.1_vae_bf16.safetensors", 0.68e9}}},
    {"qwen", "Qwen-Image 2.1", "The full version of Turbo, with twenty steps: about four times as slow.",
     "https://huggingface.co/Qwen/Qwen-Image-2.1", "Qwen Research License: research and evaluation, not commercial", "qwen-image", 20, "6.0", NULL,
     {{"--diffusion-model", "qwen_image_2.1-Q8_0.gguf", 7.69e9}, {"--llm", "Qwen3VL-8B-Instruct-Q4_K_M.gguf", 5.03e9},
      {"--llm_vision", "mmproj-Qwen3VL-8B-Instruct-F16.gguf", 1.16e9}, {"--vae", "qwen_image_2.1_vae_bf16.safetensors", 0.68e9}}},
    {"flux2", "FLUX.2 klein 4B", "The quick one: four steps for each picture.",
     "https://huggingface.co/black-forest-labs/FLUX.2-klein-4B", "Apache 2.0", "flux2-klein", 4, "1.0", NULL,
     {{"--diffusion-model", "flux-2-klein-4b-Q8_0.gguf", 4.30e9}, {"--llm", "Qwen3-4B-Q8_0.gguf", 4.28e9},
      {"--vae", "flux2-vae.safetensors", 0.34e9}, {NULL, NULL, 0}}},
    {"flux3", "FLUX.3 klein", "Newer and larger than FLUX.2, with sixteen steps instead of four.",
     "https://huggingface.co/black-forest-labs/flux-3-image-klein", "FLUX licence: read it on its page; not for commercial use", "flux3-klein", 16, "1.0", NULL,
     {{"--diffusion-model", "flux3-image-klein-Q8_0.gguf", 6.15e9}, {"--llm", "Qwen3VL-4B-Instruct-Q8_0.gguf", 4.28e9},
      {"--vae", "flux2-vae.safetensors", 0.34e9}, {NULL, NULL, 0}}},
};
const size_t kCount = sizeof kPainters / sizeof kPainters[0];
const Painter* painter(const std::string& id) {
    for (size_t i = 0; i < kCount; ++i) if (id == kPainters[i].id) return &kPainters[i];
    return NULL;
}
std::string command(const Painter& p) { return std::string("sh tools/get-models.sh ") + p.get + " models-image"; }
// Files that are not there, in words; empty when the model is complete.
std::string missing(const Painter& p, const std::string& dir) {
    std::string m;
    for (int i = 0; i < 4 && p.files[i].name; ++i) if (fileSize(dir + "/" + p.files[i].name) <= 0) m += (m.empty() ? "" : ", ") + std::string(p.files[i].name);
    return m;
}
void sizeOf(const std::string& shape, int& w, int& h) {
    w = shape == "portrait" ? 832 : shape == "landscape" ? 1216 : 1024;
    h = shape == "portrait" ? 1216 : shape == "landscape" ? 832 : 1024;
}
// A sheet is as wide as the one it is drawn from, in about 1.6 million pixels: each view then has as many as a statue alone.
void sheetSize(const std::string& file, int& w, int& h) {
    std::string d;
    int a = 0, b = 0;
    if (!readFile(file, d) || !pictureSize((const unsigned char*)d.data(), (int)d.size(), a, b) || a < 1 || b < 1) return;
    const double r = std::min(3.0, std::max(0.4, (double)a / b)), high = std::sqrt(1.0e6 / r);   // more than a normal picture does not fit in 16 GB with the model
    w = std::max(512, (int)(high * r / 32 + 0.5) * 32);
    h = std::max(512, (int)(high / 32 + 0.5) * 32);
}
std::vector<std::string> named(const std::string& list) {
    std::vector<std::string> v;
    for (size_t at = 0; at < list.size();) { const size_t e = std::min(list.find(',', at), list.size()); v.push_back(list.substr(at, e - at)); at = e + 1; }
    return v;
}
// Two to four different sides, the front first.
bool goodSides(const std::string& list, int cols) {
    const std::vector<std::string> v = named(list);
    if (v.size() < 2 || v.size() > 4 || v[0] != "front" || cols < 1 || cols > (int)v.size()) return false;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != "front" && v[i] != "right" && v[i] != "back" && v[i] != "left") return false;
        for (size_t k = 0; k < i; ++k) if (v[k] == v[i]) return false;
    }
    return true;
}
}  // namespace

Draw::Draw(Settings& s, Queue& q) : settings_(s), queue_(q), work_(s.get("folders.work") + "/pictures"), step_(0), progress_(0), since_(0), ended_(0), stopping_(false) {}
Draw::~Draw() { stop(); }

void Draw::start() { load(); thread_ = std::thread(&Draw::loop, this); }

void Draw::stop() {
    { std::lock_guard<std::mutex> lock(m_); stopping_ = true; }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    keeper_.stop();
}

void Draw::save(const Item& i) const {
    Json o = Json::object(), f = Json::array();
    for (size_t k = 0; k < i.from.size(); ++k) f.push(i.from[k]);
    o.set("prompt", i.prompt).set("owner", i.owner).set("model", i.model).set("shape", i.shape).set("state", i.state).set("error", i.error);
    o.set("seed", i.seed).set("created", i.created).set("started", i.started).set("finished", i.finished).set("from", f);
    if (i.statue) o.set("statue", true).set("used", i.used).set("name", i.name);
    if (!i.sides.empty()) o.set("sides", i.sides).set("cols", i.cols);
    if (i.fell) o.set("fell", i.fell);
    writeFile(dirOf(i.id) + "/picture.json", o.dump());
}

void Draw::load() {
    makeDirs(work_);
    std::string s;
    if (!readFile(work_ + "/times.json", s, 1 << 20) || !Json::parse(s, times_)) times_ = Json::object();
    std::vector<std::string> names = listDir(work_);
    std::sort(names.begin(), names.end());   // an id starts with its time
    std::lock_guard<std::mutex> lock(m_);
    for (size_t k = 0; k < names.size(); ++k) {
        Json o;
        if (!safeId(names[k]) || !readFile(dirOf(names[k]) + "/picture.json", s, 1 << 20) || !Json::parse(s, o)) continue;
        Item i;
        i.id = names[k];
        i.prompt = o.get("prompt").asString(); i.owner = o.get("owner").asString(); i.model = o.get("model").asString();
        i.shape = o.get("shape").asString(); i.state = o.get("state").asString(); i.error = o.get("error").asString();
        i.seed = (long long)o.get("seed").asNumber(); i.created = (long long)o.get("created").asNumber();
        i.started = (long long)o.get("started").asNumber(); i.finished = (long long)o.get("finished").asNumber();
        i.statue = o.get("statue").asBool(); i.used = o.get("used").asBool(); i.name = o.get("name").asString();
        i.sides = o.get("sides").asString(); i.cols = (int)o.get("cols").asNumber();
        const Json f = o.get("from");
        for (size_t n = 0; n < f.size(); ++n) i.from.push_back(f.at(n).asString());
        i.fell = (int)o.get("fell").asNumber();
        // Still "running" means the server fell over while drawing it. Once is bad luck; twice, and it would never end.
        if (i.state == "running") {
            i.state = ++i.fell < 2 ? "waiting" : "failed";
            if (i.fell >= 2) { i.error = "The server stopped twice while drawing this, most likely out of memory. The other requests go on without it."; i.finished = now(); }
            save(i);
        }
        items_.push_back(i);
    }
}

std::string Draw::add(const std::string& prompt, const std::string& owner, const std::string& shape, long long seed,
                      const std::vector<Picture>& from, std::string& err, bool statue, const std::string& name, const std::string& sides, int cols) {
    const Values s = settings_.all();
    Item i;
    i.prompt = cleanText(prompt, 2000);
    i.model = text(s, "draw.model");
    const Painter* p = painter(i.model);
    size_t given = 0;
    for (size_t k = 0; k < from.size(); ++k) given += from[k].side != "original";
    if (statue && given != 1) { err = "A statue is made from one picture."; return ""; }
    if (!sides.empty() && (!statue || !goodSides(sides, cols))) { err = "The sides of a sheet are front first, then any of right, back and left, each once."; return ""; }
    if (i.prompt.empty() && !statue) { err = "Say in words what the picture should show."; return ""; }
    if (shape != "portrait" && shape != "square" && shape != "landscape") { err = "The shape is portrait, square or landscape."; return ""; }
    if (given > 4) { err = "Start from four pictures at most."; return ""; }
    if (!p || !missing(*p, text(s, "draw.models")).empty()) { err = "The files of the picture model are not on the server yet. See the AI model page."; return ""; }
    if (access(text(s, "draw.program").c_str(), X_OK) != 0) { err = "The program that draws is not built. On the server, run: make painter"; return ""; }
    if (freeBytes(text(s, "folders.work")) < (2LL << 30)) { err = "The server's disk is almost full (under 2 GB free)."; return ""; }
    i.statue = statue; i.name = cleanText(name, 80); i.sides = sides; i.cols = sides.empty() ? 0 : cols;
    i.owner = owner; i.shape = shape; i.state = "waiting"; i.created = now();
    i.seed = seed > 0 ? seed : 1 + (long long)(std::strtoul(randomId(4).c_str(), NULL, 16) % 2147483646UL);
    i.id = stamp(i.created) + "-" + randomId(8);   // long: whoever has the address may see the picture
    std::lock_guard<std::mutex> lock(m_);
    int waiting = 0, mine = 0;
    for (Items::const_iterator k = items_.begin(); k != items_.end(); ++k) if (k->state == "waiting") { ++waiting; if (k->owner == owner) ++mine; }
    if (waiting >= integer(s, "queue.max_waiting") || mine >= integer(s, "queue.max_per_person")) { err = "Too many pictures are waiting already. Try again when one is ready."; return ""; }
    if (!makeDirs(dirOf(i.id))) { err = "The server cannot write its work folder."; return ""; }
    for (size_t k = 0; k < from.size(); ++k) {
        const bool sent = from[k].side == "original";
        const std::string f = (sent ? "original" : "from" + num((double)(k + 1))) + "." + from[k].ext;
        if (!writeFile(dirOf(i.id) + "/" + f, from[k].data)) { removeTree(dirOf(i.id)); err = "The picture could not be saved."; return ""; }
        if (!sent) i.from.push_back(f);
    }
    save(i);
    items_.push_back(i);
    cv_.notify_all();
    return i.id;
}

Json Draw::list(const std::string& owner) {
    const Values s = settings_.all();
    const std::string dir = text(s, "draw.models"), on = text(s, "draw.model");
    const bool built = access(text(s, "draw.program").c_str(), X_OK) == 0;
    const int making = queue_.busy();
    std::lock_guard<std::mutex> lock(m_);
    Json out = Json::object(), models = Json::array(), items = Json::array(), state = Json::object(), steps = Json::array();
    bool ready = false;
    std::string label;
    for (size_t i = 0; i < kCount; ++i) {
        const Painter& p = kPainters[i];
        Json m = Json::object(), files = Json::array();
        double bytes = 0;
        for (int k = 0; k < 4 && p.files[k].name; ++k) {
            Json f = Json::object();
            files.push(f.set("name", p.files[k].name).set("bytes", p.files[k].bytes).set("have", fileSize(dir + "/" + p.files[k].name) > 0));
            bytes += p.files[k].bytes;
        }
        const bool here = missing(p, dir).empty();
        if (on == p.id) { ready = here && built; label = p.label; }
        m.set("id", p.id).set("label", p.label).set("says", p.says).set("page", p.page).set("license", p.license).set("bytes", bytes);
        m.set("ready", here).set("used", on == p.id).set("files", files).set("command", mk::command(p)).set("seconds", times_.get(p.id).asNumber());
        m.set("sheet_seconds", times_.get(std::string(p.id) + "-sheet").asNumber());
        models.push(m);
    }
    // What the panel shows while another model is being turned on.
    const char* const kSteps[] = {"Checking its files", "Waiting for the graphics chip", "Loading the part that reads words", "Loading the part that draws", "Drawing a small test"};
    bool drawing = false;
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) drawing = drawing || i->state == "running";
    if (step_ > 0) for (int i = 0; i < 5; ++i) {
        Json o = Json::object();
        const int at = step_ == 6 ? (int)progress_ : step_;   // a failure keeps the step it happened in
        o.set("label", kSteps[i]).set("state", step_ == 5 || i < at ? "done" : i > at ? "todo" : step_ == 6 ? "failed" : "now");
        if (i == at && step_ == 1 && making > 0) o.set("note", num(making) + (making == 1 ? " model is" : " models are") + " being made; this comes right after");
        else if (i == at && step_ == 1 && drawing) o.set("note", "A picture is being drawn; this comes right after");
        steps.push(o);
    }
    const bool changing = step_ > 0 && step_ < 5;
    state.set("online", ready && !changing && step_ != 6).set("changing", changing).set("failed", step_ == 6).set("error", fault_).set("steps", steps);
    state.set("progress", step_ == 5 ? 1.0 : changing ? progress_ : 0.0).set("since", since_).set("ended", ended_).set("model", wanted_.empty() ? on : wanted_);
    if (!built) state.set("error", "The program that draws is not built. On the server, run: make painter");
    int ahead = 0;
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) {
        if (i->owner == owner && !owner.empty()) {
            Json o = Json::object(), f = Json::array();
            for (size_t k = 0; k < i->from.size(); ++k) f.push(i->from[k]);
            const Painter* p = painter(i->model);
            o.set("id", i->id).set("prompt", i->prompt).set("model", p ? p->label : i->model).set("shape", i->shape).set("state", i->state).set("stage", i->stage);
            o.set("progress", i->progress).set("error", i->error).set("seed", i->seed).set("from", i->from.size());
            o.set("created", i->created).set("started", i->started).set("finished", i->finished);
            if (i->statue) o.set("statue", true).set("used", i->used).set("name", i->name).set("sides", i->sides);
            if (i->state == "waiting") o.set("ahead", ahead).set("models", making);
            items.push(o);
        }
        if (i->state == "waiting" || i->state == "running") ++ahead;
    }
    return out.set("now", now()).set("model", on).set("label", label).set("state", state).set("models", models).set("items", items).set("loaded", keeper_.holds(serverCommand(on)));
}

// A sheet of views takes about twice as long as one picture, until one was measured.
double Draw::takes(const Item& i) const {
    const double one = times_.get(i.model).asNumber(), sheet = times_.get(i.model + "-sheet").asNumber();
    return i.sides.empty() ? one : sheet > 0 ? sheet : 2 * one;
}

Json Draw::line(const std::string& owner) {
    std::lock_guard<std::mutex> lock(m_);
    Json out = Json::array();
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->state == "waiting" || i->state == "running") {
        const bool mine = !owner.empty() && i->owner == owner;
        Json o = Json::object();
        o.set("mine", mine).set("state", i->state).set("stage", i->stage).set("progress", i->progress).set("statue", i->statue);
        o.set("sides", i->sides.empty() ? 0 : (int)named(i->sides).size()).set("from", i->from.size()).set("takes", takes(*i));
        o.set("elapsed", i->state == "running" ? now() - i->started : 0);
        if (mine) o.set("id", i->id).set("name", i->statue ? i->name : i->prompt);   // the address opens the picture, and the words are private
        out.push(o);
    }
    return out;
}

bool Draw::remove(const std::string& id, const std::string& owner, std::string& err, bool forget) {
    std::lock_guard<std::mutex> lock(m_);
    for (Items::iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id && !owner.empty() && i->owner == owner) {
        if (i->state == "running") { i->cancel = true; i->forget = i->forget || forget; return true; }
        removeTree(dirOf(id));
        items_.erase(i);
        return true;
    }
    err = "That picture is not here, or somebody else asked for it.";
    return false;
}

// Said for every picture, so that a person who only adds one needs no words. Printing needs form, not color:
// what is drawn or printed on a surface has to become relief or go.
std::string Draw::statueWords(const std::string& more, const std::string& sides, int cols) {
    const std::vector<std::string> v = named(sides);
    std::string all;
    if (!v.empty()) {
        const char* const count[] = {"", "", "two", "three", "four"};
        const char* const seen[][2] = {{"front", "from the front"}, {"right", "from one side"}, {"back", "from behind"}, {"left", "from the other side"}};
        for (size_t i = 0; i < v.size(); ++i) for (size_t k = 0; k < 4; ++k) if (v[i] == seen[k][0]) all += (i ? i + 1 == v.size() ? " and " : ", " : "") + std::string(seen[k][1]);
        all = std::string("The picture is a turnaround sheet: ") + count[v.size()] + " views of one and the same subject, " + all + ((int)v.size() > cols ? ", in rows of two" : ", in one row") +
            ". Keep every view in its place, at its size and turned as it is, with white between them. All views are the same sculpture turned around: the same pose, clothes, hair and things held in each. "
            "From behind no face is seen. ";
    }
    return all + "Turn the main subject of this picture into a matte light grey clay sculpture. Keep who or what it is, the same number of figures, the same pose, the same proportions, "
        "the same expression, the same hair or fur, the same clothes and the same things held, seen from the same camera. Give it real sculpted depth: a face gets round cheeks, clear eyelids, "
        "nose and lips; hair and fur get strands; cloth gets folds; a thing without a face gets none. One even grey colour everywhere, no printed patterns, no writing, no drawn outlines. "
        "If the picture shows only the upper part of a person or animal, make it a bust that ends in a clean flat bottom. Soft studio light from the upper left with clear shadows. "
        "Plain white background with nothing else in it, the whole sculpture visible with some space around it." + (more.empty() ? "" : " Change this: " + more);
}

std::string Draw::again(const std::string& id, const std::string& owner, const std::string& prompt, std::string& err) {
    Item was;
    std::vector<Picture> from;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id && !owner.empty() && i->owner == owner) was = *i;
    }
    if (was.id.empty()) { err = "That picture is not here, or somebody else asked for it."; return ""; }
    for (size_t k = 0; k < was.from.size(); ++k) {
        Picture p;
        p.ext = was.from[k].substr(was.from[k].rfind('.') + 1);
        if (!readFile(dirOf(id) + "/" + was.from[k], p.data)) { err = "The picture it started from is not here any more."; return ""; }
        from.push_back(p);
    }
    Picture sent;
    const std::string o = originalIn(dirOf(id));
    if (!o.empty() && readFile(o, sent.data)) { sent.side = "original"; sent.ext = o.substr(o.rfind('.') + 1); from.push_back(sent); }
    const std::string next = add(was.statue ? prompt : was.prompt, owner, was.shape, 0, from, err, was.statue, was.name, was.sides, was.cols);
    if (!next.empty() && was.statue) approved(id);
    return next;
}

std::string Draw::start(const std::string& id, const std::string& owner) const {
    std::lock_guard<std::mutex> lock(m_);
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id && !owner.empty() && i->owner == owner && !i->from.empty()) { const std::string sent = originalIn(dirOf(id)); return sent.empty() ? dirOf(id) + "/" + i->from[0] : sent; }
    return "";
}

std::string Draw::statue(const std::string& id, const std::string& owner, std::string& name) const {
    std::lock_guard<std::mutex> lock(m_);
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id && !owner.empty() && i->owner == owner && i->statue && i->state == "done") { name = i->name; return file(id); }
    return "";
}

std::vector<Picture> Draw::views(const std::string& id, const std::string& owner, std::string& err) const {
    std::vector<Picture> out;
    std::string sides;
    int cols = 0, w = 0, h = 0;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id && !owner.empty() && i->owner == owner) { sides = i->sides; cols = i->cols; }
    }
    if (sides.empty()) return out;
    const std::vector<std::string> v = named(sides);
    unsigned char* const all = pictureLoad(file(id).c_str(), w, h);
    if (!all) { err = "That statue could not be read."; return out; }
    const int rows = ((int)v.size() + cols - 1) / cols, cw = w / cols, ch = h / rows;
    for (size_t k = 0; k < v.size(); ++k) {
        const int x0 = (int)(k % cols) * cw, y0 = (int)(k / cols) * ch;
        std::vector<unsigned char> cell((size_t)cw * ch * 4);
        for (int y = 0; y < ch; ++y) std::memcpy(&cell[(size_t)y * cw * 4], all + ((size_t)(y0 + y) * w + x0) * 4, (size_t)cw * 4);
        Picture p;
        p.side = v[k]; p.ext = "png";
        const std::string f = dirOf(id) + "/" + p.side + ".png";
        if (!pictureWritePng(f.c_str(), cw, ch, cell.data()) || !readFile(f, p.data)) { err = "The views could not be saved."; out.clear(); break; }
        out.push_back(p);
    }
    pictureFree(all);
    return out;
}

void Draw::approved(const std::string& id) {
    std::lock_guard<std::mutex> lock(m_);
    for (Items::iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id) { i->used = true; save(*i); }
}

std::string Draw::file(const std::string& id) const {
    const std::string f = dirOf(id) + "/out.png";
    return safeId(id) && fileSize(f) > 0 ? f : "";
}

bool Draw::use(const std::string& model, std::string& err) {
    const Painter* p = painter(model);
    if (!p) { err = "There is no picture model called " + cleanText(model, 40) + "."; return false; }
    const std::string gone = missing(*p, settings_.get("draw.models"));
    if (!gone.empty()) { err = std::string(p->label) + " is not on this server yet: " + gone + " missing."; return false; }
    if (access(settings_.get("draw.program").c_str(), X_OK) != 0) { err = "The program that draws is not built. On the server, run: make painter"; return false; }
    std::vector<inix::Problem> wrong;
    Values v;
    v["draw.model"] = model;
    if (!settings_.change(v, wrong)) { err = wrong.empty() ? "The setting could not be saved." : wrong[0].message; return false; }
    std::lock_guard<std::mutex> lock(m_);
    wanted_ = model; tested_ = ""; fault_ = ""; step_ = 1; progress_ = 0; since_ = now(); ended_ = 0;
    cv_.notify_all();
    return true;
}

std::vector<std::string> Draw::command(const std::string& model, const std::string& prompt, int w, int h, int steps, long long seed,
                                       const std::vector<std::string>& from, const std::string& out) const {
    const Values s = settings_.all();
    const Painter* p = painter(model);
    std::vector<std::string> a;
    a.push_back(text(s, "draw.program"));
    if (!p) return a;
    for (int i = 0; i < 4 && p->files[i].name; ++i) { a.push_back(p->files[i].option); a.push_back(text(s, "draw.models") + "/" + p->files[i].name); }
    const std::string o[] = {"-p", prompt, "-W", num(w), "-H", num(h), "--steps", num(steps > 0 ? steps : p->steps), "--cfg-scale", p->cfg,
                             "--sampling-method", "euler", "--seed", num((double)seed), "--diffusion-fa", "--mmap", "-o", out};
    a.insert(a.end(), o, o + sizeof o / sizeof o[0]);
    if (p->sigmas && steps <= 0) { a.push_back("--sigmas"); a.push_back(p->sigmas); }
    for (size_t i = 0; i < from.size(); ++i) { a.push_back("-r"); a.push_back(from[i]); }
    if (integer(s, "engine.threads") > 0) { a.push_back("--threads"); a.push_back(text(s, "engine.threads")); }
    return a;
}

std::vector<std::string> Draw::serverCommand(const std::string& model) const {
    const Values s = settings_.all();
    const Painter* p = painter(model);
    std::vector<std::string> a;
    a.push_back(text(s, "draw.server"));
    if (!p) return a;
    for (int i = 0; i < 4 && p->files[i].name; ++i) { a.push_back(p->files[i].option); a.push_back(text(s, "draw.models") + "/" + p->files[i].name); }
    const std::string o[] = {"--steps", num(p->steps), "--cfg-scale", p->cfg, "--sampling-method", "euler", "--diffusion-fa", "--mmap", "--listen-ip", work_ + "/painter.sock"};
    a.insert(a.end(), o, o + sizeof o / sizeof o[0]);
    if (p->sigmas) { a.push_back("--sigmas"); a.push_back(p->sigmas); }
    if (integer(s, "engine.threads") > 0) { a.push_back("--threads"); a.push_back(text(s, "engine.threads")); }
    return a;
}

Json Draw::request(const std::string&, const std::string& prompt, int w, int h, int steps, long long seed, const std::vector<std::string>& from) {
    Json o = Json::object(), refs = Json::array(), sample = Json::object();
    std::string s;
    for (size_t i = 0; i < from.size(); ++i) if (readFile(from[i], s)) refs.push(base64(s));
    // What is left out is as the program was started: steps, schedule and guidance of the model.
    if (steps > 0) o.set("sample_params", sample.set("sample_steps", steps).set("custom_sigmas", Json::array()));
    return o.set("prompt", prompt).set("width", w).set("height", h).set("seed", seed).set("ref_images", refs).set("output_format", "png");
}

bool Draw::keeps(const std::string& model) const {
    const Values s = settings_.all();
    std::lock_guard<std::mutex> lock(unfit_);
    return on(s, "draw.keep") && cannot_ != model && access(text(s, "draw.server").c_str(), X_OK) == 0;
}

std::string Draw::make(const std::string& model, const std::string& prompt, int w, int h, int steps, long long seed, const std::vector<std::string>& from,
                       const std::string& out, const std::string& log, const std::function<bool()>& halted, const std::function<void(int, double)>& tell) const {
    const Values s = settings_.all();
    if (keeps(model)) {
        const std::string fault = keeper_.draw(serverCommand(model), integer(s, "engine.priority"), real(s, "engine.timeout") * 60, work_ + "/painter.sock", work_ + "/painter.txt",
                                               request(model, prompt, w, h, steps, seed, from), out, [&]() { return stopping_ || halted(); }, tell);
        if (fault.empty() || stopping_ || halted() || startsWith(fault, "Stopped")) {
            writeFile(log, "Drawn by the model kept in memory" + std::string(fault.empty() ? "." : ": " + fault) + "\nSeed " + num((double)seed) + ", " + num(w) + " by " + num(h) + "\n");
            return fault;
        }
        // Too large to stay, perhaps: the way that loads it for each picture needs less.
        std::lock_guard<std::mutex> lock(unfit_);
        cannot_ = model;
    }
    keeper_.stop();
    return run(command(model, prompt, w, h, steps, seed, from, out), log, halted, tell);
}

void Draw::warm() {
    const std::string model = settings_.get("draw.model"), out = work_ + "/warm.png";
    const Painter* p = painter(model);
    if (!keeps(model)) { if (!settings_.on("draw.keep")) keeper_.stop(); return; }
    if (!p || keeper_.holds(serverCommand(model)) || !missing(*p, settings_.get("draw.models")).empty() || !queue_.idle()) return;
    const std::function<bool()> wanted = [&]() {   // somebody has work for the chip: that goes first
        std::lock_guard<std::mutex> lock(m_);
        if (stopping_ || step_ == 1) return true;
        for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->state == "waiting") return true;
        return false;
    };
    if (!queue_.takeChip(wanted)) return;
    make(model, "a stone", 256, 256, 1, 1, std::vector<std::string>(), out, work_ + "/warm.txt", [&]() { return wanted() || queue_.wanted(); }, [](int, double) {});
    queue_.freeChip();
    std::remove(out.c_str());
}

// tell(step, part): step 2 reads the words, 3 loads the painter, 4 draws; part runs from 0 to 1.
std::string Draw::run(const std::vector<std::string>& argv, const std::string& log, const std::function<bool()>& halted,
                      const std::function<void(int, double)>& tell) const {
    std::string last;
    FILE* lf = std::fopen(log.c_str(), "wb");
    std::atomic<bool> halt(false), over(false);
    int step = 2;
    tell(2, 0);
    const std::function<void(const std::string&)> line = [&](const std::string& l) {
        if (lf) { std::fprintf(lf, "%s\n", l.c_str()); std::fflush(lf); }
        const std::string low = lower(l);
        if (low.find("error") != std::string::npos || low.find("failed") != std::string::npos || low.find("out of memory") != std::string::npos) last = cleanText(trim(l), 300);
        if (low.find("sampling started") != std::string::npos) { step = 3; tell(3, 0); return; }   // it loads the painter only now
        const size_t bar = l.rfind('|');
        int k = 0, n = 0;
        if (bar == std::string::npos || std::sscanf(l.c_str() + bar + 1, " %d/%d", &k, &n) != 2 || n <= 0) return;
        if (step >= 3 && l.find('=') != std::string::npos) { step = 4; tell(4, std::min(1.0, (double)k / n)); return; }
        if (step < 4) tell(step, std::min(1.0, (double)k / n));
    };
    std::thread watch([&]() { while (!over) { if (stopping_ || halted()) halt = true; std::this_thread::sleep_for(std::chrono::milliseconds(100)); } });
    const Values s = settings_.all();
    const ProcessResult r = runProcess(argv, integer(s, "engine.priority"), real(s, "engine.timeout") * 60, halt, line);
    over = true;
    watch.join();
    if (lf) std::fclose(lf);
    if (halt) return "Stopped.";
    if (r.timedOut) return "Stopped after " + text(s, "engine.timeout") + " minutes, the limit in Settings.";
    if (r.signal) return "The program that draws crashed (signal " + num(r.signal) + "). Not enough memory is the usual cause.";
    if (!r.started || r.code != 0) return last.empty() ? "The program that draws stopped with code " + num(r.code) + "." : last;
    return "";
}

std::string Draw::colorParts(const std::string& sheet, bool small, const std::string& out, const std::string& log,
                             const std::function<bool()>& halted, const std::function<void(double)>& tell) const {
    // Measured with Turbo, which keeps every outline in place; the others only when it is not here.
    const Values s = settings_.all();
    std::string model = "turbo";
    if (!missing(*painter(model), text(s, "draw.models")).empty()) model = text(s, "draw.model");
    const Painter* p = painter(model);
    if (!p || !missing(*p, text(s, "draw.models")).empty()) return "no picture model is on this server";
    if (access(text(s, "draw.program").c_str(), X_OK) != 0) return "the program that draws is not built";
    // A fixed legend, one colour for each part a model kit would have. Asked for "every separate part" the
    // model colours buckles and knee pads, and the pieces make no sense.
    const std::string words = std::string("The picture shows one grey statue from four sides: front, right, back, left. Repaint it with only ") + (small ? "seven" : "six") + " flat colours, as a map of its main body parts. "
        "RED: the whole head, with face, hair, helmet, hat and horns. " +
        (small ? "BLUE: the whole upper body, with neck, chest and belt. ORANGE: both arms, with shoulder armour, sleeves, elbows, gloves and hands. "
               : "BLUE: the whole upper body, with neck, chest, both arms, sleeves, shoulder armour, elbows, gloves, hands and belt. ") +
        "YELLOW: the whole lower body, with hips, skirt, both legs, trousers, knees, boots and feet. GREEN: the cape, cloak, wings or tail. "
        "MAGENTA: every thing held in a hand, such as a sword or a shield, all of it. CYAN: the stand under the feet. "
        "Each part is one solid colour from edge to edge, without any other colour inside it. The same part has the same colour in all four views. No shading, no light, no lines, no texture. "
        "Keep every outline, pose and position exactly as it is. White background.";
    std::remove(out.c_str());
    const std::string fault = make(model, words, 1024, 1024, 0, 7, std::vector<std::string>(1, sheet), out, log, halted,
                                  [&](int step, double part) { tell(step == 2 ? 0.1 * part : step == 3 ? 0.1 + 0.05 * part : 0.15 + 0.8 * part); });
    if (queue_.busy() > 1) keeper_.stop();   // another model is being made beside this one
    return fault.empty() && fileSize(out) <= 0 ? "no picture came out" : fault;
}

void Draw::test(const std::string& model) {
    const std::string out = work_ + "/test.png";
    std::remove(out.c_str());
    const std::function<bool()> replaced = [&]() { std::lock_guard<std::mutex> lock(m_); return wanted_ != model || step_ >= 5; };
    if (!queue_.takeChip([&]() { return stopping_ || replaced(); })) return;
    std::string fault = make(model, "a small grey stone dragon statue", 256, 256, 2, 1, std::vector<std::string>(), out, work_ + "/test.txt", replaced, [&](int step, double part) {
        std::lock_guard<std::mutex> lock(m_);
        if (wanted_ != model) return;
        step_ = std::max(step_, step);
        progress_ = step == 2 ? 0.1 + 0.3 * part : step == 3 ? 0.4 + 0.3 * part : 0.7 + 0.3 * part;
    });
    queue_.freeChip();
    if (fault.empty() && fileSize(out) <= 0) fault = "The test made no picture.";
    std::lock_guard<std::mutex> lock(m_);
    if (wanted_ != model || stopping_) return;   // yet another one was chosen meanwhile
    tested_ = model; ended_ = now(); fault_ = fault;
    if (fault.empty()) step_ = 5;
    else { progress_ = step_; step_ = 6; }
}

void Draw::paint(Item i) {
    const std::string dir = dirOf(i.id);
    const std::function<bool()> gone = [&]() {
        std::lock_guard<std::mutex> lock(m_);
        for (Items::const_iterator k = items_.begin(); k != items_.end(); ++k) if (k->id == i.id) return k->cancel;
        return true;
    };
    const std::function<void(const std::string&, double, bool)> show = [&](const std::string& stage, double p, bool begin) {
        std::lock_guard<std::mutex> lock(m_);
        for (Items::iterator k = items_.begin(); k != items_.end(); ++k) if (k->id == i.id) {
            if (!stage.empty()) k->stage = stage;
            k->progress = p;
            if (begin) { k->state = "running"; k->started = now(); save(*k); }
        }
    };
    if (!queue_.takeChip([&]() { return stopping_ || gone(); })) return;
    show("Starting", 0, true);
    int w = 0, h = 0;
    sizeOf(i.shape, w, h);
    if (!i.sides.empty() && !i.from.empty()) sheetSize(dir + "/" + i.from[0], w, h);
    std::vector<std::string> from;
    for (size_t k = 0; k < i.from.size(); ++k) from.push_back(dir + "/" + i.from[k]);
    std::remove((dir + "/out.png").c_str());
    std::string fault = make(i.model, i.statue ? statueWords(i.prompt, i.sides, i.cols) : i.prompt, w, h, 0, i.seed, from, dir + "/out.png", dir + "/log.txt", gone, [&](int step, double part) {
        show(step < 4 ? "Loading the model" : part >= 1 ? "Finishing" : "Drawing", step == 2 ? 0.1 * part : step == 3 ? 0.1 + 0.05 * part : 0.15 + 0.8 * part, false);
    });
    queue_.freeChip();
    if (fault.empty() && fileSize(dir + "/out.png") <= 0) fault = "The program that draws made no picture.";
    std::lock_guard<std::mutex> lock(m_);
    for (Items::iterator k = items_.begin(); k != items_.end(); ++k) if (k->id == i.id) {
        k->stage = "";
        if (stopping_ && !k->cancel && !fault.empty()) { k->state = "waiting"; k->started = 0; save(*k); break; }
        k->finished = now();
        k->state = k->cancel ? "cancelled" : fault.empty() ? "done" : "failed";
        k->error = k->state == "failed" ? fault : "";
        if (k->state == "done") {
            const std::string kind = k->model + (k->sides.empty() ? "" : "-sheet");
            const double t = (double)(k->finished - k->started), old = times_.get(kind).asNumber();
            k->progress = 1;
            times_.set(kind, old > 0 ? 0.6 * old + 0.4 * t : t);
            writeFile(work_ + "/times.json", times_.dump());
        }
        save(*k);
        if (k->forget) { removeTree(dir); items_.erase(k); }
        break;
    }
    prune();
}

void Draw::prune() {   // with m_ held
    int keep = std::max(10, integer(settings_.all(), "queue.keep_finished"));
    std::vector<Items::iterator> old;
    for (Items::iterator i = items_.end(); i != items_.begin();) { --i; if (i->state != "waiting" && i->state != "running" && --keep < 0) old.push_back(i); }
    for (size_t k = 0; k < old.size(); ++k) { removeTree(dirOf(old[k]->id)); items_.erase(old[k]); }
}

void Draw::loop() {
    for (;;) {
        Item next;
        std::string model;
        bool idle = false;
        {
            std::unique_lock<std::mutex> lock(m_);
            while (!stopping_) {
                if (step_ == 1 && tested_ != wanted_) { model = wanted_; break; }
                Items::iterator i = items_.begin();
                while (i != items_.end() && i->state != "waiting") ++i;
                if (i != items_.end()) { next = *i; break; }
                if (cv_.wait_for(lock, std::chrono::seconds(5)) == std::cv_status::timeout) { idle = true; break; }
            }
            if (stopping_) return;
        }
        if (idle) warm();
        else if (!model.empty()) test(model);
        else paint(next);
    }
}

}  // namespace mk
