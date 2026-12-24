// SPDX-License-Identifier: MIT
#include "Library.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

#include "Util.h"

namespace mk {

namespace {
struct Entry { std::string id; long long time; Json j; };
struct Newest { bool operator()(const Entry& a, const Entry& b) const { return a.time != b.time ? a.time > b.time : a.id < b.id; } };
struct ByName { bool operator()(const Entry& a, const Entry& b) const { return lower(a.j.get("title").asString()) < lower(b.j.get("title").asString()); } };
struct Biggest { bool operator()(const Entry& a, const Entry& b) const { return a.j.get("bytes").asNumber() > b.j.get("bytes").asNumber(); } };

Json printValues(const Values& v) {
    Json j = Json::object();
    const std::deque<inix::Param>& all = schema().params();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].hasTag("generate")) j.set(all[i].key(), text(v, all[i].key()));
    return j;
}
}  // namespace

bool Library::prepare() { return makeDirs(dir() + "/.meshkiln"); }

bool Library::has(const std::string& id) const {
    struct stat s;   // lstat: a link planted in the folder must not serve files from elsewhere
    return safeId(id) && lstat((dir() + "/" + id + ".stl").c_str(), &s) == 0 && S_ISREG(s.st_mode);
}

std::string Library::freeName(const std::string& title) const {
    const std::string base = slug(title);
    std::string id = base;
    for (int n = 2; exists(dir() + "/" + id + ".stl"); ++n) id = base + "-" + num(n);
    return id;
}

Json Library::info(const std::string& id) {
    if (!has(id)) return Json();
    const std::string stl = dir() + "/" + id + ".stl";
    const long long t = fileTime(stl), mt = fileStamp(meta(id, ".json")), st = fileStamp(stl);
    const long long key = st * 31 + mt * 7 + fileSize(stl);
    {
        std::lock_guard<std::mutex> lock(cacheM_);
        const std::map<std::string, std::pair<long long, Json> >::const_iterator i = cache_.find(stl);
        if (i != cache_.end() && i->second.first == key) return i->second.second;
    }
    std::string s;
    Json j;
    if (!readFile(meta(id, ".json"), s, 1 << 20) || !Json::parse(s, j) || !j.isObject()) j = Json::object();
    if (!j.has("title")) j.set("title", id);
    if (!j.has("created")) j.set("created", t);
    j.set("id", id).set("bytes", fileSize(stl)).set("version", std::to_string(st) + "-" + std::to_string(mt));
    j.set("color", exists(meta(id, ".color.glb"))).set("shape", exists(meta(id, ".glb")));
    j.set("source", !file(id, "source").empty());
    std::lock_guard<std::mutex> lock(cacheM_);
    cache_[stl] = std::make_pair(key, j);
    return j;
}

Json Library::list(const std::string& query, const std::string& filter, const std::string& sort, size_t page, size_t per) {
    const std::vector<std::string> names = listDir(dir());
    const std::string q = lower(query);
    std::vector<Entry> v;
    for (size_t i = 0; i < names.size(); ++i) {
        if (!endsWith(names[i], ".stl")) continue;
        Entry e;
        e.id = names[i].substr(0, names[i].size() - 4);
        e.j = info(e.id);
        if (!e.j.isObject()) continue;
        if (!q.empty() && lower(e.j.get("title").asString() + " " + e.id + " " + e.j.get("by").asString()).find(q) == std::string::npos) continue;
        if (filter == "color" && !e.j.get("color").asBool()) continue;
        if (filter == "plain" && e.j.get("color").asBool()) continue;
        if (filter == "tight" && !e.j.get("stats").get("watertight").asBool()) continue;
        e.time = (long long)e.j.get("created").asNumber();
        v.push_back(e);
    }
    if (sort == "name") std::sort(v.begin(), v.end(), ByName());
    else if (sort == "size") std::sort(v.begin(), v.end(), Biggest());
    else std::sort(v.begin(), v.end(), Newest());
    Json items = Json::array();
    const size_t pages = std::max<size_t>(1, (v.size() + per - 1) / per);
    page = std::min(std::max<size_t>(1, page), pages);
    for (size_t i = (page - 1) * per; i < v.size() && i < page * per; ++i) items.push(v[i].j);
    Json out = Json::object();
    return out.set("items", items).set("total", v.size()).set("page", page).set("pages", pages);
}

std::string Library::file(const std::string& id, const std::string& kind) {
    if (!has(id)) return "";
    std::string p;
    if (kind == "stl") return dir() + "/" + id + ".stl";
    if (kind == "glb") p = exists(meta(id, ".color.glb")) ? meta(id, ".color.glb") : meta(id, ".glb");
    if (kind == "source") { p = meta(id, ".src.png"); if (!exists(p)) p = meta(id, ".src.jpg"); }
    if (kind == "thumb") {
        p = meta(id, ".png");
        std::lock_guard<std::mutex> lock(m_);
        if (!exists(p)) {   // an STL somebody dropped into the folder
            Mesh m;
            std::string err;
            if (fileSize(dir() + "/" + id + ".stl") > (300LL << 20) || !loadStl(dir() + "/" + id + ".stl", m, err)) return "";
            writeThumbnail(p, m, NULL, 320);
            if (!exists(meta(id, ".json"))) {
                Json j = Json::object();
                j.set("title", id).set("created", fileTime(dir() + "/" + id + ".stl")).set("stats", statsJson(measure(m)));
                writeFile(meta(id, ".json"), j.dump());
            }
        }
    }
    return !p.empty() && exists(p) ? p : "";
}

