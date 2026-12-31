// SPDX-License-Identifier: MIT
#include "Web.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

#include "Assets.h"
#include "Memory.h"
#include "Util.h"
#include "Weights.h"

using inix::Request;
using inix::Response;

namespace mk {

namespace {
const char* const kSides[] = {"front", "right", "back", "left"};

Response done(const Json& j = Json::object()) { return Response::json(j); }
bool same(const std::string& a, const std::string& b) {   // time does not tell how much matched
    unsigned d = (unsigned)(a.size() ^ b.size());
    for (size_t i = 0; i < a.size(); ++i) d |= (unsigned)((unsigned char)a[i] ^ (unsigned char)(b.empty() ? 0 : b[i % b.size()]));
    return d == 0;
}
// "Some name.stl" as a download, whatever letters it has (RFC 6266).
std::string attachment(const std::string& name, const std::string& ext) {
    std::string e;
    const std::string n = name + ext;
    for (size_t i = 0; i < n.size(); ++i) {
        char b[4];
        if (std::isalnum((unsigned char)n[i]) || n[i] == '.' || n[i] == '-' || n[i] == '_') e += n[i];
        else { std::snprintf(b, sizeof b, "%%%02X", (unsigned char)n[i]); e += b; }
    }
    return "attachment; filename=\"" + slug(name) + ext + "\"; filename*=UTF-8''" + e;
}
// Splits /api/models/ID/kind after the prefix.
void tail(const std::string& path, const std::string& prefix, std::string& id, std::string& kind) {
    std::string t = path.size() > prefix.size() ? path.substr(prefix.size() + 1) : "";
    const size_t s = t.rfind('/');
    id = t.substr(0, s);
    kind = s == std::string::npos ? "" : t.substr(s + 1);
}
}  // namespace

std::vector<std::string> engineFaults(const Values& v) {
    std::vector<std::string> f;
    if (access(text(v, "engine.program").c_str(), X_OK) != 0) f.push_back("The engine is not built. On the server, run: make engine");
    else if (access(text(v, "engine.finisher").c_str(), X_OK) != 0) f.push_back("The finishing program is not built. On the server, run: make engine");
    const std::string dir = text(v, "engine.models") + "/";
    std::vector<std::string> need;
    need.push_back("dinov3"); need.push_back("ss_flow"); need.push_back("ss_dec"); need.push_back("shape_flow_512"); need.push_back("shape_dec");
    std::string missing;
    for (size_t i = 0; i < need.size(); ++i) if (!exists(dir + need[i] + ".gguf")) missing += (missing.empty() ? "" : ", ") + need[i] + ".gguf";
    if (!missing.empty()) f.push_back("Weights are missing: " + missing + ". On the server, run: make models (or see the AI model page)");
    return f;
}

Web::Web(Settings& s, Queue& q, Library& l, Draw& d) : settings_(s), queue_(q), library_(l), draw_(d), editor_(s, "/api/settings") {
    editor_.browse(true);   // the path settings are "local", so only the server itself can list folders
    editor_.lock([this](const inix::Param& p, const Request& r) -> std::string {
        if (p.hasTag("local") && !r.local()) return "Change this on the server itself, or in " + settings_.path() + ".";
        return admin(r) ? "" : "Enter the settings password to change this.";
    });
}

size_t Web::bodyLimit(Settings& s, const Request& r) {
    if (r.path == "/api/jobs" || r.path == "/api/pictures") return (size_t)s.integer("server.upload_mb") * 4 * (1u << 20) + (1u << 16);
    if (r.path == "/api/models") return 300u << 20;
    return 1u << 20;
}

bool Web::admin(const Request& r) const {
    const std::string p = settings_.get("access.password");
    return p.empty() || same(r.header("x-password"), p);
}

Response Web::info(const Request& r) const {
    const Values v = settings_.all();
    Json j = Json::object(), f = Json::array(), view = Json::object();
    const std::vector<std::string> faults = engineFaults(v);
    for (size_t i = 0; i < faults.size(); ++i) f.push(faults[i]);
    for (Values::const_iterator i = v.begin(); i != v.end(); ++i) if (startsWith(i->first, "view.")) view.set(i->first.substr(5), i->second);
    const std::string dir = text(v, "engine.models") + "/";
    j.set("name", "MeshKiln").set("version", MESHKILN_VERSION).set("faults", f).set("view", view);
    j.set("high_detail", exists(dir + "shape_flow_1024.gguf"));
    // The pieces of a model kit, as a list to start from, and the colours a list may use.
    Json paints = Json::array(), pieces = Json::object();
    for (size_t i = 0; i < sizeof kPaints / sizeof kPaints[0]; ++i) { Json c = Json::object(); paints.push(c.set("name", kPaints[i][0]).set("show", kPaints[i][1])); }
    j.set("pieces", pieces.set("normal", usualPieces(false)).set("many", usualPieces(true)).set("paints", paints));
    j.set("color", exists(dir + "tex_flow_512.gguf") && exists(dir + "tex_dec.gguf"));
    // For each other AI model, what keeps it from working, by detail and color.
    const char* const details[] = {"512", "1024", "1536"};
    const char* const others[] = {"direct3d", "pixal3d"};
    Json blocked = Json::object();
    for (int m = 0; m < 2; ++m) {
        Json f = Json::object();
        for (int i = 0; i < 6; ++i) {
            const std::string say = modelFault(text(v, "engine.models"), others[m], details[i / 2], i % 2 != 0, 1);
            if (!say.empty()) f.set(std::string(details[i / 2]) + (i % 2 ? "-color" : ""), say);
        }
        blocked.set(others[m], f);
    }
    j.set("model_faults", blocked);
    // Look-alike from several pictures: the engine can, and the files for Detail 512 are here.
    j.set("look_sides", lookSides(v) && modelFault(text(v, "engine.models"), "pixal3d", "512", false, 2, true).empty());
    j.set("splitter", access(text(v, "parts.program").c_str(), X_OK) == 0);
    j.set("neural_background", exists(dir + "birefnet.gguf"));
    j.set("password", !text(v, "access.password").empty()).set("admin", admin(r)).set("anyone_deletes", on(v, "access.anyone_deletes"));
    j.set("upload_mb", integer(v, "server.upload_mb")).set("free_gb", (double)(freeBytes(text(v, "folders.converted")) >> 20) / 1024);
    return done(j);
}

Response Web::jobs(const Request& r) {
    const std::string owner = cleanText(r.header("x-browser"), 64);
    std::string id, kind, err;
    tail(r.path, "/api/jobs", id, kind);
    if (id.empty() && r.method == "GET") return done(queue_.list(owner).set("pictures", draw_.line(owner)).set("ai", online(settings_.all(), engineFaults(settings_.all()).empty())));
    if (id.empty() && r.method == "POST") {
        std::vector<inix::Part> parts;
        if (!r.parts(parts)) return Response::error(400, "Send the request as a form with a picture called front.");
        Values v;
        std::vector<Picture> pics;
        std::string name, by, statue, model;
        // An approved statue is on the server already: it is named instead of sent, and takes the place of the front.
        for (size_t i = 0; i < parts.size(); ++i) if (parts[i].name == "statue") statue = parts[i].data;
        if (!statue.empty()) {
            Picture p;
            p.side = "front"; p.ext = "png";
            const std::string f = draw_.statue(statue, owner, name);
            if (f.empty() || !readFile(f, p.data)) return Response::error(404, "That statue is not here any more, or it is not ready.");
            pics.push_back(p);
            // One of several views is cut into them. The front gives the pose, the others the surface: drawn views never agree
            // to the last finger, and a pose taken from all of them gets limbs twice.
            const std::vector<Picture> all = draw_.views(statue, owner, err);
            if (!err.empty()) return Response::error(500, err);
            // Look-alike takes them all as they are, where its files for several pictures are here; else the front alone.
            std::string ask[3] = {"shape.model", "shape.resolution", "texture.enabled"};
            for (int k = 0; k < 3; ++k) {
                const std::string key = ask[k];
                ask[k] = settings_.get(key);
                for (size_t i = 0; i < parts.size(); ++i) if (parts[i].name == key) ask[k] = parts[i].data;
            }
            model = ask[0];
            std::string turned;
            bool based = false, painted = false;
            draw_.how(statue, turned, based, painted);
            if (all.size() > 1 && model == "trellis") { pics = all; v["image.stages"] = "shape,tex"; }
            else if (all.size() > 1 && model == "pixal3d" && modelFault(settings_.get("engine.models"), model, ask[1], painted && ask[2] == "on", all.size(), lookSides(settings_.all())).empty()) pics = all;
            else if (all.size() > 1) pics.assign(1, all[0]);
        }
        const size_t limit = (size_t)settings_.integer("server.upload_mb") << 20;
        const bool whole = pics.size() > 1;   // the statue brought all its sides
        for (size_t k = 0; k < 4 && !whole; ++k) for (size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].name != kSides[k] || parts[i].data.empty()) continue;
            if (!pics.empty() && pics.back().side == kSides[k]) return Response::error(400, std::string("There are two pictures of the ") + kSides[k] + ".");
            Picture p;
            int w = 0, h = 0;
            p.side = kSides[k];
            p.data = parts[i].data;
            if (p.data.size() > limit) return Response::error(413, "The " + p.side + " picture is larger than " + num((double)(limit >> 20)) + " MB.");
            if (!pictureInfo(p.data, p.ext, w, h)) return Response::error(415, "The " + p.side + " picture is not a PNG or JPEG.");
            if (w < 64 || h < 64) return Response::error(422, "The " + p.side + " picture is too small. Use at least 64 by 64, better 512 or more.");
            if ((double)w * h > 64e6) return Response::error(422, "The " + p.side + " picture has more than 64 million pixels. Make it smaller.");
            pics.push_back(p);
            if (k == 0 && name.empty()) { name = parts[i].file; name = name.substr(0, name.rfind('.')); }
        }
        // What the person sent, when the model is made from something else: a statue of it, or views cut from it.
        Picture sent;
        if (!statue.empty()) {
            const std::string f = draw_.start(statue, owner);
            if (!f.empty() && readFile(f, sent.data)) sent.ext = f.substr(f.rfind('.') + 1);
        }
        for (size_t i = 0; i < parts.size(); ++i) if (parts[i].name == "original" && !parts[i].data.empty()) {
            int w = 0, h = 0;
            sent.data = parts[i].data;
            if (sent.data.size() > limit || !pictureInfo(sent.data, sent.ext, w, h)) return Response::error(415, "The original picture is too large, or not a PNG or JPEG.");
        }
        if (pics.empty() || pics[0].side != "front") return Response::error(422, "Add a picture of the front first.");
        for (size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].name == "name" && !cleanText(parts[i].data, 80).empty()) name = parts[i].data;
            else if (parts[i].name == "by") by = parts[i].data;
            else if (parts[i].name.find('.') != std::string::npos) v[parts[i].name] = parts[i].data;
        }
        v["image.statue"] = statue.empty() ? "off" : "on";   // kept with the model: what was done, not what was meant
        std::string turned = "off";
        bool based = false, painted = false;
        if (!statue.empty()) draw_.how(statue, turned, based, painted);
        v["image.turn"] = turned;
        v["image.base"] = based ? "on" : "off";
        if (!statue.empty() && !painted) v["texture.enabled"] = "off";   // grey clay has no colors to find; a painted statue has
        name = cleanText(name, 80);
        const std::vector<std::string> faults = engineFaults(settings_.all());
        if (!faults.empty()) return Response::error(503, faults[0]);
        const std::string dir = settings_.get("engine.models") + "/";
        const bool trellis = (v.count("shape.model") ? v["shape.model"] : settings_.get("shape.model")) == "trellis";
        if (v.count("shape.resolution") && v["shape.resolution"] != "512" && trellis && !exists(dir + "shape_flow_1024.gguf"))
            return Response::error(503, "Detail above 512 needs shape_flow_1024.gguf. On the server, run: make models");
        if (v.count("texture.enabled") && v["texture.enabled"] == "on" && !exists(dir + "tex_dec.gguf"))
            return Response::error(503, "Color needs tex_dec.gguf and tex_flow_512.gguf. On the server, run: make models");
        if ((v.count("parts.cut") ? v["parts.cut"] : settings_.get("parts.cut")) != "off" && access(settings_.get("parts.program").c_str(), X_OK) != 0)
            return Response::error(503, "Cutting into pieces needs its program. On the server, run: make splitter");
        const char* const about[] = {"shape.model", "shape.resolution", "texture.enabled"};
        std::string will[3];   // what this request asks for, or the server's default
        for (int i = 0; i < 3; ++i) will[i] = v.count(about[i]) ? v[about[i]] : settings_.get(about[i]);
        const std::string wrong = modelFault(settings_.get("engine.models"), will[0], will[1], will[2] == "on", pics.size(), lookSides(settings_.all()));
        if (!wrong.empty()) return Response::error(wrong.find(".gguf") != std::string::npos ? 503 : 422, wrong);
        if (!sent.ext.empty()) { sent.side = "original"; pics.push_back(sent); }
        id = queue_.add(name.empty() ? "Model" : name, cleanText(by, 40), owner, v, pics, err);
        if (id.empty()) return Response::error(422, err);
        if (!statue.empty()) draw_.approved(statue);
        Json j = Json::object();
        return Response::json(j.set("id", id), 202);
    }
    if (r.method == "DELETE" && kind.empty()) return queue_.cancel(id, owner, !settings_.get("access.password").empty() ? admin(r) : r.local(), err, r.query.count("forget") > 0) ? done() : Response::error(403, err);
    if (r.method == "POST" && kind == "first") {
        if (!(settings_.get("access.password").empty() ? r.local() : admin(r))) return Response::error(403, "Only the person running the server can move requests ahead.");
        return queue_.toFront(id, err) ? done() : Response::error(404, err);
    }
    if (r.method == "GET" && kind.empty()) {
        const Json j = queue_.one(id, owner);
        return j.isObject() ? done(j) : Response::error(404, "That request is not here any more.");
    }
    if (r.method == "GET" && kind == "picture") {
        Response a;
        a.file = queue_.picture(id, owner, !settings_.get("access.password").empty() ? admin(r) : r.local());
        if (a.file.empty()) return Response::error(404, "That picture is not here any more.");
        a.type = inix::mimeOf(a.file);
        return a;
    }
    if (r.method == "GET" && kind == "log") {
        Response a;
        return queue_.log(id, a.body) ? a : Response::error(404, "There is no log for that request.");
    }
    return Response::error(404, "There is nothing here.");
}

