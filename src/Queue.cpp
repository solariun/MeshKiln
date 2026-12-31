// SPDX-License-Identifier: MIT
#include "Queue.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <set>

#include "Memory.h"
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
const Stage kCuts[] = {
    {"[split 1/5]", 0, 0, "Finding the parts"}, {"[split 2/5]", 0.2, 0, "Planning how it comes apart"}, {"[split 3/5]", 0.45, 0, "Placing the pins"},
    {"[split 4/5]", 0.5, 0, "Cutting the pieces"}, {"[split 5/5]", 0.95, 0, "Saving the pieces"},
};
bool cuts(const Values& v) { const std::string c = text(v, "parts.cut"); return !c.empty() && c != "off"; }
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

Queue::Queue(Settings& s, Library& l) : settings_(s), library_(l), work_(root()), guests_(0), in_(0), alone_(false), stopping_(false) {}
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
    o.set("model", j.model).set("of", j.of).set("created", j.created).set("started", j.started).set("finished", j.finished);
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
        j.state = o.get("state").asString(); j.error = o.get("error").asString(); j.model = o.get("model").asString(); j.of = o.get("of").asString();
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
                       const std::vector<Picture>& pics, std::string& err, const std::string& of) {
    Job j;
    j.of = of;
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
        if (pics[i].side != "original") j.pictures.push_back(std::make_pair(pics[i].side, f));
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

int Queue::chip() const {
    int n = 0;
    for (Jobs::const_iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running" && !i->tail) ++n;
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

// "512-4v" is made from four views. Not measured yet: between one view and the next number measured, or else every view in full
// (Everyday looks at each view in each step).
double Queue::per12(const std::string& kind, size_t views, int n) const {
    const double one = per12(kind, n);
    if (views < 2) return one;
    for (size_t v = views; v <= 4; ++v) {
        const double t = per12(kind + "-" + num((double)v) + "v", n);
        if (t > 0 && (v == views || one > 0)) return v == views ? t : one + std::max(0.0, t - one) * (double)(views - 1) / (double)(v - 1);
    }
    // Look-alike makes one description of all its views, so a step costs what it costs with one.
    return kind.find("pixal3d") != std::string::npos ? one : one * (double)views;
}

double Queue::expected(const Job& j, int n) const {
    const double cut = cuts(j.v) ? times_.get(on(j.v, "parts.paint") ? "pieces" : "pieces-shape").asNumber() : 0;
    if (!j.of.empty()) return cut;
    const double make = per12(kind(j.v), j.pictures.size(), n) * real(j.v, "shape.steps") / 12;
    return make > 0 ? make + cut : 0;
}

// The most a 3D model held while it was made, on the graphics chip and in the computer's memory of its own, in GiB, by kind:
// the largest of the models measured on an AMD chip with Vulkan (spec.md, E66). It follows the size of the thing, not the type
// of the AI model's files: one of 7.7 million cells held 7.3 GB at grid 1024, one of 1.1 million 2.9 GB. They stand in until
// this server has made one of that kind itself.
struct Held { const char* kind; double chip, ram; };
const Held kHeld[] = {{"512", 4.0, 2.2}, {"512-color", 4.1, 2.4}, {"1024", 6.9, 6.9}, {"1024-color", 7.4, 7.7}};

// Beside the models, Linux, this server and the picture program's own memory take about 4 GB (spec.md, E66).
const double kRest = 4.0 * 1073741824.0;

double Queue::heldBy(const char* where, const Values& v) const {
    const std::string sort = kind(v);
    double most = times_.get(std::string(where) + ":" + sort).asNumber();   // what this server saw, and never below the largest measured
    for (size_t i = 0; i < sizeof kHeld / sizeof kHeld[0]; ++i) if (sort == kHeld[i].kind) most = std::max(most, (where[0] == 'c' ? kHeld[i].chip : kHeld[i].ram) * 1073741824.0);
    return most;
}

// Whether `n` models with `onChip` bytes on the graphics chip between them and `own` in memory of their own fit this machine,
// beside the picture model that stays. On a chip that takes its memory from the computer's, all of it counts there too.
static bool holds(double onChip, double own, double kept) {
    const double chip = chipLimit(), ram = ramTotal();
    return onChip + kept <= chip && (ram <= 0 || (chipShares() ? onChip + kept : 0) + own + kRest <= ram);
}

// One more model beside those being made: only where all are known to fit, with the picture model that stays. Where the system
// does not tell the chip's memory the setting alone counts. A sort never measured waits until the chip is free, runs alone, and
// is known from then on. One that does not fit beside the picture model is made without it: `crowded`, and the picture model
// comes back when the chip is free.
bool Queue::roomFor(const Job& next, bool& crowded) const {
    crowded = false;
    if (chipLimit() <= 0) return true;
    double onChip = heldBy("chip", next.v), own = heldBy("ram", next.v), kept = kept_ ? kept_() : 0;
    bool known = onChip > 0;
    int others = 0;
    for (Jobs::const_iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running") {
        own += heldBy("ram", i->v);
        if (i->tail) continue;   // being finished on the processor: off the chip
        const double c = heldBy("chip", i->v);
        ++others; onChip += c; known = known && c > 0;
        if (i->crowded) kept = 0;   // gone already
    }
    if (!others) { crowded = known && kept > 0 && !holds(onChip, own, kept); return true; }   // one has to run; the page keeps out what cannot
    return known && holds(onChip, own, kept);
}

int Queue::fit(const Values& v) const {
    const double c = heldBy("chip", v), r = heldBy("ram", v);
    if (chipLimit() <= 0 || c <= 0) return 0;
    double kept = kept_ ? kept_() : 0;
    if (!holds(c, r, kept)) kept = 0;
    int n = 1;
    while (n < kMostTogether && holds((n + 1) * c, (n + 1) * r, kept)) ++n;
    return n;
}

// "chip:512-color" and "ram:512-color" are the most a model of that kind held here, in bytes: up at once, down slowly.
Json Queue::plan() {
    const Values s = settings_.all();
    std::lock_guard<std::mutex> lock(m_);
    Json chip = Json::object(), ram = Json::object(), own = Json::array();
    for (size_t i = 0; i < sizeof kHeld / sizeof kHeld[0]; ++i) {
        chip.set(kHeld[i].kind, kHeld[i].chip * 1073741824.0);
        ram.set(kHeld[i].kind, kHeld[i].ram * 1073741824.0);
    }
    const std::vector<Json::Member>& all = times_.members();
    for (size_t i = 0; i < all.size(); ++i) {
        const std::string& k = all[i].first;
        const bool onChip = k.compare(0, 5, "chip:") == 0;
        if ((!onChip && k.compare(0, 4, "ram:") != 0) || all[i].second.asNumber() <= 0) continue;
        const std::string sort = k.substr(onChip ? 5 : 4);
        (onChip ? chip : ram).set(sort, std::max(all[i].second.asNumber(), (onChip ? chip : ram).get(sort).asNumber()));   // never below the largest measured
        if (onChip) own.push(sort);
    }
    const std::string k = kind(s);
    const int asked = std::max(1, std::min(integer(s, "queue.concurrent"), (int)kMostTogether)), fits = fit(s);
    double kept = kept_ ? kept_() : 0;   // what the picture model keeps beside them: nothing where one alone does not fit beside it
    if (fits && !holds(heldBy("chip", s), heldBy("ram", s), kept)) kept = 0;
    return Json::object().set("jobs", fits ? std::min(asked, fits) : asked).set("asked", asked).set("kept", kept).set("kind", k)
        .set("each", chip.get(k).asNumber()).set("peaks", chip).set("rams", ram).set("measured", own);
}

void Queue::learn(const Job& j, double seconds, double chip, double ram) {
    if (chip > 0) {   // only where the system tells: then both are known
        const std::string sort = kind(j.v);
        const double c = times_.get("chip:" + sort).asNumber(), r = times_.get("ram:" + sort).asNumber();
        times_.set("chip:" + sort, c > 0 ? std::max(chip, 0.6 * c + 0.4 * chip) : chip).set("ram:" + sort, r > 0 ? std::max(ram, 0.6 * r + 0.4 * ram) : ram);
    }
    const std::string what = kind(j.v) + (j.pictures.size() > 1 ? "-" + num((double)j.pictures.size()) + "v" : ""), key = j.together == 1 ? what : what + "@" + num(j.together);
    const double t = seconds * 12 / real(j.v, "shape.steps"), old = times_.get(key).asNumber();
    times_.set(key, old > 0 ? 0.6 * old + 0.4 * t : t);
    writeFile(settings_.get("folders.work") + "/times.json", times_.dump());
}

Json Queue::view(const Job& j, const std::string& owner) const {
    Json o = Json::object();
    o.set("id", j.id).set("name", j.name).set("by", j.by).set("mine", !owner.empty() && j.owner == owner).set("state", j.state);
    o.set("created", j.created).set("started", j.started).set("finished", j.finished).set("stage", j.stage).set("progress", j.progress);
    o.set("error", j.error).set("model", j.model).set("views", j.pictures.size());
    o.set("of", j.of).set("cut", cuts(j.v) ? text(j.v, "parts.cut") : "").set("first", cuts(j.v) && on(j.v, "parts.first") && on(j.v, "parts.paint")).set("tail", j.tail);
    o.set("detail", text(j.v, "shape.resolution")).set("ai", text(j.v, "shape.model")).set("steps", real(j.v, "shape.steps")).set("color", on(j.v, "texture.enabled"));
    return o;
}

std::string originalIn(const std::string& dir) {
    return exists(dir + "/original.png") ? dir + "/original.png" : exists(dir + "/original.jpg") ? dir + "/original.jpg" : "";
}

Json Queue::one(const std::string& id, const std::string& owner) {
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) return view(*i, owner).set("params", printValues(i->v));
    return Json();
}

Json Queue::list(const std::string& owner) {
    std::lock_guard<std::mutex> lock(m_);
    const long long t = now();
    Json out = Json::object(), run = Json::array(), waiting = Json::array(), recent = Json::array(), times = Json::object();
    const std::vector<Jobs::iterator> w = line();
    const Values own = settings_.all();
    const int room = fit(own), limit = room ? std::min(integer(own, "queue.concurrent"), room) : integer(own, "queue.concurrent"), active = chip();   // no more than fit, of the server's own kind
    const int n = std::max(1, std::max(active, std::min(limit, active + (int)w.size())));   // how many will share the machine
    std::vector<double> free;   // seconds until each place is free
    bool known = true;
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running") {
        Json o = view(*i, owner);
        const double e = expected(*i, n), spent = (double)(t - i->started);
        // Early on trust the history, later the measured progress of this very run.
        double left = e > 0 ? std::max(0.0, e - spent) : -1;
        if (i->progress > 0.1) {
            const double byRun = spent * (1 - i->progress) / i->progress;
            left = left < 0 ? byRun : left * (1 - i->progress) + byRun * i->progress;
        }
        o.set("elapsed", spent);
        // One that is only being finished holds no place: the next has started, or may.
        if (left >= 0) { o.set("left", left); if (!i->tail) free.push_back(left); } else if (!i->tail) known = false;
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
            const double e = expected(*w[i], n);
            o.set("starts_in", *place);
            if (e > 0) o.set("ready_in", *place += e); else known = false;
        }
        waiting.push(o);
    }
    const char* const details[] = {"512", "1024", "1536"};
    const char* const models[] = {"", "-direct3d", "-pixal3d"};
    for (int i = 0; i < 18; ++i) {   // what a request sent now would take
        const std::string k = std::string(details[i / 2 % 3]) + models[i / 6] + (i % 2 ? "-color" : "");
        for (size_t views = 1; views <= (i / 6 != 1 ? 4u : 1u); ++views) {   // Sharpest takes the front only
            const double e = per12(k, views, std::max(n, std::min(limit, active + (int)w.size() + 1)));
            if (e > 0) times.set(views > 1 ? k + "-" + num((double)views) + "v" : k, e);
        }
    }
    times.set("pieces", times_.get("pieces").asNumber()).set("pieces-shape", times_.get("pieces-shape").asNumber());
    // When a request sent now would start.
    if (known && !paused) out.set("next_in", *std::min_element(free.begin(), free.end()));
    for (Jobs::reverse_iterator i = jobs_.rbegin(); i != jobs_.rend(); ++i)
        if (i->state != "waiting" && i->state != "running") recent.push(view(*i, owner));
    return out.set("now", t).set("paused", paused).set("running", run).set("waiting", waiting).set("recent", recent).set("times", times).set("concurrent", limit);
}

