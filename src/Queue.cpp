// SPDX-License-Identifier: MIT
#include "Queue.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <set>

#include "Process.h"
#include "Util.h"

namespace mk {

namespace {
long long now() { return (long long)std::time(NULL); }

// Where each engine stage begins on the bar, from timed runs (docs/ARCHITECTURE.md).
struct Stage { const char* tag; double plain, color; const char* label; };
const Stage kStages[] = {
    {"[1/6]", 0.01, 0.01, "Cutting out the subject"},
    {"[2/6]", 0.06, 0.05, "Reading the picture"},
    {"[3/6]", 0.065, 0.053, "Finding the rough form"},
    {"[4/7]", 0.61, 0.48, "Working out the detail"},
    {"[5/7]", 0.87, 0.685, "Building the surface"},
    {"[6/7]", 0.93, 0.73, "Coloring"},
    {"[7/7]", 0.93, 0.9, "Writing the surface"},
    // Direct3D-V3: the TRELLIS.2 shape, then its own. Not timed yet; the shares are estimates.
    {"[d3d 1/4]", 0.01, 0.01, "Cutting out the subject"},
    {"[d3d 2/4]", 0.03, 0.03, "Making the first shape"},
    {"[d3d 3/4]", 0.55, 0.45, "Working out the surface anew"},
    {"[d3d 4/4]", 0.93, 0.7, "Coloring"},
    {"[tex 4/4]", 0.93, 0.9, "Writing the surface"},
    {"[finish 1/4]", 0.935, 0.96, "Closing gaps"},
    {"[finish 2/4]", 0.94, 0.962, "Making it watertight"},
    {"[finish 3/4]", 0.965, 0.977, "Simplifying"},
    {"[finish 4/4]", 0.99, 0.995, "Saving"},
};
const int kMostTogether = 8;   // the upper end of queue.concurrent
const size_t kStageCount = sizeof kStages / sizeof kStages[0];

// The one line of the engine's output worth showing to a person.
std::string reason(const std::string& log) {
    std::string last;
    size_t a = 0;
    while (a < log.size()) {
        size_t b = log.find('\n', a);
        if (b == std::string::npos) b = log.size();
        const std::string l = trim(log.substr(a, b - a)), low = lower(l);
        if (low.find("failed") != std::string::npos || low.find("error") != std::string::npos ||
            low.find("cannot") != std::string::npos || low.find("out of memory") != std::string::npos ||
            low.find("no voxels") != std::string::npos || low.find("not found") != std::string::npos) last = l;
        a = b + 1;
    }
    return cleanText(last, 300);
}
}  // namespace

Queue::Queue(Settings& s, Library& l) : settings_(s), library_(l), work_(root()), guests_(0), guest_(false), stopping_(false) {}
Queue::~Queue() { stop(); }

void Queue::start() {
    load();
    // One thread for every model that could be made; those above the limit sleep.
    for (int i = 0; i < kMostTogether; ++i) threads_.push_back(std::thread(&Queue::loop, this));
}

void Queue::stop() {
    { std::lock_guard<std::mutex> lock(m_); stopping_ = true; }
    cv_.notify_all();
    for (size_t i = 0; i < threads_.size(); ++i) threads_[i].join();
    threads_.clear();
}

void Queue::saveJob(const Job& j) {
    Json o = Json::object(), v = Json::object(), p = Json::object();
    for (Values::const_iterator i = j.v.begin(); i != j.v.end(); ++i) v.set(i->first, i->second);
    for (size_t i = 0; i < j.pictures.size(); ++i) p.set(j.pictures[i].first, j.pictures[i].second);
    o.set("id", j.id).set("name", j.name).set("by", j.by).set("owner", j.owner).set("state", j.state).set("error", j.error);
    o.set("model", j.model).set("created", j.created).set("started", j.started).set("finished", j.finished);
    o.set("values", v).set("pictures", p);
    writeFile(dirOf(j.id) + "/job.json", o.dump());
}

void Queue::load() {
    makeDirs(work_);
    std::string s;
    if (!readFile(settings_.get("folders.work") + "/times.json", s, 1 << 20) || !Json::parse(s, times_)) times_ = Json::object();
    const std::vector<std::string> names = listDir(work_);
    std::vector<Job> all;
    for (size_t i = 0; i < names.size(); ++i) {
        Json o;
        if (!safeId(names[i]) || !readFile(dirOf(names[i]) + "/job.json", s, 1 << 20) || !Json::parse(s, o)) continue;
        Job j;
        j.id = names[i];
        j.name = o.get("name").asString(); j.by = o.get("by").asString(); j.owner = o.get("owner").asString();
        j.state = o.get("state").asString(); j.error = o.get("error").asString(); j.model = o.get("model").asString();
        j.created = (long long)o.get("created").asNumber(); j.started = (long long)o.get("started").asNumber();
        j.finished = (long long)o.get("finished").asNumber();
        const std::vector<Json::Member>& v = o.get("values").members();
        for (size_t k = 0; k < v.size(); ++k) j.v[v[k].first] = v[k].second.asString();
        const std::vector<Json::Member>& p = o.get("pictures").members();
        for (size_t k = 0; k < p.size(); ++k) j.pictures.push_back(std::make_pair(p[k].first, p[k].second.asString()));
        if (j.state == "running") j.state = "waiting";   // the server stopped in the middle
        all.push_back(j);
    }
    struct Older { bool operator()(const Job& a, const Job& b) const { return a.created != b.created ? a.created < b.created : a.id < b.id; } };
    std::sort(all.begin(), all.end(), Older());
    std::lock_guard<std::mutex> lock(m_);
    jobs_.assign(all.begin(), all.end());
}

std::string Queue::add(const std::string& name, const std::string& by, const std::string& owner, const Values& v,
                       const std::vector<Picture>& pics, std::string& err) {
    Job j;
    const Values s = settings_.all();
    const std::deque<inix::Param>& all = schema().params();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].hasTag("generate")) j.v[all[i].key()] = text(s, all[i].key());
    for (Values::const_iterator i = v.begin(); i != v.end(); ++i) {
        const inix::Param* p = schema().find(i->first);
        if (!p || !p->hasTag("generate")) { err = "There is no model setting called " + i->first + "."; return ""; }
        if (!p->check(i->second, j.v[i->first], err)) return "";
    }
    const std::vector<inix::Problem> together = schema().checkTogether(j.v);
    for (size_t i = 0; i < together.size(); ++i) if (j.v.count(together[i].key)) { err = together[i].message; return ""; }
    if (integer(j.v, "shape.seed") == 0) j.v["shape.seed"] = num((double)(1 + std::strtoul(randomId(4).c_str(), NULL, 16) % 2147483646UL));
    if (freeBytes(settings_.get("folders.work")) < (2LL << 30)) { err = "The server's disk is almost full (under 2 GB free)."; return ""; }
    j.name = name; j.by = by; j.owner = owner; j.state = "waiting"; j.created = now();
    j.id = stamp(j.created) + "-" + randomId(4);
    std::lock_guard<std::mutex> lock(m_);
    int waiting = 0, mine = 0;
    for (Jobs::const_iterator i = jobs_.begin(); i != jobs_.end(); ++i)
        if (i->state == "waiting") { ++waiting; if (i->owner == owner) ++mine; }
    if (waiting >= integer(s, "queue.max_waiting")) { err = "The queue is full. Try again when a model has finished."; return ""; }
    if (mine >= integer(s, "queue.max_per_person")) { err = "You already have " + num(mine) + " requests waiting. Cancel one or wait."; return ""; }
    if (!makeDirs(dirOf(j.id))) { err = "The server cannot write its work folder."; return ""; }
    for (size_t i = 0; i < pics.size(); ++i) {
        const std::string f = pics[i].side + "." + pics[i].ext;
        if (!writeFile(dirOf(j.id) + "/" + f, pics[i].data)) { removeTree(dirOf(j.id)); err = "The picture could not be saved."; return ""; }
        j.pictures.push_back(std::make_pair(pics[i].side, f));
    }
    saveJob(j);
    jobs_.push_back(j);
    cv_.notify_all();
    return j.id;
}

