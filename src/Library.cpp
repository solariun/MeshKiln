// SPDX-License-Identifier: MIT
#include "Library.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

#include "Util.h"

namespace mk {

Json printValues(const Values& v) {
    Json j = Json::object();
    const std::deque<inix::Param>& all = schema().params();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].hasTag("generate")) j.set(all[i].key(), text(v, all[i].key()));
    return j;
}

namespace {
struct Entry { std::string id; long long time; Json j; };
struct Newest { bool operator()(const Entry& a, const Entry& b) const { return a.time != b.time ? a.time > b.time : a.id < b.id; } };
struct ByName { bool operator()(const Entry& a, const Entry& b) const { return lower(a.j.get("title").asString()) < lower(b.j.get("title").asString()); } };
struct Biggest { bool operator()(const Entry& a, const Entry& b) const { return a.j.get("bytes").asNumber() > b.j.get("bytes").asNumber(); } };

// What a model without a shape beside it was made with, if known, and its print settings now.
Json printed(const Json& was, const Values& v) {
    Json j = was.isObject() ? was : Json::object();
    const Json all = printValues(v);
    for (size_t i = 0; i < all.members().size(); ++i) if (startsWith(all.members()[i].first, "print.") || startsWith(all.members()[i].first, "parts.")) j.set(all.members()[i].first, all.members()[i].second);
    return j;
}
// Print settings that leave a shape as it is.
void neutral(Values& v, const Mesh& m) {
    const char* plain[][2] = {{"print.sharp", "0"}, {"print.axis", "height"}, {"print.base", "none"}, {"print.rotate_x", "0"}, {"print.rotate_y", "0"}, {"print.rotate_z", "0"}, {"print.mirror", "off"}, {"print.upright", "off"}};
    for (size_t i = 0; i < sizeof plain / sizeof plain[0]; ++i) v[plain[i][0]] = plain[i][1];
    v["print.size"] = num(std::max(1.0, measure(m).size[2]));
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
    j.set("color", exists(meta(id, ".color.glb"))).set("shape", true);   // every STL can be sized again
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
    if (kind == "map") p = meta(id, ".map.png");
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

// The list's picture: the colored copy when there is one, else the plain shape. Returns what is straight up for a
// colored copy that leans, for the page: it shows that copy as it came, and stands it up itself.
Json Library::picture(const std::string& id, const Mesh& m, const Values& v) {
    Mesh c;
    Texture t;
    std::string err;
    Json up;
    double u[3];
    bool colored = loadTexture(meta(id, ".tex.png"), t) && loadGlb(meta(id, ".color.glb"), c, err);
    if (colored && on(v, "print.upright") && lean(c, u) > 0) { up = Json::array(); for (int i = 0; i < 3; ++i) up.push(u[i]); }
    colored = colored && place(c, v, err);
    writeThumbnail(meta(id, ".png"), colored ? c : m, colored ? &t : NULL, 320);
    return up;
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
    Json j = extra;
    j.set("upright", picture(id, m, v));
    j.set("title", name).set("created", (long long)std::time(NULL)).set("params", printValues(v)).set("stats", statsJson(st));
    if (!writeFile(meta(id, ".json"), j.dump())) return "";
    if (!writeStl(dir() + "/" + id + ".stl", m, text(v, "print.format") == "ascii")) return "";
    err.clear();
    return id;
}

namespace {
void le(std::string& s, unsigned long v, int bytes) { for (int i = 0; i < bytes; ++i) s += (char)(v >> (8 * i) & 255); }
unsigned long crc32(const std::string& d) {
    static std::vector<unsigned long> t;   // only ever filled with the library's lock held
    if (t.empty()) for (unsigned long i = 0; i < 256; ++i) { unsigned long c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1; t.push_back(c); }
    unsigned long c = 0xFFFFFFFFUL;
    for (size_t i = 0; i < d.size(); ++i) c = t[(c ^ (unsigned char)d[i]) & 255] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}
// A ZIP without compression: STL files hardly shrink, and every system opens it.
class Zip {
public:
    Zip() : count_(0) {}
    void add(const std::string& name, const std::string& data) {
        std::string h;
        le(h, 20, 2); le(h, 0x800, 2); le(h, 0, 2); le(h, 0, 2); le(h, 0x5C21, 2);   // UTF-8 names; a fixed date
        le(h, crc32(data), 4); le(h, data.size(), 4); le(h, data.size(), 4); le(h, name.size(), 2); le(h, 0, 2);
        const size_t at = out_.size();
        out_ += "PK\3\4" + h + name + data;
        list_ += "PK\1\2"; le(list_, 20, 2); list_ += h; le(list_, 0, 2); le(list_, 0, 2); le(list_, 0, 2); le(list_, 0, 4); le(list_, at, 4); list_ += name;
        ++count_;
    }
    std::string done() {
        const size_t at = out_.size(), n = list_.size();
        out_ += list_ + "PK\5\6"; le(out_, 0, 4); le(out_, count_, 2); le(out_, count_, 2); le(out_, n, 4); le(out_, at, 4); le(out_, 0, 2);
        return out_;
    }
private:
    std::string out_, list_;
    size_t count_;
};
std::string two(int n) { return (n < 10 ? "0" : "") + num(n); }
}  // namespace

bool Library::setParts(const std::string& id, const std::string& from, const std::string& fault, const Values& v, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id), parts;
    if (!j.isObject()) { err = "That model is not here any more."; return false; }
    const std::string dir = meta(id, ".parts"), fresh = dir + ".new";
    std::string s;
    removeTree(fresh);
    if (fault.empty()) {
        if (!readFile(from + "/parts.json", s, 1 << 20) || !Json::parse(s, parts) || !makeDirs(fresh)) { err = "The pieces could not be read."; return false; }
        const std::vector<std::string> files = listDir(from);
        for (size_t i = 0; i < files.size(); ++i) if (!readFile(from + "/" + files[i], s) || !writeFile(fresh + "/" + files[i], s)) { removeTree(fresh); err = "The pieces could not be saved."; return false; }
    }
    removeTree(dir);
    if (fault.empty() && std::rename(fresh.c_str(), dir.c_str()) != 0) { err = "The pieces could not be saved."; return false; }
    j.set("parts", parts).set("parts_error", fault);
    Json marked = j.get("marked");   // the pieces follow the colours it has, or they do not
    if (marked.isObject()) {
        const std::map<std::string, std::string>::const_iterator list = v.find("parts.list"), cut = v.find("parts.cut"), paint = v.find("parts.paint");
        const std::string key = list != v.end() && !list->second.empty() ? list->second : cut != v.end() && cut->second == "many" ? "many" : "normal";
        j.set("marked", marked.set("done", fault.empty() && paint != v.end() && paint->second == "on" && marked.get("key").asString() == key));
    }
    Json p = j.get("params");
    if (!p.isObject()) p = Json::object();
    for (Values::const_iterator i = v.begin(); i != v.end(); ++i) if (startsWith(i->first, "parts.") && schema().find(i->first)->hasTag("generate")) p.set(i->first, i->second);
    return writeFile(meta(id, ".json"), j.set("params", p).dump());
}

std::string Library::map(const std::string& id, const std::string& key, int* tries) {
    std::lock_guard<std::mutex> lock(m_);
    const Json j = info(id), m = j.isObject() ? j.get("marked") : Json();
    const bool same = m.isObject() && m.get("key").asString() == key && exists(meta(id, ".map.png"));
    if (tries) *tries = same ? (int)m.get("tries").asNumber() : 0;
    return same ? meta(id, ".map.png") : "";
}

// The last few paintings stay, since the next one is not always the better one: <id>.map.<n>.png, n as in tries, and
// <id>.map.png is the one the cut follows.
static const size_t kMaps = 4;

static std::string mapFile(const std::string& base, int n) { return base + ".map." + num(n) + ".png"; }

static void dropMaps(const std::string& base, const Json& marked) {
    const Json kept = marked.isObject() ? marked.get("kept") : Json();
    for (size_t i = 0; i < kept.size(); ++i) std::remove(mapFile(base, (int)kept.at(i).asNumber()).c_str());
}

bool Library::setMap(const std::string& id, const std::string& png, const std::string& key, const std::string& list, const std::string& cut) {
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id), m = Json::object();
    const std::string base = meta(id, "");
    std::string data, was;
    if (!j.isObject() || !readFile(png, data)) return false;
    const Json old = j.get("marked");
    const bool same = old.isObject() && old.get("key").asString() == key;
    const int before = same ? (int)old.get("tries").asNumber() : 0;
    std::vector<int> kept;
    if (same) for (size_t i = 0; i < old.get("kept").size(); ++i) kept.push_back((int)old.get("kept").at(i).asNumber());
    else dropMaps(base, old);
    if (same && kept.empty() && before > 0 && readFile(meta(id, ".map.png"), was) && writeFile(mapFile(base, before), was)) kept.push_back(before);   // one from before they were kept
    if (!writeFile(meta(id, ".map.png"), data) || !writeFile(mapFile(base, before + 1), data)) return false;
    kept.push_back(before + 1);
    while (kept.size() > kMaps) { std::remove(mapFile(base, kept[0]).c_str()); kept.erase(kept.begin()); }
    Json all = Json::array();
    for (size_t i = 0; i < kept.size(); ++i) all.push(Json(kept[i]));
    m.set("key", key).set("list", list).set("cut", cut).set("done", false).set("tries", before + 1).set("kept", all).set("use", before + 1);
    return writeFile(meta(id, ".json"), j.set("marked", m).dump());
}

