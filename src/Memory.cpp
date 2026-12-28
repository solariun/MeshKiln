// SPDX-License-Identifier: MIT
#include "Memory.h"

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>

#include "Util.h"

namespace mk {

using inix::Json;

namespace {

typedef std::map<std::string, double> Fields;

// "MemTotal:  95598460 kB" and "drm-memory-gtt:\t12 KiB" as bytes by name; a bare number stays as it is.
Fields fields(const std::string& text) {
    Fields f;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string value = trim(line.substr(colon + 1));
        char* rest = 0;
        double v = std::strtod(value.c_str(), &rest);
        if (rest == value.c_str()) continue;
        const std::string unit = lower(trim(rest));
        if (unit == "kb" || unit == "kib") v *= 1024;
        else if (unit == "mb" || unit == "mib") v *= 1048576;
        f[trim(line.substr(0, colon))] = v;
    }
    return f;
}

double of(const Fields& f, const char* key) {
    const Fields::const_iterator i = f.find(key);
    return i == f.end() ? 0 : i->second;
}

bool digits(const std::string& s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos; }

// What a program holds on the graphics chip. Linux tells it for each open handle of the chip; one that was
// opened once and shared shows up several times, so each client counts once.
double chipOf(const std::string& dir) {
    std::map<double, double> clients;
    const std::vector<std::string> open = listDir(dir + "/fdinfo");
    for (size_t i = 0; i < open.size(); ++i) {
        std::string t;
        if (!readFile(dir + "/fdinfo/" + open[i], t, 1 << 16) || t.find("drm-client-id") == std::string::npos) continue;
        const Fields f = fields(t);
        // Newer systems say what is in memory now, older ones only what was asked for.
        const bool now = f.count("drm-resident-gtt") || f.count("drm-resident-vram");
        const double held = now ? of(f, "drm-resident-gtt") + of(f, "drm-resident-vram") : of(f, "drm-memory-gtt") + of(f, "drm-memory-vram");
        double& most = clients[of(f, "drm-client-id")];
        most = std::max(most, held);
    }
    double sum = 0;
    for (std::map<double, double>::const_iterator i = clients.begin(); i != clients.end(); ++i) sum += i->second;
    return sum;
}

struct Part {
    Part() : chip(0), ram(0), files(0) {}
    std::string kind, command;   // command: all it was started with, to tell whose work it is
    double chip, ram, files;
};

struct Seen { Json answer; std::vector<Part> parts; };

Seen measure() {
    // For the tests: a folder that stands in for the system's own "/".
    const char* e = std::getenv("MESHKILN_SYSTEM");
    const std::string root = e ? e : "", proc = root + "/proc";
    Json j = Json::object();

    // Every program that this server started, with all it started in turn, as one part.
    std::map<long, long> parent;
    const std::vector<std::string> all = listDir(proc);
    for (size_t i = 0; i < all.size(); ++i) {
        std::string t;
        if (!digits(all[i]) || !readFile(proc + "/" + all[i] + "/stat", t, 4096)) continue;
        const size_t name = t.rfind(')');   // "12 (a name) S 1 ...": the name may hold anything
        if (name == std::string::npos || name + 4 >= t.size()) continue;
        parent[std::atol(all[i].c_str())] = std::atol(t.c_str() + name + 4);
    }
    const long self = (long)getpid();
    std::map<long, Part> parts;   // by the program the server itself started
    for (std::map<long, long>::const_iterator i = parent.begin(); i != parent.end(); ++i) {
        long top = i->first;
        for (int deep = 0; deep < 64; ++deep) {
            const std::map<long, long>::const_iterator up = parent.find(top);
            if (up == parent.end() || up->second == self) break;
            top = up->second;
        }
        const std::map<long, long>::const_iterator up = parent.find(top);
        if (up == parent.end() || up->second != self) continue;
        const std::string dir = proc + "/" + num((double)i->first);
        Part& p = parts[top];
        std::string t;
        if (readFile(dir + "/status", t, 1 << 16)) {
            const Fields f = fields(t);
            p.ram += of(f, "RssAnon") + of(f, "RssShmem");
            p.files += of(f, "RssFile");
        }
        p.chip += chipOf(dir);
        std::string words;
        if (readFile(dir + "/cmdline", words, 1 << 15)) p.command += words;
        if (i->first == top && !words.empty()) {
            const std::string program = words.substr(0, words.find('\0'));
            const size_t slash = program.rfind('/');
            p.kind = startsWith(slash == std::string::npos ? program : program.substr(slash + 1), "sd-") ? "picture" : "shape";
        }
    }
    Seen seen;
    std::vector<Part> held;
    for (std::map<long, Part>::const_iterator i = parts.begin(); i != parts.end(); ++i) seen.parts.push_back(i->second);
    for (std::map<long, Part>::const_iterator i = parts.begin(); i != parts.end(); ++i)
        if (!i->second.kind.empty() && i->second.chip + i->second.ram >= 64 * 1048576.0) held.push_back(i->second);   // not the small helpers
    std::stable_sort(held.begin(), held.end(), [](const Part& a, const Part& b) { return a.kind < b.kind; });

    // An AMD chip says how much there is and how much is taken, of its own memory and of the computer's.
    double chipTotal = 0, chipUsed = 0, shared = 0;
    for (int i = 0; i < 16; ++i) {
        const std::string dev = root + "/sys/class/drm/card" + num(i) + "/device/mem_info_";
        std::string a, b, c, d;
        if (!readFile(dev + "gtt_total", a, 64) || !readFile(dev + "gtt_used", b, 64)) continue;
        const double own = readFile(dev + "vram_total", c, 64) && readFile(dev + "vram_used", d, 64) ? std::atof(c.c_str()) : 0;
        if (std::atof(a.c_str()) + own <= chipTotal) continue;
        chipTotal = std::atof(a.c_str()) + own;
        shared = std::atof(b.c_str());
        chipUsed = shared + (own > 0 ? std::atof(d.c_str()) : 0);
    }
    if (chipTotal > 0) {
        Json c = Json::object(), list = Json::array();
        double ours = 0;
        for (size_t i = 0; i < held.size(); ++i) if (held[i].chip > 0) {
            list.push(Json::object().set("kind", held[i].kind).set("bytes", held[i].chip));
            ours += held[i].chip;
        }
        c.set("total", chipTotal).set("used", chipUsed).set("other", std::max(0.0, chipUsed - ours)).set("free", std::max(0.0, chipTotal - chipUsed)).set("parts", list);
        j.set("chip", c);
    }

    std::string t;
    if (readFile(proc + "/meminfo", t, 1 << 16)) {
        const Fields f = fields(t);
        const double total = of(f, "MemTotal"), used = std::max(0.0, total - of(f, "MemAvailable")), free = of(f, "MemFree");
        if (total > 0) {
            Json r = Json::object(), list = Json::array();
            double ours = 0;
            for (size_t i = 0; i < held.size(); ++i) {
                list.push(Json::object().set("kind", held[i].kind).set("bytes", held[i].ram).set("files", held[i].files));
                ours += held[i].ram;
            }
            const double chip = std::min(shared, used);
            r.set("total", total).set("used", used).set("chip", chip).set("other", std::max(0.0, used - chip - ours));
            r.set("kept", std::max(0.0, total - used - free)).set("free", free).set("parts", list);
            j.set("ram", r);
        }
    }
    seen.answer = j;
    return seen;
}

Seen latest() {
    static std::mutex m;
    static Seen last;
    static std::chrono::steady_clock::time_point when;
    static bool have = false;
    std::lock_guard<std::mutex> lock(m);
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    if (!have || now - when >= std::chrono::seconds(1)) { last = measure(); when = now; have = true; }
    return last;
}

}  // namespace