// First come, first served; with "take turns", round by round: everybody's first request,
// then everybody's second. Whoever was served last goes behind the others of a round.
std::vector<Queue::Jobs::iterator> Queue::line() {
    std::vector<Jobs::iterator> w;
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "waiting") w.push_back(i);
    if (!settings_.on("queue.fair")) return w;
    std::vector<Jobs::iterator> out;
    std::string last = lastOwner_;
    while (!w.empty()) {
        std::set<std::string> served;
        std::vector<Jobs::iterator> rest, round, late;
        for (size_t i = 0; i < w.size(); ++i) {
            if (!served.insert(w[i]->owner).second) rest.push_back(w[i]);
            else if (w[i]->owner == last) late.push_back(w[i]);
            else round.push_back(w[i]);
        }
        round.insert(round.end(), late.begin(), late.end());
        out.insert(out.end(), round.begin(), round.end());
        last = out.back()->owner;
        w.swap(rest);
    }
    return out;
}

std::string Queue::kind(const Values& v) {
    const std::string model = text(v, "shape.model");
    return text(v, "shape.resolution") + (model.empty() || model == "trellis" ? "" : "-" + model) + (on(v, "texture.enabled") ? "-color" : "");
}

int Queue::running() const {
    int n = 0;
    for (Jobs::const_iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running") ++n;
    return n;
}

// times.json: "512" is a run alone, "512@2" one that shared the machine with another.
// Without a measurement for n, models side by side are taken to share the speed evenly.
double Queue::per12(const std::string& kind, int n) const {
    for (int d = 0; d <= kMostTogether; ++d) for (int m = n - d; m <= n + d; m += d ? 2 * d : 1) {
        if (m < 1) continue;
        const double t = times_.get(m == 1 ? kind : kind + "@" + num(m)).asNumber();
        if (t > 0) return t * n / m;
    }
    return 0;
}

double Queue::expected(const Values& v, int n) const { return per12(kind(v), n) * real(v, "shape.steps") / 12; }

void Queue::learn(const Job& j, double seconds) {
    const std::string key = j.together == 1 ? kind(j.v) : kind(j.v) + "@" + num(j.together);
    const double t = seconds * 12 / real(j.v, "shape.steps"), old = times_.get(key).asNumber();
    times_.set(key, old > 0 ? 0.6 * old + 0.4 * t : t);
    writeFile(settings_.get("folders.work") + "/times.json", times_.dump());
}

Json Queue::view(const Job& j, const std::string& owner) const {
    Json o = Json::object();
    o.set("id", j.id).set("name", j.name).set("by", j.by).set("mine", !owner.empty() && j.owner == owner).set("state", j.state);
    o.set("created", j.created).set("started", j.started).set("finished", j.finished).set("stage", j.stage).set("progress", j.progress);
    o.set("error", j.error).set("model", j.model).set("views", j.pictures.size());
    o.set("detail", text(j.v, "shape.resolution")).set("ai", text(j.v, "shape.model")).set("steps", real(j.v, "shape.steps")).set("color", on(j.v, "texture.enabled"));
    return o;
}

Json Queue::list(const std::string& owner) {
    std::lock_guard<std::mutex> lock(m_);
    const long long t = now();
    Json out = Json::object(), run = Json::array(), waiting = Json::array(), recent = Json::array(), times = Json::object();
    const std::vector<Jobs::iterator> w = line();
    const int limit = integer(settings_.all(), "queue.concurrent"), active = running();
    const int n = std::max(1, std::max(active, std::min(limit, active + (int)w.size())));   // how many will share the machine
    std::vector<double> free;   // seconds until each place is free
    bool known = true;
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running") {
        Json o = view(*i, owner);
        const double e = expected(i->v, n), spent = (double)(t - i->started);
        // Early on trust the history, later the measured progress of this very run.
        double left = e > 0 ? std::max(0.0, e - spent) : -1;
        if (i->progress > 0.1) {
            const double byRun = spent * (1 - i->progress) / i->progress;
            left = left < 0 ? byRun : left * (1 - i->progress) + byRun * i->progress;
        }
        o.set("elapsed", spent);
        if (left >= 0) { o.set("left", left); free.push_back(left); } else known = false;
        run.push(o);
    }
    std::sort(free.begin(), free.end());
    // After the limit was lowered, the first ones to end make no room.
    if ((int)free.size() > limit) free.erase(free.begin(), free.begin() + ((int)free.size() - limit));
    if (known) free.resize((size_t)limit, 0.0);
    const bool paused = settings_.on("queue.paused");
    for (size_t i = 0; i < w.size(); ++i) {
        Json o = view(*w[i], owner);
        o.set("position", i + 1);
        if (known && !paused) {
            std::vector<double>::iterator place = std::min_element(free.begin(), free.end());
            const double e = expected(w[i]->v, n);
            o.set("starts_in", *place);
            if (e > 0) o.set("ready_in", *place += e); else known = false;
        }
        waiting.push(o);
    }
    const char* const details[] = {"512", "1024", "1536"};
    const char* const models[] = {"", "-direct3d", "-pixal3d"};
    for (int i = 0; i < 18; ++i) {   // what a request sent now would take
        const std::string k = std::string(details[i / 2 % 3]) + models[i / 6] + (i % 2 ? "-color" : "");
        const double e = per12(k, std::max(n, std::min(limit, active + (int)w.size() + 1)));
        if (e > 0) times.set(k, e);
    }
    // When a request sent now would start.
    if (known && !paused) out.set("next_in", *std::min_element(free.begin(), free.end()));
    for (Jobs::reverse_iterator i = jobs_.rbegin(); i != jobs_.rend(); ++i)
        if (i->state != "waiting" && i->state != "running") recent.push(view(*i, owner));
    return out.set("now", t).set("paused", paused).set("running", run).set("waiting", waiting).set("recent", recent).set("times", times).set("concurrent", limit);
}