Response Web::pictures(const Request& r) {
    const std::string owner = cleanText(r.header("x-browser"), 64);
    std::string id, kind, err;
    tail(r.path, "/api/pictures", id, kind);
    if (id.empty() && r.method == "GET") return done(draw_.list(owner));
    if (id == "model" && kind.empty() && r.method == "POST") {
        Json in;
        if (!admin(r)) return Response::error(403, "Enter the settings password first, on the Settings page.");
        if (!Json::parse(r.body, in) || !in.isObject()) return Response::error(400, "Expected a JSON object.");
        return draw_.use(in.get("use").asString(), in.get("precision").asString(), err) ? done(draw_.list(owner)) : Response::error(422, err);
    }
    if (id.empty() && r.method == "POST") {
        std::vector<inix::Part> parts;
        if (!r.parts(parts)) return Response::error(400, "Send the request as a form with the words as prompt.");
        std::vector<Picture> from;
        std::string prompt, shape, name, sides;
        int cols = 0;
        bool statue = false, base = false, color = false;
        std::string turn = "off";
        double wide = 0;
        long long seed = 0;
        const size_t limit = (size_t)settings_.integer("server.upload_mb") << 20;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].name == "prompt") prompt = parts[i].data;
            else if (parts[i].name == "shape") shape = parts[i].data;
            else if (parts[i].name == "name") name = parts[i].data;
            else if (parts[i].name == "statue") statue = parts[i].data == "on";
            else if (parts[i].name == "turn") turn = parts[i].data;
            else if (parts[i].name == "base") base = parts[i].data == "on";
            else if (parts[i].name == "color") color = parts[i].data == "on";
            else if (parts[i].name == "sides") sides = parts[i].data;
            else if (parts[i].name == "cols") cols = std::atoi(parts[i].data.c_str());
            else if (parts[i].name == "seed") seed = std::atoll(parts[i].data.c_str());
            else if ((parts[i].name == "picture" || parts[i].name == "original") && !parts[i].data.empty()) {
                Picture p;
                int w = 0, h = 0;
                p.data = parts[i].data;
                if (p.data.size() > limit) return Response::error(413, "A picture is larger than " + num((double)(limit >> 20)) + " MB.");
                if (!pictureInfo(p.data, p.ext, w, h)) return Response::error(415, "A picture to start from is not a PNG or JPEG.");
                if (w < 64 || h < 64 || (double)w * h > 64e6) return Response::error(422, "A picture to start from is too small or too large. Use 64 by 64 up to 64 million pixels.");
                if (parts[i].name == "original") p.side = "original";
                else wide = (double)w / h;
                from.push_back(p);
            }
        }
        if (shape.empty()) shape = !statue || wide < 0.85 ? "portrait" : wide > 1.18 ? "landscape" : "square";   // a statue is as wide as its picture
        if (seed < 0 || seed > 2147483647LL) return Response::error(422, "The seed is a number from 0 to 2147483647.");
        id = draw_.add(prompt, owner, shape, seed, from, err, statue, name, sides, cols, turn, base, color);
        Json j = Json::object();
        return id.empty() ? Response::error(422, err) : Response::json(j.set("id", id), 202);
    }
    if (r.method == "POST" && kind == "again") {
        Json in, j = Json::object();
        if (!r.body.empty() && (!Json::parse(r.body, in) || !in.isObject())) return Response::error(400, "Expected a JSON object.");
        const std::string next = draw_.again(id, owner, in.get("prompt").asString(), err);
        return next.empty() ? Response::error(422, err) : Response::json(j.set("id", next), 202);
    }
    if (r.method == "GET" && kind == "from") {
        Response a;
        a.file = draw_.start(id, owner);
        if (a.file.empty()) return Response::error(404, "That picture is not here any more.");
        a.type = inix::mimeOf(a.file);
        return a;
    }
    if (r.method == "GET" && kind == "png") {
        Response a;
        a.file = draw_.file(id);
        if (a.file.empty()) return Response::error(404, "That picture is not here any more.");
        a.type = "image/png";
        a.headers["Cache-Control"] = "private, max-age=31536000, immutable";
        return a;
    }
    if (r.method == "DELETE" && kind.empty()) return draw_.remove(id, owner, err, r.query.count("forget") > 0) ? done() : Response::error(404, err);
    return Response::error(404, "There is nothing here.");
}

