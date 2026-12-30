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

#include "Memory.h"
#include "Process.h"
#include "Stb.h"
#include "Util.h"

namespace mk {

namespace {
const char* const kNoRoom = "There is no room for that many copies of the picture model.";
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
// Qwen-Image at full precision: its two large files as F16 instead of Q8, and Q8 instead of Q4. Twice the memory,
// for a graphics chip that has it; there it is also the quicker one, since nothing is unpacked while it draws.
struct Full { const char* id; const char* get; File files[2]; };
const Full kFull[] = {
    {"turbo", "qwen-turbo-full", {{"--diffusion-model", "qwen-image-2.1-turbo-F16.gguf", 14.23e9}, {"--llm", "Qwen3VL-8B-Instruct-Q8_0.gguf", 8.71e9}}},
    {"qwen", "qwen-image-full", {{"--diffusion-model", "qwen-image-2.1-F16.gguf", 14.23e9}, {"--llm", "Qwen3VL-8B-Instruct-Q8_0.gguf", 8.71e9}}},
};
const Full* fullOf(const Painter& p) {
    for (size_t i = 0; i < sizeof kFull / sizeof kFull[0]; ++i) if (std::string(p.id) == kFull[i].id) return &kFull[i];
    return NULL;
}
File fileOf(const Painter& p, int i, bool full) {
    const Full* const f = full ? fullOf(p) : NULL;
    return f && i < 2 ? f->files[i] : p.files[i];
}
// Files that are not there, in words; empty when the model is complete.
std::string missing(const Painter& p, const std::string& dir, bool full = false) {
    std::string m;
    for (int i = 0; i < 4 && p.files[i].name; ++i) if (fileSize(dir + "/" + fileOf(p, i, full).name) <= 0) m += (m.empty() ? "" : ", ") + std::string(fileOf(p, i, full).name);
    return m;
}
// Full precision is used when it is asked for and all of it is here; a model without such files is as it is.
bool precise(const Painter& p, const Values& s) { return text(s, "draw.precision") == "full" && fullOf(p) && missing(p, text(s, "draw.models"), true).empty(); }
// What keeps this model from drawing, with the files it would use.
std::string lacks(const Painter& p, const Values& s) { return precise(p, s) ? std::string() : missing(p, text(s, "draw.models")); }
// On Linux the drawing program times two ways to turn its result into a picture and takes the faster one. They are
// nearly equal, so it is a toss-up, but one needs three times the memory: with the model kept beside it that is more
// than the graphics chip has, which then hangs and leaves rubbish. So the small one is fixed.
void lean(std::vector<std::string>& a) {
#ifdef __APPLE__
    (void)a;
#else
    a.push_back("--conv-direct"); a.push_back("auto,vae=on");
#endif
}
// Grey clay has next to no color (1 to 4 of 255 on average); the rubbish of a chip that hung has a lot (142).
// A painted statue has colors of its own, but white around it: there only its two upper corners are looked at.
bool colorful(const std::string& file, bool painted) {
    int w = 0, h = 0;
    unsigned char* const p = pictureLoad(file.c_str(), w, h);
    if (!p) return false;
    const int cw = painted ? std::max(1, w / 16) : w, ch = painted ? std::max(1, h / 16) : h;
    bool all = w > 0 && h > 0;
    for (int side = 0; side < (painted ? 2 : 1) && all; ++side) {
        double sum = 0;
        for (int y = 0; y < ch; ++y) for (int x = 0; x < cw; ++x) { const unsigned char* c = p + 4 * ((size_t)y * w + (side ? w - cw + x : x)); sum += std::max(c[0], std::max(c[1], c[2])) - std::min(c[0], std::min(c[1], c[2])); }
        all = sum / ((double)cw * ch) > 50;
    }
    pictureFree(p);
    return all;
}
// A picture on 96 by 96 points, each the mean color of its part; false where it cannot be read or is smaller than that.
const int kPoints = 96;
bool points(const std::string& file, std::vector<double>& c, int* w = NULL, int* h = NULL) {
    int a = 0, b = 0;
    unsigned char* const p = pictureLoad(file.c_str(), a, b);
    const bool good = p && a >= kPoints && b >= kPoints;
    if (good) {
        const int n = kPoints;
        c.assign((size_t)n * n * 3, 0);
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            const int x0 = x * a / n, x1 = (x + 1) * a / n, y0 = y * b / n, y1 = (y + 1) * b / n;
            double sum[3] = {0, 0, 0};
            for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u) for (int j = 0; j < 3; ++j) sum[j] += p[4 * ((size_t)v * a + u) + j];
            for (int j = 0; j < 3; ++j) c[((size_t)y * n + x) * 3 + j] = sum[j] / ((double)(x1 - x0) * (y1 - y0));
        }
    }
    pictureFree(p);
    if (w) *w = a;
    if (h) *h = b;
    return good;
}
// What differs from the white around it is the sculpture. The white is the lightest of the four corners: a statue that is cut
// off may cover one or two of them.
bool onIt(const std::vector<double>& c, int i, const double* white) {
    double far = 0;
    for (int j = 0; j < 3; ++j) far = std::max(far, std::fabs(c[(size_t)i * 3 + j] - white[j]));
    return far > 24;
}
const double* whiteOf(const std::vector<double>& c) {
    const int n = kPoints, at[] = {0, n - 1, n * (n - 1), n * n - 1};
    const double* best = &c[0];
    for (int k = 1; k < 4; ++k) { const double* q = &c[(size_t)at[k] * 3]; if (q[0] + q[1] + q[2] > best[0] + best[1] + best[2]) best = q; }
    return best;
}
// A statue that runs out of its picture gives a model with a side sliced off (E74). How many of the 96 points along one edge
// of the picture the sculpture covers, on the edge where that is most: 0 for a statue with white all around, 15 to 79 for the
// cut ones that were measured, 1 for a whisker that reaches the edge.
// `wide`: how many times as wide as tall the box around the sculpture is, in points; 0 where there is none.
int offEdge(const std::string& file, double* wide = NULL) {
    std::vector<double> c;
    if (wide) *wide = 0;
    if (!points(file, c)) return 0;
    const int n = kPoints;
    const double* const white = whiteOf(c);
    int most = 0, edge[4] = {0, 0, 0, 0}, x0 = n, x1 = -1, y0 = n, y1 = -1;
    for (int i = 0; i < n; ++i) { edge[0] += onIt(c, i, white); edge[1] += onIt(c, n * (n - 1) + i, white); edge[2] += onIt(c, i * n, white); edge[3] += onIt(c, i * n + n - 1, white); }
    for (int k = 0; k < 4; ++k) most = std::max(most, edge[k]);
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) if (onIt(c, y * n + x, white)) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (wide && x1 >= x0) *wide = (double)(x1 - x0 + 1) / (y1 - y0 + 1);
    return most;
}
const int kEdge = 4;   // more points than this on one edge, and the statue is drawn once more
// Asked for another side, the picture model at times gives the front once more (E73). Both pictures are looked at on 96 by 96
// points. A front drawn again covers the same points (0.98 and 0.99 of them, measured) in nearly the same colors (4 and 6 of
// 255 apart); a true other side covers at most 0.82 and is 40 to 80 apart.
bool frontAgain(const std::string& front, const std::string& side) {
    std::vector<double> c[2];
    int w = 0, h = 0, a = 0, b = 0;
    if (!points(front, c[0], &w, &h) || !points(side, c[1], &a, &b) || w != a || h != b) return false;
    long both = 0, either = 0;
    double apart = 0;
    for (int i = 0; i < kPoints * kPoints; ++i) {
        const bool on[2] = {onIt(c[0], i, &c[0][0]), onIt(c[1], i, &c[1][0])};
        double d = 0;
        for (int j = 0; j < 3; ++j) d += std::fabs(c[0][(size_t)i * 3 + j] - c[1][(size_t)i * 3 + j]) / 3;
        both += on[0] && on[1]; either += on[0] || on[1];
        if (on[0] || on[1]) apart += d;
    }
    return either > 0 && (double)both / either > 0.9 && apart / either < 20;
}
// Pictures of one size in equal cells, read like a page.
bool join(const std::vector<std::string>& files, int cols, const std::string& out) {
    int w = 0, h = 0;
    std::vector<unsigned char> all;
    const int rows = ((int)files.size() + cols - 1) / cols;
    for (size_t k = 0; k < files.size(); ++k) {
        int a = 0, b = 0;
        unsigned char* const p = pictureLoad(files[k].c_str(), a, b);
        if (!k && p) { w = a; h = b; all.assign((size_t)w * cols * h * rows * 4, 255); }
        const bool good = p && a == w && b == h;
        for (int y = 0; good && y < h; ++y) std::memcpy(&all[((size_t)(k / cols * h + y) * w * cols + k % cols * w) * 4], p + (size_t)y * w * 4, (size_t)w * 4);
        if (p) pictureFree(p);
        if (!good) return false;
    }
    return !files.empty() && pictureWritePng(out.c_str(), w * cols, h * rows, all.data());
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

bool sameView(const std::string& front, const std::string& side) { return frontAgain(front, side); }
int edgePoints(const std::string& file) { return offEdge(file); }

Draw::Draw(Settings& s, Queue& q) : settings_(s), queue_(q), work_(s.get("folders.work") + "/pictures"), room_(kCopies), step_(0), progress_(0), since_(0), ended_(0), stopping_(false) {
    for (int k = 0; k < kCopies; ++k) busy_[k] = false;
}
Draw::~Draw() { stop(); }

void Draw::start() {
    load();
    for (int k = 0; k < kCopies; ++k) threads_[k] = std::thread(&Draw::loop, this, k);
}

void Draw::stop() {
    { std::lock_guard<std::mutex> lock(m_); stopping_ = true; }
    cv_.notify_all();
    for (int k = 0; k < kCopies; ++k) if (threads_[k].joinable()) threads_[k].join();
    for (int k = 0; k < kCopies; ++k) keepers_[k].stop();
}

void Draw::clear(bool all) {
    for (int k = 1; k < kCopies; ++k) keepers_[k].stop();
    if (all || !settings_.on("draw.beside")) keepers_[0].stop();
}

static double chipBytes() { return chipLimit(); }

// While it draws a copy holds its files and about 7 GB of work: 20.5 GB measured for Turbo, 29.6 GB at full precision (spec.md, E56).
static const double kWork = 7.5 * 1073741824.0;

static double filesOf(const Painter& p, const Values& s) {
    double sum = 0;
    for (int i = 0; i < 4 && p.files[i].name; ++i) sum += fileOf(p, i, precise(p, s)).bytes;
    return sum;
}

int Draw::fit() const {
    const Values s = settings_.all();
    const Painter* p = painter(text(s, "draw.model"));
    const double chip = chipBytes();
    if (!p || chip <= 0) return 0;
    return std::max(1, (int)(chip / (filesOf(*p, s) + kWork)));
}

Json Draw::room() const {
    const Values s = settings_.all();
    Json all = Json::object();
    for (size_t i = 0; i < kCount; ++i) {
        const Painter& p = kPainters[i];
        Json o = Json::object();
        for (int full = 0; full < 2; ++full) {
            if (full && !fullOf(p)) continue;
            double files = 0;
            for (int k = 0; k < 4 && p.files[k].name; ++k) files += fileOf(p, k, full != 0).bytes;
            o.set(full ? "full" : "standard", Json::object().set("files", files).set("each", files + kWork));
        }
        // Only these were measured while they drew (spec.md, E56): the others are not turned away on a guess.
        all.set(p.id, o.set("measured", std::string(p.id) == "turbo" || std::string(p.id) == "qwen"));
    }
    const Painter* now = painter(text(s, "draw.model"));
    return Json::object().set("chip", chipBytes()).set("painters", all).set("painter", text(s, "draw.model")).set("precision", now && precise(*now, s) ? "full" : "standard")
        .set("copies", together()).set("beside", on(s, "draw.keep") && on(s, "draw.beside"));
}

Json Draw::plan() const {
    const Values s = settings_.all();
    const Painter* p = painter(text(s, "draw.model"));
    if (!p) return Json::object();
    const double files = filesOf(*p, s);
    return Json::object().set("copies", together()).set("each", files + kWork).set("kept", on(s, "draw.keep") && on(s, "draw.beside") ? files : 0.0);
}

int Draw::together() const {
    const Values s = settings_.all();
    const std::string key = text(s, "draw.model") + "/" + text(s, "draw.precision") + "/" + text(s, "draw.concurrent");
    const int fits = fit();
    std::lock_guard<std::mutex> lock(unfit_);
    if (key != roomFor_) { roomFor_ = key; room_ = kCopies; }   // something changed: what fits is found out anew
    return std::max(1, std::min(std::min(std::min(integer(s, "draw.concurrent"), (int)kCopies), room_), fits ? fits : (int)kCopies));
}

void Draw::save(const Item& i) const {
    Json o = Json::object(), f = Json::array();
    for (size_t k = 0; k < i.from.size(); ++k) f.push(i.from[k]);
    o.set("prompt", i.prompt).set("owner", i.owner).set("model", i.model).set("shape", i.shape).set("state", i.state).set("error", i.error);
    o.set("seed", i.seed).set("created", i.created).set("started", i.started).set("finished", i.finished).set("from", f);
    if (i.statue) o.set("statue", true).set("used", i.used).set("name", i.name);
    if (!i.sides.empty()) o.set("sides", i.sides).set("cols", i.cols);
    if (i.turn) o.set("turn", true);
    if (i.color) o.set("color", true);
    if (i.base) o.set("base", true);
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
        i.sides = o.get("sides").asString(); i.cols = (int)o.get("cols").asNumber(); i.turn = o.get("turn").asBool(); i.base = o.get("base").asBool(); i.color = o.get("color").asBool();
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
                      const std::vector<Picture>& from, std::string& err, bool statue, const std::string& name, const std::string& given_sides, int given_cols, const std::string& others, bool base, bool color) {
    const Values s = settings_.all();
    Item i;
    i.prompt = cleanText(prompt, 2000);
    i.model = text(s, "draw.model");
    const Painter* p = painter(i.model);
    size_t given = 0;
    for (size_t k = 0; k < from.size(); ++k) given += from[k].side != "original";
    if (statue && given != 1) { err = "A statue is made from one picture."; return ""; }
    if (others != "off" && others != "back" && others != "all") { err = "The other sides to draw are off, back or all."; return ""; }
    const bool turn = others != "off" && statue && given_sides.empty();   // a picture that has its views already keeps them
    // One tall figure beside the other, or two rows for one as wide as it is high.
    const std::string sides = !turn ? given_sides : others == "back" ? "front,back" : "front,right,back,left";
    const int cols = !turn ? given_cols : others == "all" && shape == "portrait" ? 4 : 2;
    if (!sides.empty() && (!statue || !goodSides(sides, cols))) { err = "The sides of a sheet are front first, then any of right, back and left, each once."; return ""; }
    if (i.prompt.empty() && !statue) { err = "Say in words what the picture should show."; return ""; }
    if (shape != "portrait" && shape != "square" && shape != "landscape") { err = "The shape is portrait, square or landscape."; return ""; }
    if (given > 4) { err = "Start from four pictures at most."; return ""; }
    if (!p || !lacks(*p, s).empty()) { err = "The files of the picture model are not on the server yet. See the AI model page."; return ""; }
    if (access(text(s, "draw.program").c_str(), X_OK) != 0) { err = "The program that draws is not built. On the server, run: make painter"; return ""; }
    if (freeBytes(text(s, "folders.work")) < (2LL << 30)) { err = "The server's disk is almost full (under 2 GB free)."; return ""; }
    i.statue = statue; i.name = cleanText(name, 80); i.sides = sides; i.cols = sides.empty() ? 0 : cols; i.turn = turn; i.base = base && statue; i.color = color && statue;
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
        const bool here = lacks(p, s).empty();
        if (on == p.id) { ready = here && built; label = p.label; }
        m.set("id", p.id).set("label", p.label).set("says", p.says).set("page", p.page).set("license", p.license).set("bytes", bytes);
        if (const Full* const f = fullOf(p)) {
            Json full = Json::object();
            m.set("full", full.set("bytes", bytes - p.files[0].bytes - p.files[1].bytes + f->files[0].bytes + f->files[1].bytes).set("have", missing(p, dir, true).empty())
                                .set("command", std::string("sh tools/get-models.sh ") + f->get + " models-image"));
        }
        m.set("precise", precise(p, s));
        m.set("ready", here).set("used", on == p.id).set("files", files).set("command", mk::command(p)).set("seconds", times_.get(p.id).asNumber());
        m.set("sheet_seconds", times_.get(std::string(p.id) + "-sheet").asNumber()).set("back_seconds", takes(p.id, false, 2)).set("turn_seconds", takes(p.id, false, 4));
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
            if (i->statue) o.set("statue", true).set("used", i->used).set("name", i->name).set("sides", i->sides).set("turn", turned(*i)).set("base", i->base).set("color", i->color);
            if (i->state == "waiting") o.set("ahead", ahead).set("models", making);
            items.push(o);
        }
        if (i->state == "waiting" || i->state == "running") ++ahead;
    }
    return out.set("now", now()).set("model", on).set("label", label).set("state", state).set("models", models).set("items", items).set("loaded", keepers_[0].holds(serverCommand(on))).set("precision", text(s, "draw.precision")).set("together", together()).set("fit", fit());
}