bool Queue::cancel(const std::string& id, const std::string& owner, bool rights, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) {
        if (!rights && (owner.empty() || i->owner != owner)) { err = "Only the person who sent this request can cancel it."; return false; }
        if (i->state == "running") { *i->cancel = true; return true; }
        if (i->state == "waiting") {
            i->state = "cancelled";
            i->finished = now();
            for (size_t k = 0; k < i->pictures.size(); ++k) std::remove((dirOf(id) + "/" + i->pictures[k].second).c_str());
            saveJob(*i);
            prune();
            return true;
        }
        removeTree(dirOf(id));   // finished: take it off the list
        jobs_.erase(i);
        return true;
    }
    err = "That request is not in the queue any more.";
    return false;
}

bool Queue::toFront(const std::string& id, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    long long first = now();
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "waiting") first = std::min(first, i->created);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id && i->state == "waiting") {
        i->created = first - 1;   // the order on disk is by time, so it survives a restart
        saveJob(*i);
        jobs_.splice(jobs_.begin(), jobs_, i);
        return true;
    }
    err = "That request is not waiting any more.";
    return false;
}

bool Queue::log(const std::string& id, std::string& out) {
    return safeId(id) && readFile(dirOf(id) + "/log.txt", out, 4 << 20);
}

void Queue::prune() {
    int keep = integer(settings_.all(), "queue.keep_finished");
    std::vector<Jobs::iterator> old;
    for (Jobs::iterator i = jobs_.end(); i != jobs_.begin();) {
        --i;
        if (i->state != "waiting" && i->state != "running" && --keep < 0) old.push_back(i);
    }
    for (size_t k = 0; k < old.size(); ++k) { removeTree(dirOf(old[k]->id)); jobs_.erase(old[k]); }
}