std::string Library::mapOf(const std::string& id, int n) {
    std::lock_guard<std::mutex> lock(m_);
    const Json j = info(id), kept = j.isObject() ? j.get("marked").get("kept") : Json();
    for (size_t i = 0; i < kept.size(); ++i) if ((int)kept.at(i).asNumber() == n && exists(mapFile(meta(id, ""), n))) return mapFile(meta(id, ""), n);
    return "";
}

bool Library::useMap(const std::string& id, int n) {
    const std::string from = mapOf(id, n);
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id);
    std::string data;
    if (from.empty() || !j.isObject() || !readFile(from, data) || !writeFile(meta(id, ".map.png"), data)) return false;
    Json m = j.get("marked");
    return writeFile(meta(id, ".json"), j.set("marked", m.set("use", n).set("done", false)).dump());   // the pieces it has followed another one
}

std::string Library::part(const std::string& id, int n) {
    if (!has(id)) return "";
    const std::string f = meta(id, ".parts") + "/" + (n < 0 ? "assembled" : n == 0 ? "pins" : n == 100 ? "test" : two(n)) + ".stl";
    return exists(f) ? f : "";
}

bool Library::partsZip(const std::string& id, std::string& zip) {
    std::lock_guard<std::mutex> lock(m_);
    const Json j = info(id), parts = j.get("parts"), list = parts.get("parts"), pins = parts.get("pins");
    if (!list.size()) return false;
    const std::string name = slug(j.get("title").asString()), dir = meta(id, ".parts") + "/";
    Zip z;
    std::string s, how = j.get("title").asString() + "\r\n\r\nPrint every file as it lies. The pieces are numbered in the order they go together.\r\n\r\n";
    for (size_t i = 0; i < list.size(); ++i) {
        const Json p = list.at(i), joints = p.get("joints");
        const int n = (int)p.get("n").asNumber();
        if (!readFile(dir + two(n) + ".stl", s)) return false;
        z.add(name + "-" + two(n) + ".stl", s);
        how += two(n) + "  " + num(p.get("size").at(0).asNumber()) + " x " + num(p.get("size").at(1).asNumber()) + " x " + num(p.get("size").at(2).asNumber()) + " mm";
        for (size_t k = 0; k < joints.size(); ++k)
            how += ", " + num(joints.at(k).get("pins").asNumber()) + (joints.at(k).get("grown").asNumber() > 0 ? " built-in pin" : " loose pin") + (joints.at(k).get("pins").asNumber() > 1 ? "s" : "") + " of " + num(joints.at(k).get("width").asNumber()) + " x " + num(joints.at(k).get("long").asNumber()) + " mm into " + two((int)joints.at(k).get("to").asNumber());
        how += std::string(p.get("glue").asBool() ? ", glue it on" : "") + "\r\n";
    }
    if (pins.size() && readFile(dir + "pins.stl", s)) {
        z.add(name + "-pins.stl", s);
        how += "\r\nPins (one more of each size than needed):\r\n";
        for (size_t k = 0; k < pins.size(); ++k) how += "    " + num(pins.at(k).get("need").asNumber()) + " of " + num(pins.at(k).get("width").asNumber()) + " x " + num(pins.at(k).get("long").asNumber()) + " mm\r\n";
        how += "\r\nPaint first, without paint in the holes. Push a pin into one piece until it clicks, then the other piece onto it.\r\n";
    }
    how += "\r\nBuilt-in pins are part of a piece: push it on until it clicks.\r\n";
    if (readFile(dir + "test.stl", s)) {
        z.add("Print this first - snap test.stl", s);
        how += "\r\nPrint the snap test first. Its five holes, marked with 1 to 5 dots, leave 0.05, 0.10, 0.15, 0.20 and 0.28 mm of room.\r\nTake the tightest one the pin clicks into and holds; if it is not " + num(parts.get("fit").asNumber()) + " mm, cut the model again with that \"Room in the joints\".\r\n";
    }
    z.add("How it goes together.txt", how);
    zip = z.done();
    return true;
}