Json memory() { return latest().answer; }

void held(const std::string& mark, double& chip, double& ram) {
    const Seen seen = latest();
    chip = ram = 0;
    for (size_t i = 0; i < seen.parts.size(); ++i) if (seen.parts[i].command.find(mark) != std::string::npos) { chip += seen.parts[i].chip; ram += seen.parts[i].ram; }
}

double chipLimit() {
    if (const char* e = std::getenv("MESHKILN_CHIP_GB")) return std::atof(e) * 1073741824.0;   // for the tests
    static const double found = []() {
        double most = 0;
        for (int i = 0; i < 16; ++i) {
            std::string t;
            if (readFile("/sys/class/drm/card" + num(i) + "/device/mem_info_gtt_total", t, 64)) most = std::max(most, std::atof(t.c_str()));
        }
        return most;
    }();
    return found;
}

double ramTotal() {
    if (const char* e = std::getenv("MESHKILN_RAM_GB")) return std::atof(e) * 1073741824.0;
    const char* e = std::getenv("MESHKILN_SYSTEM");
    std::string t;
    return readFile(std::string(e ? e : "") + "/proc/meminfo", t, 1 << 16) ? of(fields(t), "MemTotal") : 0;
}

bool chipShares() {
    if (std::getenv("MESHKILN_CHIP_GB")) return true;
    const char* e = std::getenv("MESHKILN_SYSTEM");
    for (int i = 0; i < 16; ++i) {
        const std::string dev = std::string(e ? e : "") + "/sys/class/drm/card" + num(i) + "/device/mem_info_";
        std::string a, b;
        if (readFile(dev + "gtt_total", a, 64) && std::atof(a.c_str()) > (readFile(dev + "vram_total", b, 64) ? std::atof(b.c_str()) : 0)) return true;
    }
    return false;
}

double chipHeld(const std::string& mark) {
    double chip, ram;
    held(mark, chip, ram);
    return chip;
}

}  // namespace mk