void Queue::progress(const std::string& id, double p, const std::string& stage) {
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) {
        i->progress = std::max(i->progress, p);
        if (!stage.empty()) i->stage = stage;
    }
}

bool Queue::takeChip(const std::function<bool()>& giveUp) {
    { std::lock_guard<std::mutex> lock(m_); ++guests_; }
    for (;;) {
        const bool enough = giveUp();   // not with the lock: it may ask for one of its own
        std::unique_lock<std::mutex> lock(m_);
        if (enough || stopping_) { --guests_; cv_.notify_all(); return false; }
        if (!guest_ && !running()) { guest_ = true; return true; }
        cv_.wait_for(lock, std::chrono::milliseconds(200));
    }
}

void Queue::freeChip() {
    { std::lock_guard<std::mutex> lock(m_); guest_ = false; --guests_; }
    cv_.notify_all();
}

int Queue::busy() { std::lock_guard<std::mutex> lock(m_); return running(); }

void Queue::loop() {
    for (;;) {
        std::string id;
        {
            std::unique_lock<std::mutex> lock(m_);
            while (!stopping_) {
                const std::vector<Jobs::iterator> w = line();
                if (!w.empty() && !guests_ && !settings_.on("queue.paused") && running() < settings_.integer("queue.concurrent")) {
                    Job& j = *w[0];
                    id = j.id;
                    j.state = "running"; j.started = now(); j.progress = 0; j.stage = "Starting";
                    lastOwner_ = j.owner;
                    *j.cancel = false;
                    const int n = running();
                    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running") i->together = i == w[0] ? n : std::max(i->together, n);
                    saveJob(j);
                    break;
                }
                cv_.wait_for(lock, std::chrono::seconds(5));
            }
            if (stopping_) return;
        }
        run(id);
    }
}