// Until one was measured, a sheet of views is taken to need twice the time of one picture, and each other side drawn from one picture as much again.
double Draw::takes(const std::string& model, bool sheet, int turned) const {
    const double one = times_.get(model).asNumber(), many = times_.get(model + "-sheet").asNumber(), all = times_.get(model + (turned == 2 ? "-back" : "-turn")).asNumber();
    if (turned) return all > 0 ? all : turned * one;
    return !sheet ? one : many > 0 ? many : 2 * one;
}
double Draw::takes(const Item& i) const { return takes(i.model, !i.sides.empty(), i.turn ? (int)named(i.sides).size() : 0); }

Json Draw::line(const std::string& owner) {
    std::lock_guard<std::mutex> lock(m_);
    Json out = Json::array();
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->state == "waiting" || i->state == "running") {
        const bool mine = !owner.empty() && i->owner == owner;
        Json o = Json::object();
        o.set("mine", mine).set("state", i->state).set("stage", i->stage).set("progress", i->progress).set("statue", i->statue).set("color", i->color);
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
// Grey clay shows the form best. Painted in the colors of the picture, a colored copy can be made from it.
std::string Draw::statueWords(const std::string& more, const std::string& sides, int cols, bool base, bool color) {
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
    return all + (color ? "Turn the main subject of this picture into a painted sculpture, like a hand-painted collector's figure. " : "Turn the main subject of this picture into a matte light grey clay sculpture. ") + std::string("Keep who or what it is, the same number of figures, the same pose, the same proportions, "
        "the same expression, the same hair or fur, the same clothes and the same things held, seen from the same camera. Give it real sculpted depth: a face gets round cheeks, clear eyelids, "
        "nose and lips; hair and fur get strands; cloth gets folds; a thing without a face gets none. ") +
        (color ? "Paint every part in its own true colour from the picture, and leave nothing grey or clay-coloured that is not grey in the picture: the hair and the beard have the colour of the hair in the picture, "
                 "the skin the colour of the skin, and the eyes, the glasses, every piece of clothing and every thing held the colours they have there, dark where they are dark. Matte paint, with the patterns and writing that the picture shows and no others, no drawn outlines. "
               : "One even grey colour everywhere, no printed patterns, no writing, no drawn outlines. ") +
        "If the picture shows only the upper part of a person or animal, make it a bust that ends in a clean flat bottom. " + (color ? "Soft, even studio light without hard shadows. " : "Soft studio light from the upper left with clear shadows. ") +
        "Plain white background with nothing else in it, the whole sculpture visible with some space around it." +
        (base ? std::string(" The sculpture stands on a low, flat, round base of the same ") + (color ? "material in plain light grey" : "clay") + (", a plain disc a little wider than the feet") + (v.empty() ? "." : ", the same in every view.") : "") + (more.empty() ? "" : " Change this: " + more);
}

// One side of a finished statue. Each is a picture of its own: on one sheet, two people melted into one.
std::string Draw::turnWords(const std::string& side, const std::string& more, bool base, bool color) {
    const bool right = side == "right";
    const std::string near = right ? "right" : "left", far = right ? "left" : "right";
    std::string all = std::string("The picture shows a finished ") + (color ? "painted" : "grey clay") + " sculpture from the front. Show the same sculpture from ";
    // A bust got two whole men for a back (E59): asked for "a separate body with legs" for each figure, the model made bodies.
    const std::string same = "Nothing is added to the sculpture and nothing is left out: it ends where it ends in the picture, so a bust that stops at the chest stays a bust, with no body, legs or feet under it, "
        "and it is as large in the new picture as in this one. There are exactly as many figures as the picture shows, each of them once. ";
    if (side == "back") all += "behind, as if the camera had walked half way around it. " + same + "Every person, animal and thing is seen from behind with its own head, hair and clothes, "
        "and who stood on the left now stands on the right. No face is seen. "
        // From behind the order in depth turns around too, and a name plate at the front is not seen. With these two sentences a scene
        // that had come back as its own front twice came back turned, and a group of five lost its mirrored logo; a third one, that the
        // outline is the picture's mirrored, gave the group a face and the whole logo back, so it is not here (E73).
        "Who stood nearest the camera is now farthest away, and is hidden wholly or in part by those who stood behind, who are now nearest and seen whole. "
        "Writing, signs and name plates that face the front are not seen from behind. ";
    else all += "its side, as if the camera had walked a quarter of the way around it to the " + near + ". What looked at the camera before now looks towards the " + far + " edge of the picture and is seen in profile. " + same +
        "Every person, animal and thing is seen from the side with its own head, hair and clothes: who stood on the " + near + " is now nearest and covers part of who stood on the " + far + ", who shows behind. ";
    return all + "The same pose, sizes, hair, clothes and things held. Everybody has two arms, and they stay where the picture shows them: a hand that is seen in front stays in front, "
        "hidden behind its own body, and no arm lies around anybody unless the picture shows it. " +
        (color ? "Every part keeps the colour it has in the picture, in the same matte paint, with no new patterns and no new writing. Soft, even studio light without hard shadows. "
               : "One even matte light grey clay everywhere, no colours, no printed patterns, no writing. Soft studio light from the upper left with clear shadows. ") +
        "Plain white background with nothing else in it, the sculpture as large in the picture as it is now" + (base ? ", on its low flat round base." : ".") + (more.empty() ? "" : " Change this: " + more);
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
    const std::string next = add(was.statue ? prompt : was.prompt, owner, was.shape, 0, from, err, was.statue, was.name, was.turn ? "" : was.sides, was.cols, turned(was), was.base, was.color);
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

void Draw::how(const std::string& id, std::string& turn, bool& base, bool& color) const {
    std::lock_guard<std::mutex> lock(m_);
    for (Items::const_iterator i = items_.begin(); i != items_.end(); ++i) if (i->id == id) { turn = turned(*i); base = i->base; color = i->color; }
}

std::string Draw::file(const std::string& id) const {
    const std::string f = dirOf(id) + "/out.png";
    return safeId(id) && fileSize(f) > 0 ? f : "";
}

bool Draw::use(const std::string& model, const std::string& precision, std::string& err) {
    const Painter* p = painter(model);
    if (!p) { err = "There is no picture model called " + cleanText(model, 40) + "."; return false; }
    if (!precision.empty() && precision != "standard" && precision != "full") { err = "The precision is standard or full."; return false; }
    Values to = settings_.all();
    if (!precision.empty()) to["draw.precision"] = precision;
    const std::string dir = settings_.get("draw.models");
    // Asked for by name, full precision must be here; left as it was, a model without it draws with what it has.
    std::string gone = precision == "full" && fullOf(*p) ? missing(*p, dir, true) : lacks(*p, to);
    if (!gone.empty()) { err = std::string(p->label) + (precision == "full" ? " at full precision" : "") + " is not on this server yet: " + gone + " missing."; return false; }
    if (access(settings_.get("draw.program").c_str(), X_OK) != 0) { err = "The program that draws is not built. On the server, run: make painter"; return false; }
    std::vector<inix::Problem> wrong;
    Values v;
    v["draw.model"] = model;
    if (!precision.empty()) v["draw.precision"] = precision;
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
    for (int i = 0; i < 4 && p->files[i].name; ++i) { a.push_back(p->files[i].option); a.push_back(text(s, "draw.models") + "/" + fileOf(*p, i, precise(*p, s)).name); }
    const std::string o[] = {"-p", prompt, "-W", num(w), "-H", num(h), "--steps", num(steps > 0 ? steps : p->steps), "--cfg-scale", p->cfg,
                             "--sampling-method", "euler", "--seed", num((double)seed), "--diffusion-fa", "--mmap", "-o", out};
    a.insert(a.end(), o, o + sizeof o / sizeof o[0]);
    lean(a);
    if (p->sigmas && steps <= 0) { a.push_back("--sigmas"); a.push_back(p->sigmas); }
    for (size_t i = 0; i < from.size(); ++i) { a.push_back("-r"); a.push_back(from[i]); }
    if (integer(s, "engine.threads") > 0) { a.push_back("--threads"); a.push_back(text(s, "engine.threads")); }
    return a;
}

std::vector<std::string> Draw::serverCommand(const std::string& model, int copy) const {
    const Values s = settings_.all();
    const Painter* p = painter(model);
    std::vector<std::string> a;
    a.push_back(text(s, "draw.server"));
    if (!p) return a;
    for (int i = 0; i < 4 && p->files[i].name; ++i) { a.push_back(p->files[i].option); a.push_back(text(s, "draw.models") + "/" + fileOf(*p, i, precise(*p, s)).name); }
    const std::string o[] = {"--steps", num(p->steps), "--cfg-scale", p->cfg, "--sampling-method", "euler", "--diffusion-fa", "--mmap", "--listen-ip", kept(copy, ".sock")};
    a.insert(a.end(), o, o + sizeof o / sizeof o[0]);
    lean(a);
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
                       const std::string& out, const std::string& log, const std::function<bool()>& halted, const std::function<void(int, double)>& tell, int copy) const {
    const Values s = settings_.all();
    if (keeps(model)) {
        const std::string fault = keepers_[copy].draw(serverCommand(model, copy), integer(s, "engine.priority"), real(s, "engine.timeout") * 60, kept(copy, ".sock"), kept(copy, ".txt"),
                                                      request(model, prompt, w, h, steps, seed, from), out, [&]() { return stopping_ || halted(); }, tell);
        if (fault.empty() || stopping_ || halted() || startsWith(fault, "Stopped")) {
            writeFile(log, "Drawn by the model kept in memory" + std::string(copy ? ", copy " + num(copy + 1) : "") + (fault.empty() ? "." : ": " + fault) + "\nSeed " + num((double)seed) + ", " + num(w) + " by " + num(h) + "\n");
            return fault;
        }
        // It fell while other copies were in memory: that many do not fit. The picture is drawn again with fewer.
        int others = 0;
        for (int k = 0; k < kCopies; ++k) others += k != copy && keepers_[k].alive();
        std::lock_guard<std::mutex> lock(unfit_);
        if (Keeper::fell(fault) && others) { room_ = std::min(room_, others); return kNoRoom; }
        // Too large to stay, perhaps: the way that loads it for each picture needs less.
        if (!copy) cannot_ = model;
    }
    keepers_[copy].stop();
    return run(command(model, prompt, w, h, steps, seed, from, out), log, halted, tell);
}

void Draw::warm() {
    const std::string model = settings_.get("draw.model"), out = work_ + "/warm.png";
    const Painter* p = painter(model);
    if (!keeps(model)) { if (!settings_.on("draw.keep")) keepers_[0].stop(); return; }
    if (!p || keepers_[0].holds(serverCommand(model)) || !lacks(*p, settings_.all()).empty() || !queue_.idle()) return;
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

// A fixed legend, one colour for each part a model kit would have. Asked for "every separate part" the
// model colours buckles and knee pads, and the pieces make no sense. A person's own list says "pieces" (E79).
std::string Draw::partsWords(const std::string& list, bool small) {
    std::vector<Piece> rows;
    std::string err;
    const bool own = !list.empty() && piecesOf(list, rows, err);
    if (!own) piecesOf(usualPieces(small), rows, err);
    const char* const count[] = {"", "", "two", "three", "four", "five", "six", "seven", "eight"};
    const std::string part = own ? "piece" : "part";
    std::string words = std::string("The picture shows one grey statue from four sides: front, right, back, left. Repaint it with only ") + count[rows.size()] + " flat colours, " +
        (own ? "as a map of the pieces of a model kit. " : "as a map of its main body parts. ");
    for (size_t i = 0; i < rows.size(); ++i) words += rows[i].color + ": " + rows[i].words + ". ";
    return words + "Each " + part + " is one solid colour from edge to edge, without any other colour inside it. The same " + part + " has the same colour in all four views. "
        "No shading, no light, no lines, no texture. Keep every outline, pose and position exactly as it is. White background.";
}

std::string Draw::colorParts(const std::string& sheet, bool small, const std::string& list, int again, const std::string& out, const std::string& log,
                             const std::function<bool()>& halted, const std::function<void(double)>& tell) const {
    // Measured with Turbo, which keeps every outline in place; the others only when it is not here.
    const Values s = settings_.all();
    std::string model = "turbo";
    if (!lacks(*painter(model), s).empty()) model = text(s, "draw.model");
    const Painter* p = painter(model);
    if (!p || !lacks(*p, s).empty()) return "no picture model is on this server";
    if (access(text(s, "draw.program").c_str(), X_OK) != 0) return "the program that draws is not built";
    const std::string words = partsWords(list, small);
    std::remove(out.c_str());
    const std::string fault = make(model, words, 1024, 1024, 0, 7 + std::max(0, again), std::vector<std::string>(1, sheet), out, log, halted,
                                  [&](int step, double part) { tell(step == 2 ? 0.1 * part : step == 3 ? 0.1 + 0.05 * part : 0.15 + 0.8 * part); });
    if (queue_.busy() > 1 && !settings_.on("draw.beside")) keepers_[0].stop();   // another model is being made beside this one
    return fault.empty() && fileSize(out) <= 0 ? "no picture came out" : fault;
}

void Draw::test(const std::string& model) {
    const std::string out = work_ + "/test.png";
    std::remove(out.c_str());
    const std::function<bool()> replaced = [&]() { std::lock_guard<std::mutex> lock(m_); return wanted_ != model || step_ >= 5; };
    if (!queue_.takeChip([&]() { return stopping_ || replaced(); })) return;
    for (int k = 1; k < kCopies; ++k) keepers_[k].stop();   // copies of the model before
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

void Draw::paint(Item i, int copy) {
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
    if (!queue_.takeChip([&]() { return stopping_ || gone(); }, true)) return;
    show("Starting", 0, true);
    int w = 0, h = 0;
    sizeOf(i.shape, w, h);
    if (!i.turn && !i.sides.empty() && !i.from.empty()) sheetSize(dir + "/" + i.from[0], w, h);
    std::vector<std::string> from;
    for (size_t k = 0; k < i.from.size(); ++k) from.push_back(dir + "/" + i.from[k]);
    std::remove((dir + "/out.png").c_str());
    // A statue full of colors means that the chip hung: once more then, with the program started anew.
    // `at` and `share`: where this picture is in the whole task, from 0 to 1.
    long long seed = i.seed;
    const std::function<std::string(const std::string&, const std::string&, const std::string&, double, double)> draw = [&](const std::string& words, const std::string& out, const std::string& what, double at, double share) {
        for (int go = 0; ; ++go) {
            // With the model in memory nothing is loaded. Words are read in no time; a picture takes 11 s, and the
            // program tells of no step until the first is done, so that one is under the same words (E58).
            const bool there = keeps(i.model) && keepers_[copy].up(serverCommand(i.model, copy));
            const std::string before = !there ? "Loading the model" : from.empty() ? what : from.size() > 1 ? "Reading your pictures" : "Reading your picture";
            const std::string bad = make(i.model, words, w, h, 0, seed, from, out, dir + "/log.txt", gone, [&](int step, double part) {
                show(step < 4 ? at > 0 ? what : before : part >= 1 && at + share > 0.99 ? "Finishing" : what, at + share * (step == 2 ? 0.1 * part : step == 3 ? 0.1 + 0.05 * part : 0.15 + 0.8 * part), false);
            }, copy);
            if (!i.statue || !bad.empty() || !colorful(out, i.color)) return bad;
            keepers_[copy].stop();
            if (go) return std::string("The statue came out broken twice. Please try again.");
            std::remove(out.c_str());
        }
    };
    // A statue that runs out of its picture is drawn once more, a little smaller and from another seed, and the one of the two
    // that touches the edge less is kept. No failure: a statue that is cut is still a statue. Asked for "the whole sculpture,
    // smaller", the second try of a scene kept its largest figure and left out three others and the branch (E74): so the
    // words say that nothing is left out, and a second try whose box is much narrower or wider than the first is not taken.
    const std::function<std::string(const std::string&, const std::string&, const std::string&, double, double)> whole = [&](const std::string& words, const std::string& out, const std::string& what, double at, double share) {
        double was = 0, wide = 0;
        const std::string bad = draw(words, out, what, at, share);
        const int cut = bad.empty() ? offEdge(out, &was) : 0;
        if (cut <= kEdge) return bad;
        const std::string first = out + ".first";
        std::rename(out.c_str(), first.c_str());
        seed = 1 + (i.seed + 104729) % 2147483646LL;
        const std::string once = draw("Zoom out a little. The whole sculpture, with every figure and every thing of it and nothing left out, fits inside the picture with empty white background on all four sides: "
                                      "no part of it touches the edge of the picture. A branch, a wall, a floor or anything else that runs out of the given picture does not run out of the new one: "
                                      "it ends inside it with a clean, sculpted end. A shoulder, an arm or a head that the given picture cuts off is completed. "
                                      "At the bottom a bust ends in a clean flat bottom above the edge. " + words, out, what == "Drawing" ? "Drawing it again, whole" : what + " again, whole", at, share);
        seed = i.seed;
        const bool better = once.empty() && fileSize(out) > 0 && offEdge(out, &wide) < cut && wide > 0.6 * was && wide < 1.8 * was;
        if (better) std::remove(first.c_str());
        else { std::remove(out.c_str()); std::rename(first.c_str(), out.c_str()); }
        return std::string();
    };
    std::string fault;
    if (i.turn) {   // the front first, then every other side from that statue; one sheet of them all is what is looked at
        const std::vector<std::string> v = named(i.sides);
        std::vector<std::string> all;
        for (size_t k = 0; k < v.size() && fault.empty(); ++k) {
            const std::string f = dir + "/one-" + v[k] + ".png";
            std::remove(f.c_str());
            const std::string what = v[k] == "front" ? "Drawing the front" : v[k] == "back" ? "Drawing the back" : "Drawing the " + v[k] + " side";
            fault = k ? draw(turnWords(v[k], i.prompt, i.base, i.color), f, what, (double)k / v.size(), 1.0 / v.size()) : whole(statueWords(i.prompt, "", 0, i.base, i.color), f, what, 0, 1.0 / v.size());
            // The front once more is no other side: one more try, told so and from another seed, and then the person is told.
            if (k && fault.empty() && frontAgain(all[0], f)) {
                std::remove(f.c_str());
                seed = 1 + (i.seed + 7919) % 2147483646LL;
                fault = draw("Turn the sculpture around. The new picture must not look like the picture given: it shows the side that the picture given hides. " + turnWords(v[k], i.prompt, i.base, i.color),
                             f, what + " again", (double)k / v.size(), 1.0 / v.size());
                seed = i.seed;
                if (fault.empty() && frontAgain(all[0], f))
                    fault = "The " + std::string(v[k] == "back" ? "back" : v[k] + " side") + " came out as the front again, twice. This picture is hard to turn around: choose \"As is\", and the 3D step makes up the other sides.";
            }
            if (fault.empty() && fileSize(f) <= 0) fault = "The program that draws made no picture.";
            all.push_back(f);
            from.assign(1, all[0]);
        }
        if (fault.empty() && !join(all, i.cols, dir + "/out.png")) fault = "The sides could not be put together.";
    }
    else if (i.statue && i.sides.empty()) fault = whole(statueWords(i.prompt, "", 0, i.base, i.color), dir + "/out.png", "Drawing", 0, 1);
    else fault = draw(i.statue ? statueWords(i.prompt, i.sides, i.cols, i.base, i.color) : i.prompt, dir + "/out.png", "Drawing", 0, 1);
    queue_.freeChip();
    if (fault.empty() && fileSize(dir + "/out.png") <= 0) fault = "The program that draws made no picture.";
    std::lock_guard<std::mutex> lock(m_);
    for (Items::iterator k = items_.begin(); k != items_.end(); ++k) if (k->id == i.id) {
        k->stage = "";
        // Back in line: the server stops, or there was no room for this copy of the model and another one draws it.
        if (!k->cancel && !fault.empty() && (stopping_ || fault == kNoRoom)) { k->state = "waiting"; k->started = 0; k->progress = 0; k->taken = false; save(*k); break; }
        k->finished = now();
        k->state = k->cancel ? "cancelled" : fault.empty() ? "done" : "failed";
        k->error = k->state == "failed" ? fault : "";
        if (k->state == "done") {
            const std::string kind = k->model + (k->turn ? turned(*k) == "back" ? "-back" : "-turn" : k->sides.empty() ? "" : "-sheet");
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

// The lowest free hand takes the next picture, while fewer than allowed are drawn, and a further copy of
// the model is started only when those before it are in memory: so it is the newest that finds no room.
bool Draw::mayDraw(int copy) const {
    int n = 0;
    for (int k = 0; k < kCopies; ++k) n += busy_[k];
    if (n >= together()) return false;
    for (int k = 0; k < copy; ++k) {
        if (!busy_[k]) return false;
        if (keeps(drawing_[k]) && !keepers_[k].up(serverCommand(drawing_[k], k))) return false;
    }
    return true;
}

void Draw::loop(int copy) {
    for (;;) {
        Item next;
        std::string model;
        bool idle = false, work = false, leave = false;
        {
            std::unique_lock<std::mutex> lock(m_);
            while (!stopping_) {
                if (!copy && step_ == 1 && tested_ != wanted_) { model = wanted_; break; }
                Items::iterator i = items_.begin();
                while (i != items_.end() && (i->state != "waiting" || i->taken)) ++i;
                if (i != items_.end() && mayDraw(copy)) { i->taken = true; busy_[copy] = true; drawing_[copy] = i->model; next = *i; work = true; break; }
                leave = i == items_.end() || copy >= together();
                if (cv_.wait_for(lock, std::chrono::seconds(copy ? 1 : 5)) == std::cv_status::timeout) { idle = true; break; }
            }
            if (stopping_) return;
        }
        if (work) {
            paint(next, copy);
            { std::lock_guard<std::mutex> lock(m_); busy_[copy] = false; }
            cv_.notify_all();
        }
        else if (!model.empty()) test(model);
        else if (idle && !copy) warm();
        else if (idle && leave) keepers_[copy].stop();   // a further copy gives its memory back when nothing waits
    }
}

}  // namespace mk