bool Library::shape(const std::string& id, const Json& j, const Values& changes, Values& v, Mesh& m, std::string& err) {
    // An STL that was added has no shape beside it: the file as it came is kept, and every change starts from that.
    const std::string came = exists(meta(id, ".came.stl")) ? meta(id, ".came.stl") : dir() + "/" + id + ".stl";
    const bool added = !exists(meta(id, ".glb"));
    v = settings_.all();
    if (added) {
        if (!loadStl(came, m, err)) return false;
        neutral(v, m);
    }
    const std::vector<Json::Member>& old = j.get("params").members();
    for (size_t i = 0; i < old.size(); ++i) v[old[i].first] = old[i].second.asString();
    for (Values::const_iterator i = changes.begin(); i != changes.end(); ++i) {
        const inix::Param* p = schema().find(i->first);
        std::string ok;
        if (!p || !startsWith(i->first, "print.")) { err = "Only print settings can change here."; return false; }
        if (!p->check(i->second, ok, err)) return false;
        v[i->first] = ok;
    }
    return (added || loadGlb(meta(id, ".glb"), m, err)) && place(m, v, err);
}

bool Library::resize(const std::string& id, const Values& changes, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id);
    if (!j.isObject()) { err = "That model is not here any more."; return false; }
    const std::string stl = dir() + "/" + id + ".stl";
    std::string data;
    Mesh m;
    Values v;
    if (!shape(id, j, changes, v, m, err)) return false;
    const bool added = !exists(meta(id, ".glb"));
    if (added && !exists(meta(id, ".came.stl")) && (!readFile(stl, data) || !writeFile(meta(id, ".came.stl"), data))) { err = "The file could not be saved."; return false; }
    if (!writeStl(stl, m, text(v, "print.format") == "ascii")) { err = "The STL could not be written."; return false; }
    j.set("upright", picture(id, m, v));
    removeTree(meta(id, ".parts"));   // cut at the old size
    std::remove(meta(id, ".map.png").c_str());   // and marked on the old shape
    dropMaps(meta(id, ""), j.get("marked"));
    j.set("params", added ? printed(j.get("params"), v) : printValues(v)).set("stats", statsJson(measure(m))).set("parts", Json()).set("parts_error", "").set("marked", Json());
    return writeFile(meta(id, ".json"), j.dump());
}