Response Web::models(const Request& r) {
    std::string id, kind, err;
    tail(r.path, "/api/models", id, kind);
    const bool may = settings_.on("access.anyone_deletes") || (settings_.get("access.password").empty() ? r.local() : admin(r));
    if (id.empty() && r.method == "GET") {
        const int page = std::atoi(r.param("page", "1").c_str()), per = std::atoi(r.param("per", "24").c_str());
        return done(library_.list(cleanText(r.param("q"), 100), r.param("filter"), r.param("sort"), (size_t)std::max(1, page), (size_t)std::min(200, std::max(1, per))));
    }
    if (id.empty() && r.method == "POST") {
        id = library_.import(cleanText(r.param("name", "Model"), 80), r.body, err);
        Json j = Json::object();
        return id.empty() ? Response::error(422, err) : Response::json(j.set("id", id), 201);
    }
    const Json info = library_.info(id);
    if (!info.isObject()) return Response::error(404, "That model is not here any more.");
    const std::string title = info.get("title").asString();
    if (r.method == "GET" && kind.empty()) return done(info);
    if (r.method == "GET" && (kind == "stl" || kind == "glb" || kind == "thumb" || kind == "source" || kind == "map")) {
        Response a;
        a.file = kind == "map" && r.query.count("n") ? library_.mapOf(id, std::atoi(r.param("n").c_str())) : library_.file(id, kind);
        if (a.file.empty()) return Response::error(404, "This model has no such file.");
        a.type = inix::mimeOf(a.file);
        if (r.query.count("download")) a.headers["Content-Disposition"] = attachment(title, a.file.substr(a.file.rfind('.')));
        if (r.query.count("v")) a.headers["Cache-Control"] = "private, max-age=31536000, immutable";   // v changes with the file
        return a;
    }
    if (r.method == "GET" && kind == "obj") {
        Mesh m;
        if (!loadStl(library_.file(id, "stl"), m, err)) return Response::error(500, err);
        Response a;
        a.type = "model/obj";
        a.body = objText(m);
        a.headers["Content-Disposition"] = attachment(title, ".obj");
        return a;
    }
    if (r.method == "GET" && (kind == "part" || kind == "assembled")) {   // part?n=3, n=0 for the pins
        Response a;
        const int n = kind == "part" ? std::max(0, std::atoi(r.param("n", "0").c_str())) : -1;
        a.file = library_.part(id, n);
        if (a.file.empty()) return Response::error(404, "This model has no such piece.");
        a.type = inix::mimeOf(a.file);
        if (r.query.count("download")) a.headers["Content-Disposition"] = attachment(title + (n == 100 ? std::string(" snap test") : n ? " " + num(n) : std::string(" pins")), ".stl");
        if (r.query.count("v")) a.headers["Cache-Control"] = "private, max-age=31536000, immutable";
        return a;
    }
    if (r.method == "GET" && kind == "parts") {
        Response a;
        if (!library_.partsZip(id, a.body)) return Response::error(404, "This model is not cut into pieces.");
        a.type = "application/zip";
        a.headers["Content-Disposition"] = attachment(title + " pieces", ".zip");
        return a;
    }
    if (r.method == "POST" && kind == "map") {   // which of the kept paintings the cut follows
        Json in;
        if (!Json::parse(r.body, in) || !in.isObject()) return Response::error(400, "Expected a JSON object.");
        if (!library_.useMap(id, (int)in.get("use").asNumber())) return Response::error(404, "That painting is not kept any more.");
        return done(library_.info(id));
    }
    if (r.method == "POST" && kind == "cut") {   // a request in the queue, like a new model
        Json in;
        if (!Json::parse(r.body, in) || !in.isObject()) return Response::error(400, "Expected a JSON object.");
        Values v, size;
        for (size_t i = 0; i < in.members().size(); ++i) {
            if (in.members()[i].first == "print.size") { size["print.size"] = in.members()[i].second.asText(); continue; }
            if (!startsWith(in.members()[i].first, "parts.")) return Response::error(422, "Only the settings of the pieces and print.size can be given here.");
            v[in.members()[i].first] = in.members()[i].second.asText();
        }
        if (!v.count("parts.cut") || v["parts.cut"] == "off") v["parts.cut"] = "normal";
        if (access(settings_.get("parts.program").c_str(), X_OK) != 0) return Response::error(503, "Cutting into pieces needs its program. On the server, run: make splitter");
        if (!size.empty()) {   // first, so that the pins have their size at the size it is printed
            if (!may) return Response::error(403, "Changing finished models is turned off on this server.");
            if (!library_.resize(id, size, err)) return Response::error(422, err);
        }
        const std::string job = queue_.add(title, "", cleanText(r.header("x-browser"), 64), v, std::vector<Picture>(), err, id);
        Json j = Json::object();
        return job.empty() ? Response::error(422, err) : Response::json(j.set("id", job), 202);
    }
    if (r.method == "POST" && kind == "copy") {   // adds a model and changes none, so it is for everyone, like adding an STL
        Json in;
        if (!Json::parse(r.body, in) || !in.isObject()) return Response::error(400, "Expected a JSON object.");
        Values v;
        std::string name;
        for (size_t i = 0; i < in.members().size(); ++i) if (in.members()[i].first == "title") name = cleanText(in.members()[i].second.asString(), 80); else v[in.members()[i].first] = in.members()[i].second.asText();
        const std::string fresh = library_.copy(id, v, name, err);
        return fresh.empty() ? Response::error(422, err) : Response::json(library_.info(fresh), 201);
    }
    if (!may) return Response::error(403, "Changing finished models is turned off on this server.");
    if (r.method == "DELETE" && kind.empty()) return library_.remove(id, err) ? done() : Response::error(500, err);
    if (r.method == "POST" && (kind == "rename" || kind == "print")) {
        Json in;
        if (!Json::parse(r.body, in) || !in.isObject()) return Response::error(400, "Expected a JSON object.");
        if (kind == "rename") return library_.rename(id, cleanText(in.get("title").asString(), 80), err) ? done(library_.info(id)) : Response::error(422, err);
        Values v;
        for (size_t i = 0; i < in.members().size(); ++i) v[in.members()[i].first] = in.members()[i].second.asText();
        if (!library_.resize(id, v, err)) return Response::error(422, err);
        Json now = library_.info(id);
        if (info.get("parts").isObject()) {   // the pins have their size in mm, so the pieces are cut anew
            Values c;
            const std::vector<Json::Member>& old = info.get("params").members();
            for (size_t i = 0; i < old.size(); ++i) if (startsWith(old[i].first, "parts.")) c[old[i].first] = old[i].second.asString();
            now.set("cutting", queue_.add(title, "", cleanText(r.header("x-browser"), 64), c, std::vector<Picture>(), err, id));
        }
        return done(now);
    }
    return Response::error(404, "There is nothing here.");
}