// The list's picture: the colored copy when there is one, else the plain shape.
void Library::picture(const std::string& id, const Mesh& m, const Values& v) {
    Mesh c;
    Texture t;
    std::string err;
    const bool colored = loadTexture(meta(id, ".tex.png"), t) && loadGlb(meta(id, ".color.glb"), c, err) && place(c, v, err);
    writeThumbnail(meta(id, ".png"), colored ? c : m, colored ? &t : NULL, 320);
}

std::string Library::publish(const std::string& name, const std::string& glb, const std::string& colorGlb, const std::string& texture,
                             const std::string& source, const Values& v, const Json& extra, std::string& err) {
    Mesh m;
    if (!loadGlb(glb, m, err) || !place(m, v, err)) return "";
    const Stats st = measure(m);
    std::string data;
    std::lock_guard<std::mutex> lock(m_);
    err = "The finished model could not be saved in " + dir() + ".";
    if (!prepare()) return "";
    const std::string id = freeName(name);
    // Companions first, the STL last: once the STL is visible, everything else is there.
    if (!readFile(glb, data) || !writeFile(meta(id, ".glb"), data)) return "";
    if (!colorGlb.empty()) {
        if (!readFile(texture, data) || !writeFile(meta(id, ".tex.png"), data)) return "";
        if (!readFile(colorGlb, data) || !writeFile(meta(id, ".color.glb"), data)) return "";
    }
    if (!source.empty() && readFile(source, data)) writeFile(meta(id, endsWith(source, ".jpg") ? ".src.jpg" : ".src.png"), data);
    picture(id, m, v);
    Json j = extra;
    j.set("title", name).set("created", (long long)std::time(NULL)).set("params", printValues(v)).set("stats", statsJson(st));
    if (!writeFile(meta(id, ".json"), j.dump())) return "";
    if (!writeStl(dir() + "/" + id + ".stl", m, text(v, "print.format") == "ascii")) return "";
    err.clear();
    return id;
}

bool Library::resize(const std::string& id, const Values& changes, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id);
    if (!j.isObject()) { err = "That model is not here any more."; return false; }
    if (!exists(meta(id, ".glb"))) { err = "This STL was added by hand, so it has no original to size again."; return false; }
    Values v = settings_.all();
    const std::vector<Json::Member>& old = j.get("params").members();
    for (size_t i = 0; i < old.size(); ++i) v[old[i].first] = old[i].second.asString();
    for (Values::const_iterator i = changes.begin(); i != changes.end(); ++i) {
        const inix::Param* p = schema().find(i->first);
        std::string ok;
        if (!p || !startsWith(i->first, "print.")) { err = "Only print settings can change here."; return false; }
        if (!p->check(i->second, ok, err)) return false;
        v[i->first] = ok;
    }
    Mesh m;
    if (!loadGlb(meta(id, ".glb"), m, err) || !place(m, v, err)) return false;
    if (!writeStl(dir() + "/" + id + ".stl", m, text(v, "print.format") == "ascii")) { err = "The STL could not be written."; return false; }
    picture(id, m, v);
    j.set("params", printValues(v)).set("stats", statsJson(measure(m)));
    return writeFile(meta(id, ".json"), j.dump());
}

std::string Library::import(const std::string& name, const std::string& data, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    if (!prepare()) { err = "The finished models folder cannot be written."; return ""; }
    const std::string id = freeName(name), tmp = meta(id, ".incoming");
    Mesh m;
    if (!writeFile(tmp, data)) { err = "The file could not be saved."; return ""; }
    if (!loadStl(tmp, m, err)) { std::remove(tmp.c_str()); return ""; }
    Json j = Json::object();
    j.set("title", name).set("created", (long long)std::time(NULL)).set("imported", true).set("stats", statsJson(measure(m)));
    writeThumbnail(meta(id, ".png"), m, NULL, 320);
    if (!writeFile(meta(id, ".json"), j.dump()) || std::rename(tmp.c_str(), (dir() + "/" + id + ".stl").c_str()) != 0) {
        err = "The file could not be saved.";
        return "";
    }
    return id;
}

bool Library::rename(const std::string& id, const std::string& title, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id);
    if (!j.isObject()) { err = "That model is not here any more."; return false; }
    if (title.empty()) { err = "Give the model a name."; return false; }
    if (!prepare() || !writeFile(meta(id, ".json"), j.set("title", title).dump())) { err = "The name could not be saved."; return false; }
    return true;
}

bool Library::remove(const std::string& id, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    if (!has(id)) { err = "That model is not here any more."; return false; }
    const std::string trash = dir() + "/.trash/" + stamp(std::time(NULL)) + "-" + randomId(2);
    if (!makeDirs(trash)) { err = "The model could not be moved to the trash."; return false; }
    if (std::rename((dir() + "/" + id + ".stl").c_str(), (trash + "/" + id + ".stl").c_str()) != 0) {
        err = "The model could not be moved to the trash.";
        return false;
    }
    const char* ext[] = {".json", ".png", ".glb", ".color.glb", ".tex.png", ".src.png", ".src.jpg"};
    for (size_t i = 0; i < 6; ++i) std::rename(meta(id, ext[i]).c_str(), (trash + "/" + id + ext[i]).c_str());
    return true;
}

}  // namespace mk