std::string Library::copy(const std::string& id, const Values& changes, const std::string& title, std::string& err) {
    std::lock_guard<std::mutex> lock(m_);
    Json j = info(id);
    if (!j.isObject()) { err = "That model is not here any more."; return ""; }
    Mesh m;
    Values v;
    if (!shape(id, j, changes, v, m, err)) return "";
    const std::string name = title.empty() ? j.get("title").asString() : title, to = freeName(name);
    std::string data;
    err = "The new model could not be saved in " + dir() + ".";
    // All of it is in the shape now, so nothing is applied to it a second time.
    const std::string format = text(v, "print.format");
    neutral(v, m);
    v["print.format"] = format;
    const char* ext[] = {".src.png", ".src.jpg"};
    for (int i = 0; i < 2; ++i) if (exists(meta(id, ext[i])) && readFile(meta(id, ext[i]), data)) writeFile(meta(to, ext[i]), data);
    writeThumbnail(meta(to, ".png"), m, NULL, 320);
    Json n = Json::object();
    const std::vector<Json::Member>& all = j.members();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].first == "by" || all[i].first == "views" || all[i].first == "weights" || all[i].first == "seconds") n.set(all[i].first, all[i].second);
    v["parts.cut"] = "off";
    n.set("title", name).set("from", j.get("title").asString()).set("created", (long long)std::time(NULL)).set("params", printed(j.get("params"), v)).set("stats", statsJson(measure(m)));
    if (!writeFile(meta(to, ".json"), n.dump()) || !writeStl(dir() + "/" + to + ".stl", m, format == "ascii")) return "";
    err.clear();
    return to;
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
    dropMaps(meta(id, ""), info(id).get("marked"));
    const char* ext[] = {".json", ".png", ".glb", ".color.glb", ".tex.png", ".src.png", ".src.jpg", ".came.stl", ".parts", ".map.png"};
    for (size_t i = 0; i < sizeof ext / sizeof ext[0]; ++i) std::rename(meta(id, ext[i]).c_str(), (trash + "/" + id + ext[i]).c_str());
    return true;
}

}  // namespace mk