bool Queue::cancel(const std::string& id, const std::string& owner, bool rights, std::string& err, bool forget) {
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) {
        if (!rights && (owner.empty() || i->owner != owner)) { err = "Only the person who sent this request can cancel it."; return false; }
        if (i->state == "running") { i->forget = i->forget || forget; *i->cancel = true; return true; }
        if (i->state == "waiting" && !forget) {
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

std::string Queue::picture(const std::string& id, const std::string& owner, bool rights) {
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id && !i->pictures.empty() && (rights || (!owner.empty() && i->owner == owner))) {
        const std::string f = dirOf(id) + "/" + i->pictures[0].second, sent = originalIn(dirOf(id));
        if (!sent.empty()) return sent;
        if (exists(f + ".cut.png")) return f + ".cut.png";   // what the model is really made from
        return exists(f) ? f : "";
    }
    return "";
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
        i->progress = std::max(i->progress, p * i->share);
        if (!stage.empty()) i->stage = stage;
    }
}

bool Queue::takeChip(const std::function<bool()>& giveUp, bool shared) {
    { std::lock_guard<std::mutex> lock(m_); ++guests_; }
    for (;;) {
        const bool enough = giveUp();   // not with the lock: it may ask for one of its own
        std::unique_lock<std::mutex> lock(m_);
        if (enough || stopping_) { --guests_; cv_.notify_all(); return false; }
        if (!chip() && (shared ? !alone_ : in_ == 0)) { ++in_; alone_ = !shared; return true; }
        cv_.wait_for(lock, std::chrono::milliseconds(200));
    }
}