std::vector<std::string> Queue::engineCommand(const Job& j, const std::string& dir, const Values& s) const {
    std::vector<std::string> a;
    struct Add {
        std::vector<std::string>& a;
        void operator()(const std::string& k, const std::string& v) { a.push_back(k); a.push_back(v); }
    } add = {a};
    a.push_back(text(s, "engine.program"));
    for (size_t i = 0; i < j.pictures.size(); ++i) {
        const std::string f = dir + "/" + j.pictures[i].second;
        if (j.pictures[i].first == "front") add("--image", f);
        else add("--view", f + ":" + j.pictures[i].first);
    }
    add("--output", dir + "/raw.glb");
    add("--models", text(s, "engine.models"));
    const std::string model = text(j.v, "shape.model");
    if (!model.empty() && model != "trellis") add("--model", model);   // empty in requests from before there was a choice
    add("--res", text(j.v, "shape.resolution"));
    add("--steps", text(j.v, "shape.steps"));
    add("--seed", text(j.v, "shape.seed"));
    add("--gss", text(j.v, "shape.form_guidance"));
    add("--gsh", text(j.v, "shape.detail_guidance"));
    add("--max-tokens", text(j.v, "shape.max_tokens"));
    if (text(j.v, "image.background") != "auto") add("--bg-removal", text(j.v, "image.background"));
    if (j.pictures.size() > 1) {
        add("--blend-temp", text(j.v, "image.blend"));
        add("--yaw-offset", text(j.v, "image.yaw"));
        add("--mv-stages", text(j.v, "image.stages"));
    }
    if (on(j.v, "texture.enabled")) {
        add("--atlas", text(j.v, "texture.atlas"));
        if (text(j.v, "texture.resolution") != "auto") add("--tex-res", text(j.v, "texture.resolution"));
        a.push_back(text(j.v, "texture.unwrap") == "box" ? "--box-uv" : "--xatlas");
        add("--normal-map", text(j.v, "texture.normal_map"));
        add("--webp", "off");   // PNG inside the GLB: slicers and viewers without WebP open it
        if (integer(j.v, "mesh.faces") > 0) add("--faces", num(std::max(1000, integer(j.v, "mesh.faces"))));
        else add("--decim", "0");
        if (integer(j.v, "mesh.band") > 0) add("--band", text(j.v, "mesh.band"));
    } else a.push_back("--no-texture");
    add("--gpu", text(s, "engine.gpu"));
    if (text(s, "engine.backend") != "auto") add("--backend", text(s, "engine.backend"));
    if (on(s, "engine.require_gpu") && integer(s, "engine.gpu") >= 0) a.push_back("--require-gpu");
    if (integer(s, "engine.threads") > 0) add("--threads", text(s, "engine.threads"));
    return a;
}

std::vector<std::string> Queue::finishCommand(const Job& j, const std::string& dir, const Values& s) const {
    std::vector<std::string> a;
    a.push_back(text(s, "engine.finisher"));
    // Neither the textured path nor Direct3D-V3 writes a PLY.
    a.push_back(dir + (on(j.v, "texture.enabled") || text(j.v, "shape.model") == "direct3d" ? "/raw.glb" : "/raw.ply"));
    a.push_back(dir + "/final.glb");
    const std::string o[] = {"--res", text(j.v, "shape.resolution"), "--faces", text(j.v, "mesh.faces"),
                             "--band", text(j.v, "mesh.band"), "--remesh", text(j.v, "mesh.remesh"),
                             "--solid", text(j.v, "mesh.solid"),
                             "--smooth", text(j.v, "mesh.smooth"), "--drop", num(real(j.v, "mesh.drop") / 100)};
    a.insert(a.end(), o, o + sizeof o / sizeof o[0]);
    if (integer(s, "engine.threads") > 0) { a.push_back("--threads"); a.push_back(text(s, "engine.threads")); }
    return a;
}