Response Web::answer(const Request& r) {
    if (r.method == "GET" || r.method == "HEAD") {
        if (r.path == "/") return Response::asset(asset_index_html, asset_index_html_size, "text/html; charset=utf-8");
        if (r.path == "/app.js") return Response::asset(asset_app_js, asset_app_js_size, inix::mimeOf(r.path));
        if (r.path == "/views.js") return Response::asset(asset_views_js, asset_views_js_size, inix::mimeOf(r.path));
        if (r.path == "/viewer.js") return Response::asset(asset_viewer_js, asset_viewer_js_size, inix::mimeOf(r.path));
        if (r.path == "/style.css") return Response::asset(asset_style_css, asset_style_css_size, inix::mimeOf(r.path));
        if (r.path == "/icon.svg") return Response::asset(asset_icon_svg, asset_icon_svg_size, inix::mimeOf(r.path));
        if (r.path == "/inix-editor.js") return inix::Editor::script();
        if (r.path == "/inix-editor.css") return inix::Editor::style();
        if (r.path == "/api/info") return info(r);
        if (r.path == "/api/weights") return done(weights(settings_.all()));
        if (r.path == "/api/memory") {   // who holds the memory now, and what the work of all that may run at once would take
            Json m = memory();
            const Values v = settings_.all();
            const Json shapes = queue_.plan();
            Json room = draw_.room();
            room.set("jobs", shapes.get("asked")).set("peaks", shapes.get("peaks")).set("rams", shapes.get("rams")).set("measured", shapes.get("measured"));
            // Beside the models, Linux, this server and the picture program's own memory take about 4 GB (spec.md, E66).
            room.set("ram", ramTotal()).set("shared", chipShares()).set("rest", 4.0 * 1073741824.0);   // as kRest in Queue.cpp
            room.set("maker", text(v, "shape.model")).set("grid", text(v, "shape.resolution")).set("color", on(v, "texture.enabled"));
            m.set("plan", Json::object().set("pictures", draw_.plan()).set("shapes", shapes)).set("room", room);
            return done(m);
        }
    }
    // Choosing among the types that are here is for everyone who may change settings. The folder
    // itself stays "local": nobody can point the server anywhere else this way.
    if (r.path == "/api/weights" && r.method == "POST") {
        Json in;
        if (!admin(r)) return Response::error(403, "Enter the settings password first, on the Settings page.");
        if (!Json::parse(r.body, in) || !in.isObject()) return Response::error(400, "Expected a JSON object.");
        const std::string folder = weightsFolder(settings_.all(), in.get("use").asString());
        if (folder.empty()) return Response::error(422, "That type is not on this server yet. Download it first.");
        std::vector<inix::Problem> p;
        Values v;
        v["engine.models"] = folder;
        if (!settings_.change(v, p)) return Response::error(500, p.empty() ? "The setting could not be saved." : p[0].message);
        return done(weights(settings_.all()));
    }
    if (editor_.owns(r)) return editor_.answer(r);
    if (r.path == "/api/jobs" || startsWith(r.path, "/api/jobs/")) return jobs(r);
    if (r.path == "/api/models" || startsWith(r.path, "/api/models/")) return models(r);
    if (r.path == "/api/pictures" || startsWith(r.path, "/api/pictures/")) return pictures(r);
    return Response::error(404, "There is nothing here.");
}

}  // namespace mk