void Queue::freeChip() {
    { std::lock_guard<std::mutex> lock(m_); --in_; alone_ = false; --guests_; }
    cv_.notify_all();
}

bool Queue::wanted() { std::lock_guard<std::mutex> lock(m_); return !line().empty() && !settings_.on("queue.paused"); }

bool Queue::idle() {
    std::lock_guard<std::mutex> lock(m_);
    return !chip() && !guests_ && (line().empty() || settings_.on("queue.paused"));
}

int Queue::busy() { std::lock_guard<std::mutex> lock(m_); return chip(); }

void Queue::loop() {
    for (;;) {
        std::string id;
        {
            std::unique_lock<std::mutex> lock(m_);
            while (!stopping_) {
                const std::vector<Jobs::iterator> w = line();
                bool crowded = false;
                if (!w.empty() && !guests_ && !settings_.on("queue.paused") && chip() < settings_.integer("queue.concurrent") && roomFor(*w[0], crowded)) {
                    Job& j = *w[0];
                    j.crowded = crowded;
                    id = j.id;
                    j.state = "running"; j.started = now(); j.progress = 0; j.stage = "Starting";
                    lastOwner_ = j.owner;
                    *j.cancel = false;
                    const int n = chip();
                    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->state == "running" && !i->tail) i->together = i == w[0] ? n : std::max(i->together, n);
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
    // Steps of its own for the rough form: the engine takes them from its surroundings (engine/speed.patch),
    // and one built without the patch does as before.
    const int rough = integer(j.v, "shape.rough_steps");
    if (rough > 0 && rough < integer(j.v, "shape.steps")) a.push_back("MESHKILN_ROUGH_STEPS=" + num(rough));
    // Four views in turns: front and back, then the sides, which is the order they are kept in.
    if (j.pictures.size() == 4 && on(j.v, "image.turns")) a.push_back("MESHKILN_VIEW_TURNS=1");
    if (!a.empty()) a.insert(a.begin(), "/usr/bin/env");
    a.push_back(text(s, "engine.program"));
    for (size_t i = 0; i < j.pictures.size(); ++i) {
        std::string f = dir + "/" + j.pictures[i].second;
        if (exists(f + ".cut.png")) f += ".cut.png";
        if (j.pictures[i].first == "front") add("--image", f);
        else add("--view", f + ":" + j.pictures[i].first);
    }
    add("--output", dir + "/raw.glb");
    add("--models", text(s, "engine.models"));
    const std::string model = text(j.v, "shape.model");
    if (!model.empty() && model != "trellis") add("--model", model);   // empty in requests from before there was a choice
    // Look-alike sees through the picture's own camera. With the engine's 49 degrees a statue drawn as if from far away
    // came out leaning back 11 to 13 degrees, its underside slanted; with 20 it stands (E77).
    if (model == "pixal3d") add("--fov", text(j.v, "shape.fov"));
    add("--res", text(j.v, "shape.resolution"));
    add("--steps", text(j.v, "shape.steps"));
    add("--seed", text(j.v, "shape.seed"));
    add("--gss", text(j.v, "shape.form_guidance"));
    add("--gsh", text(j.v, "shape.detail_guidance"));
    add("--max-tokens", text(j.v, "shape.max_tokens"));
    if (text(j.v, "image.background") != "auto" && !exists(dir + "/" + (j.pictures.empty() ? "" : j.pictures[0].second) + ".cut.png")) add("--bg-removal", text(j.v, "image.background"));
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

std::vector<std::string> Queue::subjectCommand(const Job& j, const std::string& dir, const Values& s) const {
    std::vector<std::string> a;
    const std::string o[] = {text(s, "engine.finisher"), "--subject", text(s, "engine.models") + "/birefnet.gguf", text(s, "engine.gpu"), text(j.v, "image.subject")};
    a.insert(a.end(), o, o + 5);
    for (size_t i = 0; i < j.pictures.size(); ++i) { const std::string f = dir + "/" + j.pictures[i].second; a.push_back(f); a.push_back(f + ".cut.png"); }
    return a;
}

std::vector<std::string> Queue::cutCommand(const Job& j, const std::string& stl, const std::string& map, const std::string& paints, const std::string& out, const Values& s) const {
    const std::string c = text(j.v, "parts.cut");
    std::vector<std::string> a;
    a.push_back(text(s, "parts.program"));
    a.push_back(stl);
    a.push_back(out);
    const std::string o[] = {"--most", c == "few" ? "6" : c == "many" ? "16" : "10", "--fit", text(j.v, "parts.fit")};
    a.insert(a.end(), o, o + sizeof o / sizeof o[0]);
    if (!map.empty()) { a.push_back("--map"); a.push_back(map); }
    if (!map.empty() && !paints.empty()) { a.push_back("--paints"); a.push_back(paints); }   // what was asked for, so that a shade is not taken for a part
    if (integer(s, "engine.threads") > 0) { a.push_back("--threads"); a.push_back(num(std::min(8, integer(s, "engine.threads")))); }
    return a;
}

// The pieces of a finished model, left in dir/parts.
std::string Queue::cut(const Job& j, const std::string& model, const std::string& dir, const std::atomic<bool>& halt, bool& marked, bool& kept) {
    marked = kept = false;
    const Values s = settings_.all();
    const double begin = j.of.empty() ? j.share : 0;
    FILE* lf = std::fopen((dir + "/log.txt").c_str(), "ab");
    const std::function<void(double, const std::string&)> show = [&](double p, const std::string& stage) {
        std::lock_guard<std::mutex> lock(m_);
        for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == j.id) { i->progress = std::max(i->progress, begin + (1 - begin) * p); if (!stage.empty()) i->stage = stage; }
    };
    std::string why, map;
    double from = 0.05;
    const std::function<void(const std::string&)> line = [&](const std::string& l) {
        if (lf) { std::fprintf(lf, "%s\n", l.c_str()); std::fflush(lf); }
        if (startsWith(l, "[split] ") && l.find("slide") == std::string::npos) why = cleanText(l.substr(8), 300);
        for (size_t i = 0; i < sizeof kCuts / sizeof kCuts[0]; ++i) if (startsWith(l, kCuts[i].tag)) show(from + (1 - from) * kCuts[i].plain, kCuts[i].label);
    };
    std::string stl = library_.file(model, "stl");
    const std::string out = dir + "/parts";
    const int priority = integer(s, "engine.priority");
    const double limit = real(s, "engine.timeout") * 60;
    std::string fault;
    if (stl.empty()) fault = "That model is not here any more.";
    else if (!exists(text(s, "parts.program"))) fault = "The program that cuts is not built. On the server, run: make splitter";
    else if (!removeTree(out) && exists(out)) fault = "The pieces could not be saved.";
    else if (!makeDirs(out)) fault = "The pieces could not be saved.";
    // An STL from elsewhere may have holes, or be far finer than any printer: a sound copy is cut, the file stays as it is.
    if (fault.empty()) {
        Mesh m;
        std::string err;
        if (!loadStl(stl, m, err)) fault = err;
        else {
            const Stats st = measure(m);
            const size_t kMost = 1000000;
            const bool open = !st.watertight, fine = m.triangles() > kMost, words = fileSize(stl) != 84 + 50 * (long long)m.triangles();   // the cutter reads binary STL only
            if (open || fine || words) {
                show(0, open ? "Closing the surface" : "Getting it ready");
                const double big = std::max(st.size[0], std::max(st.size[1], st.size[2])), k = big > 0 ? 1 / big : 1;   // the finisher works in a cube of 1
                float lo[3] = {1e30f, 1e30f, 1e30f};
                for (size_t i = 0; i < m.pos.size(); ++i) lo[i % 3] = std::min(lo[i % 3], m.pos[i]);
                if (open || fine) {
                    for (size_t i = 0; i < m.pos.size(); ++i) m.pos[i] = (float)((m.pos[i] - lo[i % 3]) * k - st.size[i % 3] * k / 2);
                    const std::string o[] = {text(s, "engine.finisher"), dir + "/added.obj", dir + "/sound.glb", "--res", "1024", "--faces", std::to_string(std::min(kMost, std::max<size_t>(300000, m.triangles()))), "--remesh", open ? "on" : "off", "--solid", "on", "--drop", "0"};
                    std::vector<std::string> a(o, o + sizeof o / sizeof o[0]);
                    if (integer(s, "engine.threads") > 0) { a.push_back("--threads"); a.push_back(text(s, "engine.threads")); }
                    if (!writeFile(a[1], objText(m))) fault = "The pieces could not be saved.";
                    else {
                        const ProcessResult r = runProcess(a, priority, limit, halt, line);
                        if (!halt && (r.code != 0 || r.signal || !loadGlb(a[2], m, err))) fault = "Its surface has holes that could not be closed, so it cannot be cut.";
                        for (size_t i = 0; fault.empty() && i < m.pos.size(); ++i) m.pos[i] = (float)((m.pos[i] + st.size[i % 3] * k / 2) / k + lo[i % 3]);
                    }
                }
                stl = dir + "/sound.stl";
                if (fault.empty() && !halt && !writeStl(stl, m, false)) fault = "The pieces could not be saved.";
            }
        }
    }
    const bool first = on(j.v, "parts.first") && on(j.v, "parts.paint");   // only mark the parts, for somebody to look at
    if (fault.empty() && painter_ && on(j.v, "parts.paint")) {
        // What was asked for: a person's own pieces, or those of a model kit with or without the arms apart.
        const bool small = text(j.v, "parts.cut") == "many";
        const std::string list = text(j.v, "parts.list"), key = list.empty() ? (small ? "many" : "normal") : list;
        int tries = 0;
        const std::string before = library_.map(model, key, &tries);
        if (!before.empty() && !first) {   // looked at and found good: the cut follows exactly that
            map = before; kept = true;
            if (lf) std::fprintf(lf, "The parts as they were marked before.\n");
        } else {
            show(0, "Looking at it from four sides");
            std::vector<std::string> a;
            a.push_back(text(s, "parts.program")); a.push_back("--sheet"); a.push_back(stl); a.push_back(dir + "/sheet.png");
            const ProcessResult r = runProcess(a, priority, limit, halt, line);
            std::string no = r.code == 0 && !r.signal ? "" : "the model could not be drawn from four sides";
            if (no.empty() && !halt) {
                show(0.02, "Marking the parts");
                no = painter_(dir + "/sheet.png", small, list, tries, dir + "/map.png", dir + "/paint.txt", [&]() { return (bool)halt; }, [&](double p) { show(0.02 + (first ? 0.97 : 0.8) * p, ""); });
                if (no.empty()) { map = dir + "/map.png"; from = 0.82; library_.setMap(model, map, key, list.empty() ? usualPieces(small) : list, text(j.v, "parts.cut")); }
            }
            if (!no.empty() && !halt) {
                if (first) fault = "The parts could not be marked in colours: " + no + ".";
                else if (lf) std::fprintf(lf, "No colours for the parts (%s); the shape alone decides.\n", no.c_str());
            }
        }
    }
    if (fault.empty() && !halt && first && map.empty()) fault = "The parts could not be marked in colours: no picture model is on this server.";
    if (fault.empty() && !halt && first) marked = true;
    else if (fault.empty() && !halt) {
        const std::string asked = text(j.v, "parts.list");
        const ProcessResult r = runProcess(cutCommand(j, stl, map, paintsOf(asked.empty() ? usualPieces(text(j.v, "parts.cut") == "many") : asked), out, s), priority, limit, halt, line);
        if (r.timedOut) fault = "Cutting took longer than the limit in Settings.";
        else if (r.signal) fault = "The program that cuts crashed (signal " + num(r.signal) + ").";
        else if (r.code != 0) fault = why.empty() ? "The program that cuts stopped with code " + num(r.code) + "." : why;
    }
    if (lf) std::fclose(lf);
    return fault;
}

void Queue::run(const std::string& id) {
    Job j;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) {
            // The bar is shared by time, as far as it is known.
            const double cut = times_.get(on(i->v, "parts.paint") ? "pieces" : "pieces-shape").asNumber(), all = expected(*i, i->together);
            i->share = !cuts(i->v) || !i->of.empty() ? 1 : cut > 0 && all > 0 ? std::min(0.97, std::max(0.3, 1 - cut / all)) : 0.8;
            j = *i;
        }
    }
    const bool pieces = cuts(j.v), only = !j.of.empty();
    const Values s = settings_.all();
    const std::string dir = dirOf(id);
    const bool color = on(j.v, "texture.enabled");
    const std::string ai = text(j.v, "shape.model");
    const int detail = integer(j.v, "shape.resolution"), passes = detail / 512;   // Direct3D-V3: 512, then 1024, then 1536
    std::string log;
    FILE* lf = std::fopen((dir + "/log.txt").c_str(), "wb");   // starts anew also for a cut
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
    double peak = 0, most = 0;   // the most its programs held on the graphics chip and in memory, looked at every second; read when the watcher is done
    std::thread watch([&]() {
        for (int tick = 0; !over; ++tick) {
            if (stopping_ || *j.cancel) halt = true;
            if (!only && tick % 10 == 0) { double c, r; held("/" + id + "/", c, r); peak = std::max(peak, c); most = std::max(most, r); }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
    const double limit = real(s, "engine.timeout") * 60;
    std::string error;
    ProcessResult r = {false, false, false, -1, 0};
    if (!only && clearing_) clearing_(j.crowded);
    if (!only) for (size_t i = 0; i < j.pictures.size(); ++i) settleAlpha(dir + "/" + j.pictures[i].second);
    if (only) r.code = 0;
    else if (!exists(text(s, "engine.program"))) error = "The engine is not built yet. Run: make engine";
    else {
        for (size_t i = 0; i < j.pictures.size(); ++i) std::remove((dir + "/" + j.pictures[i].second + ".cut.png").c_str());
        if (text(j.v, "image.background") != "threshold" && exists(text(s, "engine.models") + "/birefnet.gguf")) {
            progress(id, 0.01, "Cutting out the subject");
            r = runProcess(subjectCommand(j, dir, s), integer(s, "engine.priority"), limit, halt, line);
            // Without a clear subject the engine's own way decides, for all of them alike.
            if (r.code != 0 || r.signal) for (size_t i = 0; i < j.pictures.size(); ++i) std::remove((dir + "/" + j.pictures[i].second + ".cut.png").c_str());
        }
        r = runProcess(engineCommand(j, dir, s), integer(s, "engine.priority"), limit, halt, line);
        if (r.code == 0 && !r.signal && !r.timedOut && !halt) {
            // The rest is the processor's work, so the chip can start on the next one. Not before pieces: they are painted on the chip.
            if (!pieces && on(s, "queue.overlap")) {
                { std::lock_guard<std::mutex> lock(m_); for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) i->tail = true; }
                cv_.notify_all();
            }
            r = runProcess(finishCommand(j, dir, s), integer(s, "engine.priority"), limit, halt, line);
        }
    }
    if (lf) std::fclose(lf);

    bool halted = halt;
    std::string model = only ? j.of : "";
    if (error.empty() && !halted && !only) {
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
            const std::string from = text(s, "engine.models");   // models-f16: the size of the files it was made with
            const size_t type = from.rfind("models-");
            if (type != std::string::npos) extra.set("weights", from.substr(type + 7));
            model = library_.publish(j.name, dir + "/final.glb", color ? dir + "/raw.glb" : "", color ? dir + "/raw_base.png" : "",
                                     !originalIn(dir).empty() ? originalIn(dir) : dir + "/" + (j.pictures.empty() ? "" : j.pictures[0].second), j.v, extra, error);
        }
    }
    const long long made = now();
    std::string uncut;
    bool marked = false, kept = false;
    if (pieces && error.empty() && !halted && !model.empty()) {
        if (!only) {   // from here on a restart only has the pieces left to do
            std::lock_guard<std::mutex> lock(m_);
            for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) { i->model = i->of = model; saveJob(*i); }
        }
        uncut = cut(j, model, dir, halt, marked, kept);
        halted = halt;
        std::string no;
        // Only marked: the pieces it may have stay as they are until somebody says cut.
        if (!halted && !(marked && uncut.empty()) && !library_.setParts(model, dir + "/parts", uncut, j.v, no) && uncut.empty()) uncut = no;
        if (only) error = uncut;
    }
    over = true;
    watch.join();
    std::lock_guard<std::mutex> lock(m_);
    for (Jobs::iterator i = jobs_.begin(); i != jobs_.end(); ++i) if (i->id == id) {
        i->tail = false;
        if (halted && stopping_ && !*j.cancel) { i->state = "waiting"; i->started = 0; saveJob(*i); break; }
        i->finished = now();
        i->model = model;
        i->error = error;
        // Stopped while it was cut: the whole model is there all the same.
        i->state = halted && (only || model.empty()) ? "cancelled" : model.empty() || !error.empty() ? "failed" : "done";
        if (!only) i->of = "";
        if (i->state == "done") {
            i->progress = 1;
            if (!only) learn(*i, (double)(made - i->started), peak, most);
            if (pieces && !halted && uncut.empty() && !marked) {
                const std::string k = on(i->v, "parts.paint") && !kept ? "pieces" : "pieces-shape";   // with the colours there already it is as quick as by shape
                const double t = (double)(now() - (only ? i->started : made)), old = times_.get(k).asNumber();
                times_.set(k, old > 0 ? 0.6 * old + 0.4 * t : t);
                writeFile(settings_.get("folders.work") + "/times.json", times_.dump());
            }
        }
        i->stage = "";
        saveJob(*i);
        // Only the record and the log stay; the model is in the library.
        const std::vector<std::string> files = listDir(dir);
        for (size_t k = 0; k < files.size(); ++k)
            if (files[k] != "job.json" && files[k] != "log.txt") removeTree(dir + "/" + files[k]);
        if (i->forget && i->state != "done") { removeTree(dir); jobs_.erase(i); }
        break;
    }
    prune();
    cv_.notify_all();   // there is room for the next one
}

}  // namespace mk