void Queue::run(const std::string& id) {
    Job j;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) j = *i;
    }
    const Values s = settings_.all();
    const std::string dir = dirOf(id);
    const bool color = on(j.v, "texture.enabled");
    const std::string ai = text(j.v, "shape.model");
    const int detail = integer(j.v, "shape.resolution"), passes = detail / 512;   // Direct3D-V3: 512, then 1024, then 1536
    std::string log;
    FILE* lf = std::fopen((dir + "/log.txt").c_str(), "wb");
    double from = 0.0, to = 0.01;
    int flows = 0;
    std::atomic<bool> halt(false);
    const std::function<void(const std::string&)> line = [&](const std::string& l) {
        if (stopping_ || *j.cancel) halt = true;
        if (lf && log.size() < (4u << 20)) { std::fprintf(lf, "%s\n", l.c_str()); std::fflush(lf); log += l + "\n"; }
        for (size_t i = 0; i < kStageCount; ++i) if (startsWith(l, kStages[i].tag)) {
            from = color ? kStages[i].color : kStages[i].plain;
            to = i + 1 < kStageCount ? (color ? kStages[i + 1].color : kStages[i + 1].plain) : 1;
            if (!color && i == 4) to = 0.93;
            flows = 0;
            progress(id, from, kStages[i].label);
        }
        int at = 0, k3 = 0, n3 = 0;
        const size_t d = l.find("[d3d ");
        if (ai == "direct3d" && d != std::string::npos && std::sscanf(l.c_str() + d, "[d3d %d] step %d/%d", &at, &k3, &n3) == 3 && n3 > 0) {
            progress(id, from + (to - from) * std::min(1.0, (at / 512 - 1 + (double)k3 / n3) / passes), "");
            return;
        }
        const size_t f = l.find("[flow] [");
        if (f == std::string::npos) return;
        const size_t e = l.find(']', f + 8);
        int k = 0, n = 0;
        if (e == std::string::npos || std::sscanf(l.c_str() + e + 1, "%d/%d", &k, &n) != 2 || n <= 0) return;
        if (k == 0) ++flows;
        // At 1024 and 1536 the detail stage samples twice; the second pass is most of it.
        double q = (double)k / n;
        if (startsWith(ai, "direct3d")) {   // two networks make the first shape; a colored run samples once more
            const double part = std::min(1.0, (flows <= 1 ? 0.6 * q : flows == 2 ? 0.6 + 0.4 * q : q));
            progress(id, from + (to - from) * part, "");
            return;
        }
        if (detail != 512 && from == (color ? kStages[3].color : kStages[3].plain))
            q = flows <= 1 ? 0.15 * q : 0.15 + 0.85 * q;
        progress(id, from + (to - from) * std::min(1.0, q), "");
    };
    // The engine can be silent for a minute, so a watcher passes on stop requests at once.
    std::atomic<bool> over(false);
    std::thread watch([&]() { while (!over) { if (stopping_ || *j.cancel) halt = true; std::this_thread::sleep_for(std::chrono::milliseconds(100)); } });
    const double limit = real(s, "engine.timeout") * 60;
    std::string error;
    ProcessResult r = {false, false, false, -1, 0};
    if (!exists(text(s, "engine.program"))) error = "The engine is not built yet. Run: make engine";
    else {
        r = runProcess(engineCommand(j, dir, s), integer(s, "engine.priority"), limit, halt, line);
        if (r.code == 0 && !r.signal && !r.timedOut && !halt)
            r = runProcess(finishCommand(j, dir, s), integer(s, "engine.priority"), limit, halt, line);
    }
    over = true;
    watch.join();
    if (lf) std::fclose(lf);

    const bool halted = halt;
    std::string model;
    if (error.empty() && !halted) {
        if (r.timedOut) error = "Stopped after " + text(s, "engine.timeout") + " minutes, the limit in Settings.";
        else if (r.signal) error = "The engine crashed (signal " + num(r.signal) + "). Not enough memory is the usual cause: try Detail 512.";
        else if (r.code != 0) {
            error = reason(log);
            if (error.empty()) error = "The engine stopped with code " + num(r.code) + ". Its log has the details.";
        } else {
            progress(id, 0.995, "Preparing the STL");
            const long long secs = now() - j.started;
            Json extra = Json::object();
            extra.set("by", j.by).set("seconds", secs).set("views", j.pictures.size());
            model = library_.publish(j.name, dir + "/final.glb", color ? dir + "/raw.glb" : "", color ? dir + "/raw_base.png" : "",
                                     dir + "/" + (j.pictures.empty() ? "" : j.pictures[0].second), j.v, extra, error);
        }
    }
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) {
        if (halted && stopping_ && !*j.cancel) { i->state = "waiting"; i->started = 0; saveJob(*i); break; }
        i->finished = now();
        i->model = model;
        i->error = error;
        i->state = halted ? "cancelled" : model.empty() ? "failed" : "done";
        if (!model.empty()) { i->progress = 1; learn(*i, (double)(i->finished - i->started)); }
        i->stage = "";
        saveJob(*i);
        // Only the record and the log stay; the model is in the library.
        const std::vector<std::string> files = listDir(dir);
        for (size_t k = 0; k < files.size(); ++k)
            if (files[k] != "job.json" && files[k] != "log.txt") std::remove((dir + "/" + files[k]).c_str());
        break;
    }
    prune();
    cv_.notify_all();   // there is room for the next one
}

}  // namespace mk
