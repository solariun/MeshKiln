// The queue and the HTTP API against a stand-in engine. SPDX-License-Identifier: MIT
#include "Check.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <functional>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include "Draw.h"
#include "Memory.h"
#include "Stb.h"
#include "Util.h"
#include "Web.h"
using namespace mk;

static bool waitFor(const std::function<bool()>& f, int ms = 8000) {
    for (int i = 0; i < ms / 20; ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
    return false;
}
static std::string cube() {   // a unit cube as a GLB
    const float p[24] = {0,0,0, 1,0,0, 0,1,0, 1,1,0, 0,0,1, 1,0,1, 0,1,1, 1,1,1};
    const unsigned t[36] = {0,2,1, 1,2,3, 4,5,6, 5,7,6, 0,1,4, 1,5,4, 2,6,3, 3,6,7, 0,4,2, 2,4,6, 1,3,5, 3,7,5};
    std::string js = "{\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":8},{\"bufferView\":1,\"componentType\":5125,\"count\":36}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":96},{\"buffer\":0,\"byteOffset\":96,\"byteLength\":144}]}";
    while (js.size() % 4) js += ' ';
    const unsigned jl = (unsigned)js.size(), bl = 240, total = 28 + jl + bl;
    std::string g("glTF\2\0\0\0", 8);
    return g.append((const char*)&total, 4).append((const char*)&jl, 4).append("JSON").append(js).append((const char*)&bl, 4).append("BIN\0", 4).append((const char*)p, 96).append((const char*)t, 144);
}

struct Client {
    Web& web; std::string browser, password; bool far;
    inix::Response ask(const std::string& method, const std::string& path, const std::string& body = "", const std::string& type = "") {
        inix::Request r;
        r.method = method; r.body = body; r.peer = far ? "192.168.1.9" : "127.0.0.1";
        const size_t q = path.find('?');
        r.path = path.substr(0, q);
        if (q != std::string::npos) { const std::string s = path.substr(q + 1); r.query[s.substr(0, s.find('='))] = s.find('=') == std::string::npos ? "" : s.substr(s.find('=') + 1); }
        r.headers["x-browser"] = browser; r.headers["x-password"] = password; r.headers["content-type"] = type;
        return web.answer(r);
    }
    Json get(const std::string& path) { Json j; Json::parse(ask("GET", path).body, j); return j; }
    inix::Response send(const std::string& name, const std::string& pic, const std::string& extra = "", const std::string& value = "", const std::string& side = "") {
        std::string b = "--B\r\nContent-Disposition: form-data; name=\"front\"; filename=\"f.png\"\r\n\r\n" + pic + "\r\n--B\r\nContent-Disposition: form-data; name=\"name\"\r\n\r\n" + name;
        if (!side.empty()) b += "\r\n--B\r\nContent-Disposition: form-data; name=\"" + side + "\"; filename=\"s.png\"\r\n\r\n" + pic;
        if (!extra.empty()) b += "\r\n--B\r\nContent-Disposition: form-data; name=\"" + extra + "\"\r\n\r\n" + value;
        return ask("POST", "/api/jobs", b + "\r\n--B--\r\n", "multipart/form-data; boundary=B");
    }
};
static std::string idOf(const inix::Response& r) { Json j; Json::parse(r.body, j); return j.get("id").asString(); }

// sd-server's side of its socket: every request drawn at its third question.
struct Sitter {
    int fd, slow; std::atomic<bool> over; std::atomic<int> asked, polled, reads; std::string last, png; std::thread t;   // reads: answers that say it still reads what was sent
    Sitter(const std::string& path, const std::string& pic, int polls = 3) : slow(polls), over(false), asked(0), polled(0), reads(0), png(base64(pic)) {
        struct sockaddr_un a; std::memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; std::strcpy(a.sun_path, path.c_str());
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (bind(fd, (struct sockaddr*)&a, sizeof a) != 0 || listen(fd, 8) != 0) std::printf("  no socket\n");
        t = std::thread([this]() {
            while (!over) {
                const int c = accept(fd, NULL, NULL);
                if (c < 0) break;
                std::string s; char b[65536]; size_t want = std::string::npos;
                while (want == std::string::npos || s.size() < want) {
                    const ssize_t n = recv(c, b, sizeof b, 0);
                    if (n <= 0) break;
                    s.append(b, (size_t)n);
                    const size_t e = s.find("\r\n\r\n"), l = s.find("Content-Length: ");
                    if (e != std::string::npos && l != std::string::npos) want = e + 4 + (size_t)std::atoi(s.c_str() + l + 16);
                }
                std::string r = "{\"status\":\"configured\"}";
                if (s.compare(0, 4, "POST") == 0) { ++asked; polled = 0; last = s; r = "{\"id\":\"job_1\",\"status\":\"queued\"}"; }
                else if (s.find("/jobs/") != std::string::npos) r = ++polled <= reads ? "{\"status\":\"generating\",\"progress\":{\"stage\":\"conditioning\",\"completed\":0,\"total\":1}}" : polled - reads < slow ? "{\"status\":\"generating\",\"progress\":{\"stage\":\"sampling\",\"completed\":4,\"total\":8}}" : "{\"status\":\"completed\",\"result\":{\"images\":[{\"b64_json\":\"" + png + "\"}]}}";
                r = "HTTP/1.1 200 OK\r\nContent-Length: " + num((double)r.size()) + "\r\n\r\n" + r;
                send(c, r.data(), r.size(), 0);
                close(c);
            }
        });
    }
    ~Sitter() { over = true; shutdown(fd, SHUT_RDWR); close(fd); t.join(); }
};

int main() {
    char tmp[] = "/tmp/meshkiln-test-XXXXXX";
    if (!mkdtemp(tmp)) return 1;
    const std::string d = tmp, engine = "tests/fake-engine.sh";
    writeFile(d + "/cube.glb", cube());
    setenv("MESHKILN_FAKE_GLB", (d + "/cube.glb").c_str(), 1);
    setenv("MESHKILN_FAKE_SLEEP", "0.05", 1);
    setenv("MESHKILN_CHIP_GB", "0", 1);   // not this machine's graphics chip: unknown, so the settings alone count
    makeDirs(d + "/models");
    const char* w[] = {"birefnet", "dinov3", "ss_flow", "ss_dec", "shape_flow_512", "shape_dec", "tex_flow_512", "tex_dec"};
    for (int i = 0; i < 8; ++i) writeFile(d + "/models/" + w[i] + ".gguf", "x");
    Mesh pm; std::string err, pic;
    loadGlb(d + "/cube.glb", pm, err);
    writeThumbnail(d + "/p.png", pm, NULL, 128);
    readFile(d + "/p.png", pic);

    setenv("MESHKILN_FAKE_PNG", (d + "/p.png").c_str(), 1);
    {   // what the stand-in draws for another side of a statue: not the front
        std::vector<unsigned char> side(128 * 128 * 4, 255);
        for (int y = 30; y < 110; ++y) for (int x = 70; x < 120; ++x) side[4 * (y * 128 + x)] = side[4 * (y * 128 + x) + 1] = side[4 * (y * 128 + x) + 2] = 90;
        pictureWritePng((d + "/side.png").c_str(), 128, 128, side.data());
        setenv("MESHKILN_FAKE_SIDE", (d + "/side.png").c_str(), 1);
    }

    const std::vector<std::string> mistakes = schema().selfCheck();
    for (size_t i = 0; i < mistakes.size(); ++i) std::printf("  %s\n", mistakes[i].c_str());
    CHECK(mistakes.empty());
    Settings s(schema(), d + "/m.ini");
    std::vector<inix::Problem> p;
    CHECK(s.load(p) && p.empty());
    const Values set = {{"engine.program", engine}, {"engine.finisher", engine}, {"engine.models", d + "/models"},
                        {"folders.converted", d + "/CONVERTED"}, {"folders.work", d + "/work"}, {"engine.priority", "0"}, {"queue.paused", "on"}, {"parts.program", engine}, {"draw.server", d + "/none"}};
    CHECK(s.change(set, p));
    {
        Library l(s);
        CHECK(l.prepare());
        Queue q(s, l);
        const std::string fell = d + "/work/pictures/20200101-000000-0123456789abcdef";   // the server died twice while drawing it
        makeDirs(fell);
        writeFile(fell + "/picture.json", "{\"prompt\":\"x\",\"owner\":\"unlucky\",\"model\":\"qwen\",\"state\":\"running\",\"fell\":1,\"from\":[]}");
        Draw draw(s, q);
        Web web(s, q, l, draw);
        s.onChange([&](const std::vector<std::string>&) { q.wake(); });
        q.start();
        Client ann = {web, "ann", "", true}, bob = {web, "bob", "", true}, host = {web, "", "", false};
        CHECK(ann.get("/api/info").get("faults").size() == 0);
        // Refusals first.
        CHECK(ann.send("x", "not a picture").status == 415 && ann.send("x", "").status == 422);
        CHECK(ann.send("x", pic, "shape.steps", "900").status == 422 && ann.send("x", pic, "engine.program", "/bin/sh").status == 422);
        CHECK(ann.send("x", pic, "shape.resolution", "1024").status == 503);
        // Fair turns: Ann sends three, then Bob one; Bob is second.
        const std::string a1 = idOf(ann.send("Ann one", pic)), a2 = idOf(ann.send("Ann two", pic)), a3 = idOf(ann.send("Ann three", pic)), b1 = idOf(bob.send("Bob one", pic, "", "", "back"));
        Json j = ann.get("/api/jobs");
        CHECK(j.get("waiting").size() == 4 && j.get("waiting").at(0).get("id").asString() == a1 && j.get("waiting").at(1).get("id").asString() == b1);
        CHECK(j.get("waiting").at(0).get("mine").asBool() && !j.get("waiting").at(1).get("mine").asBool() && j.get("waiting").at(1).get("position").asNumber() == 2);
        CHECK(ann.ask("GET", "/api/jobs").body.find("\"bob\"") == std::string::npos);   // nobody's key is shown
        CHECK(bob.ask("DELETE", "/api/jobs/" + a2).status == 403 && ann.ask("DELETE", "/api/jobs/" + a2).status == 200);
        CHECK(bob.ask("POST", "/api/jobs/" + b1 + "/first").status == 403 && host.ask("POST", "/api/jobs/" + b1 + "/first").status == 200);
        CHECK(ann.get("/api/jobs").get("waiting").at(0).get("id").asString() == b1);
        CHECK(s.change({{"queue.max_per_person", "2"}}, p) && ann.send("too many", pic).status == 422);
        s.change({{"queue.paused", "off"}}, p);
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() > 0; }));
        CHECK(waitFor([&]() { const Json r = ann.get("/api/jobs").get("running").at(0); return r.get("progress").asNumber() > 0.1 && r.get("progress").asNumber() < 0.6 && r.get("stage").asString() == "Finding the rough form"; }));
        CHECK(waitFor([&]() { const Json q2 = ann.get("/api/jobs"); return q2.get("waiting").size() == 0 && q2.get("running").size() == 0; }));
        const Json m = ann.get("/api/models");
        CHECK(m.get("total").asNumber() == 3 && exists(d + "/CONVERTED/Bob-one.stl"));
        std::string log;
        CHECK(q.log(b1, log) && log.find("back.png.cut.png:back") != std::string::npos && log.find("--no-texture") != std::string::npos && log.find("--faces 200000") != std::string::npos);
        const Json one = ann.get("/api/models/Bob-one");
        CHECK(one.get("stats").get("watertight").asBool() && std::abs(one.get("stats").get("size").at(2).asNumber() - 100) < 0.01 && one.get("params").get("shape.seed").asString() != "0");
        CHECK(ann.send("later", pic).status == 202 && waitFor([&]() { return ann.get("/api/jobs").get("running").at(0).get("left").asNumber(-1) >= 0; }));   // learned from the runs before
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() == 0; }));

        // The colored path: the solid STL and the colored copy are two files.
        setenv("MESHKILN_FAKE_TEX", (d + "/tex.png").c_str(), 1);
        writeFile(d + "/tex.png", pic);
        ann.send("tinted", pic, "texture.enabled", "on");
        CHECK(waitFor([&]() { return ann.get("/api/models/tinted").get("color").asBool(); }) && exists(d + "/CONVERTED/.meshkiln/tinted.color.glb") && exists(d + "/CONVERTED/.meshkiln/tinted.glb"));
        CHECK(ann.get("/api/models?filter=color").get("total").asNumber() == 1 && ann.ask("GET", "/api/models/tinted/thumb").status == 200 && ann.ask("DELETE", "/api/models/tinted").status == 200 && !exists(d + "/CONVERTED/.meshkiln/tinted.color.glb"));

        // Another AI model: refused in words until its files are here, then run with its own output file and its own times.
        CHECK(ann.send("d", pic, "shape.model", "direct3d").status == 503 && ann.send("d", pic, "shape.model", "direct3d").body.find("dinov3_vithplus.gguf") != std::string::npos && ann.send("d", pic, "shape.model", "nonsense").status == 422);
        CHECK(!ann.get("/api/info").get("model_faults").get("direct3d").get("512").asString().empty());
        const char* extra[] = {"dinov3_vithplus", "d3dv3_512", "pixal3d_ss_flow", "pixal3d_shape_flow_512", "pixal3d_naf"};
        for (int i = 0; i < 5; ++i) writeFile(d + "/models/" + extra[i] + ".gguf", "x");
        CHECK(ann.send("d", pic, "shape.model", "direct3d", "back").status == 422);   // the front picture only
        const std::string d3 = idOf(ann.send("finer", pic, "shape.model", "direct3d"));
        CHECK(waitFor([&]() { const Json r = ann.get("/api/jobs").get("running"); return r.size() > 0 && r.at(0).get("stage").asString() == "Working out the surface anew" && r.at(0).get("progress").asNumber() > 0.6; }));
        CHECK(waitFor([&]() { return ann.get("/api/models/finer").isObject() && ann.get("/api/jobs").get("running").size() == 0; }));
        CHECK(q.log(d3, log) && log.find("--model direct3d") != std::string::npos && log.find("raw.glb " ) != std::string::npos);
        std::string learned;   // under a second here, so only that it has a place of its own
        CHECK(readFile(d + "/work/times.json", learned) && learned.find("\"512-direct3d\"") != std::string::npos);
        CHECK(ann.get("/api/info").get("model_faults").get("direct3d").get("512").asString().empty() && !ann.get("/api/info").get("model_faults").get("direct3d").get("1024").asString().empty());
        const std::string look = idOf(ann.send("near", pic, "shape.model", "pixal3d"));   // Look-alike is told the picture's lens
        CHECK(!look.empty() && waitFor([&]() { return ann.get("/api/jobs/" + look).get("state").asString() == "done"; }));
        CHECK(q.log(look, log) && log.find("--model pixal3d") != std::string::npos && log.find("--fov 20 ") != std::string::npos);
        CHECK(q.log(d3, log) && log.find("--fov") == std::string::npos);                   // and only Look-alike
        CHECK(ann.send("d", pic, "shape.fov", "9").status == 422 && ann.send("d", pic, "shape.fov", "91").status == 422);
        s.change({{"shape.model", "pixal3d"}}, p);   // as the server's default
        CHECK(ann.send("d", pic, "texture.enabled", "on").status == 422 && ann.send("d", pic, "shape.resolution", "1024").status == 503);
        CHECK(ann.send("d", pic, "mesh.faces", "99999").status == 422 && ann.send("d", pic, "mesh.faces", "2000001").status == 422);   // triangles: 100,000 to 2,000,000
        s.change({{"shape.model", "trellis"}}, p);
        CHECK(ann.get("/api/weights").get("extras").size() == 3 && !ann.get("/api/weights").get("extras").at(0).get("ready").asBool());
        {   // Look-alike from several pictures: only by an engine built for it, which has the folder meshkiln-views beside it, and with its files
            CHECK(ann.send("d", pic, "shape.model", "pixal3d", "back").status == 422 && !ann.get("/api/info").get("look_sides").asBool());
            char here[4096];
            const std::string built = d + "/engine/trellis-cli";
            CHECK(makeDirs(d + "/engine/meshkiln-views") && getcwd(here, sizeof here) && symlink((std::string(here) + "/" + engine).c_str(), built.c_str()) == 0);
            CHECK(s.change({{"engine.program", built}}, p));
            const inix::Response no = ann.send("d", pic, "shape.model", "pixal3d", "back");
            CHECK(no.status == 503 && no.body.find("pixal3d_mv_ss_flow.gguf for several pictures") != std::string::npos && !ann.get("/api/info").get("look_sides").asBool());
            writeFile(d + "/models/pixal3d_mv_ss_flow.gguf", "x"); writeFile(d + "/models/pixal3d_mv_shape_flow_512.gguf", "x");
            CHECK(ann.get("/api/info").get("look_sides").asBool() && ann.send("d", pic, "shape.model", "direct3d", "back").status == 422);   // Sharpest still takes the front only
            const std::string both = idOf(ann.send("around", pic, "shape.model", "pixal3d", "back"));
            CHECK(!both.empty() && ann.get("/api/jobs/" + both).get("views").asNumber() == 2);
            CHECK(waitFor([&]() { return ann.get("/api/jobs/" + both).get("state").asString() == "done"; }));
            CHECK(q.log(both, log) && log.find("--model pixal3d") != std::string::npos && log.find(":back") != std::string::npos && log.find("--fov 20 ") != std::string::npos);
            CHECK(readFile(d + "/work/times.json", learned) && learned.find("\"512-pixal3d-2v\"") != std::string::npos);
            CHECK(ann.send("d", pic, "shape.model", "pixal3d", "back").status == 202);   // (its times are under a second here, too short to check an estimate)
            CHECK(waitFor([&]() { const Json j = ann.get("/api/jobs"); return j.get("running").size() == 0 && j.get("waiting").size() == 0; }) && ann.ask("DELETE", "/api/models/d").status == 200);
            CHECK(s.change({{"engine.program", engine}}, p) && ann.send("d", pic, "shape.model", "pixal3d", "back").status == 422);
        }

        // Failures reach the person in words.
        idOf(ann.send("oom", pic, "shape.seed", "13"));
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("recent").at(0).get("state").asString() == "failed"; }) && ann.get("/api/jobs").get("recent").at(0).get("error").asString().find("out of memory") != std::string::npos);
        ann.send("crash", pic, "shape.seed", "14");
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("recent").at(0).get("error").asString().find("crashed") != std::string::npos; }));
        // Cancel while running: stops at once, engine and all.
        setenv("MESHKILN_FAKE_SLEEP", "5", 1);
        const std::string slow = idOf(ann.send("slow", pic));
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").at(0).get("id").asString() == slow; }));
        CHECK(bob.ask("DELETE", "/api/jobs/" + slow).status == 403 && ann.ask("DELETE", "/api/jobs/" + slow).status == 200);
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("recent").at(0).get("state").asString() == "cancelled"; }, 3000));

        // Two at the same time: both run, the third waits, one ends without the other, and lowering stops nobody.
        setenv("MESHKILN_FAKE_SLEEP", "0.1", 1);
        CHECK(s.change({{"queue.max_per_person", "9"}, {"queue.concurrent", "2"}}, p) && !s.change({{"queue.concurrent", "9"}}, p) && !s.change({{"queue.concurrent", "0"}}, p));
        p.clear();
        const std::string t1 = idOf(ann.send("pair one", pic)), t2 = idOf(ann.send("pair two", pic)), t3 = idOf(ann.send("pair three", pic));
        CHECK(waitFor([&]() { const Json x = ann.get("/api/jobs"); return x.get("running").size() == 2 && x.get("waiting").size() == 1; }));
        j = ann.get("/api/jobs");
        CHECK(j.get("concurrent").asNumber() == 2 && j.get("waiting").at(0).get("id").asString() == t3 && j.get("waiting").at(0).get("starts_in").asNumber(-1) >= 0);
        CHECK(ann.ask("DELETE", "/api/jobs/" + t1).status == 200);
        CHECK(waitFor([&]() { const Json x = ann.get("/api/jobs"); return x.get("running").size() == 2 && x.get("waiting").size() == 0; }));   // t3 took the place
        CHECK(s.change({{"queue.concurrent", "1"}}, p) && ann.get("/api/jobs").get("running").size() == 2);
        const std::string t4 = idOf(ann.send("pair four", pic));
        size_t most = 0; bool early = false;
        CHECK(waitFor([&]() {
            const Json x = ann.get("/api/jobs");
            size_t chip = 0;   // one that is only being finished has left the chip, and may be a third beside two
            for (size_t i = 0; i < x.get("running").size(); ++i) if (!x.get("running").at(i).get("tail").asBool()) ++chip;
            most = std::max(most, chip);
            for (size_t i = 0; i < x.get("running").size(); ++i) if (x.get("running").at(i).get("id").asString() == t4 && chip > 1) early = true;
            return x.get("running").size() == 0 && x.get("waiting").size() == 0;
        }) && most <= 2 && !early);
        CHECK(ann.get("/api/models/pair-two").isObject() && ann.get("/api/models/pair-two").get("stats").isObject() && ann.ask("GET", "/api/models/pair-one").status == 404 && ann.ask("GET", "/api/models/pair-three/stl").status == 200 && ann.ask("GET", "/api/models/pair-four/stl").status == 200);
        std::string times;
        CHECK(readFile(d + "/work/times.json", times) && times.find("\"512@2\"") != std::string::npos);

        // Finishing is the processor's work: the next model starts on the chip meanwhile, and the chip still has one at a time.
        setenv("MESHKILN_FAKE_FINISH", "1", 1);
        for (int turn = 0; turn < 2; ++turn) {
            ann.send(turn ? "tail three" : "tail one", pic); ann.send(turn ? "tail four" : "tail two", pic);
            bool both = false, crowded = false, named = false;
            CHECK(waitFor([&]() {
                const Json x = ann.get("/api/jobs"), run = x.get("running");
                size_t chip = 0;
                for (size_t i = 0; i < run.size(); ++i) if (!run.at(i).get("tail").asBool()) ++chip; else if (run.at(i).get("stage").asString() == "Closing gaps") named = true;
                if (run.size() == 2) both = true;
                if (chip > 1) crowded = true;
                return run.size() == 0 && x.get("waiting").size() == 0;
            }, 15000) && both == (turn == 0) && named == (turn == 0) && !crowded);
            CHECK(s.change({{"queue.overlap", turn ? "on" : "off"}}, p));   // off: one is done completely before the next
        }
        unsetenv("MESHKILN_FAKE_FINISH");

        // The rough form gets steps of its own when they are fewer than the detail's; 0, or no fewer, leaves the engine as it was.
        {
            const std::string r1 = idOf(ann.send("rough one", pic)), r2 = idOf(ann.send("rough two", pic, "shape.rough_steps", "0")), r3 = idOf(ann.send("rough three", pic, "shape.steps", "5"));
            CHECK(waitFor([&]() { const Json x = ann.get("/api/jobs"); return x.get("running").size() == 0 && x.get("waiting").size() == 0; }, 15000));
            std::string l1, l2, l3;
            CHECK(readFile(d + "/work/jobs/" + r1 + "/log.txt", l1) && l1.find("rough: 6\n") != std::string::npos && l1.find("[7/7]") != std::string::npos);
            CHECK(readFile(d + "/work/jobs/" + r2 + "/log.txt", l2) && l2.find("rough: \n") != std::string::npos && readFile(d + "/work/jobs/" + r3 + "/log.txt", l3) && l3.find("rough: \n") != std::string::npos);
            // All four views take turns; fewer do not, and neither do four when it is turned off.
            struct Four {
                static std::string body(const std::string& name, const std::string& pic, int sides, bool turns) {
                    const char* const side[] = {"front", "left", "back", "right"};
                    std::string b = "--B\r\nContent-Disposition: form-data; name=\"name\"\r\n\r\n" + name;
                    for (int i = 0; i < sides; ++i) b += std::string("\r\n--B\r\nContent-Disposition: form-data; name=\"") + side[i] + "\"; filename=\"s.png\"\r\n\r\n" + pic;
                    if (!turns) b += "\r\n--B\r\nContent-Disposition: form-data; name=\"image.turns\"\r\n\r\noff";
                    return b + "\r\n--B--\r\n";
                }
            };
            const std::string form = "multipart/form-data; boundary=B";
            const std::string f4 = idOf(ann.ask("POST", "/api/jobs", Four::body("four turns", pic, 4, true), form)), f3 = idOf(ann.ask("POST", "/api/jobs", Four::body("three views", pic, 3, true), form));
            const std::string f0 = idOf(ann.ask("POST", "/api/jobs", Four::body("four each", pic, 4, false), form));
            CHECK(!f4.empty() && !f3.empty() && !f0.empty() && waitFor([&]() { const Json x = ann.get("/api/jobs"); return x.get("running").size() == 0 && x.get("waiting").size() == 0; }, 15000));
            CHECK(readFile(d + "/work/jobs/" + f4 + "/log.txt", l1) && l1.find("turns: 1\n") != std::string::npos && l1.find("rough: 6\n") != std::string::npos);
            CHECK(readFile(d + "/work/jobs/" + f3 + "/log.txt", l2) && l2.find("turns: \n") != std::string::npos && readFile(d + "/work/jobs/" + f0 + "/log.txt", l3) && l3.find("turns: \n") != std::string::npos);
        }

        // Where the AI model's files come from, and which are here.
        j = ann.get("/api/weights");
        CHECK(j.get("types").size() == 3 && j.get("files").size() == 10 && j.get("installed").asString() == "other");
        CHECK(j.get("files").at(0).get("links").get("q8").asString() == "https://huggingface.co/ilintar/trellis2-gguf/resolve/main/q8/dinov3.gguf?download=true" && j.get("files").at(5).get("have").asString().empty());
        // One click changes the type, only to one that is complete, and only with the right to.
        const char* names[] = {"dinov3", "ss_flow", "ss_dec", "shape_flow_512", "shape_dec"};
        const off_t sizes[] = {606773440, 2586488480LL, 147379392, 2586636032LL, 948745344};
        const std::string before = s.get("engine.models"), beside = d + "/models-f16";
        makeDirs(beside);
        for (int i = 0; i < 5; ++i) { writeFile(beside + "/" + names[i] + ".gguf", ""); CHECK(truncate((beside + "/" + names[i] + ".gguf").c_str(), i == 4 ? 5 : sizes[i]) == 0); }
        CHECK(ann.ask("POST", "/api/weights", "{\"use\":\"f16\"}").status == 422 && ann.ask("POST", "/api/weights", "{\"use\":\"../x\"}").status == 422);
        CHECK(truncate((beside + "/shape_dec.gguf").c_str(), sizes[4]) == 0 && ann.get("/api/weights").get("types").at(2).get("ready").asBool());
        s.change({{"access.password", "a long password"}}, p);
        CHECK(ann.ask("POST", "/api/weights", "{\"use\":\"f16\"}").status == 403);
        s.change({{"access.password", ""}}, p);
        CHECK(ann.ask("POST", "/api/weights", "{\"use\":\"f16\"}").status == 200 && s.get("engine.models") == beside && ann.get("/api/weights").get("types").at(2).get("used").asBool());
        j = ann.get("/api/jobs").get("ai");
        CHECK(j.get("online").asBool() && j.get("id").asString() == "f16" && j.get("types").size() == 0);   // in use, though not all ten files are here
        CHECK(!idOf(ann.send("typed", pic)).empty());   // a model says which type it was made with
        CHECK(waitFor([&]() { return ann.get("/api/models/typed").has("stats") && ann.get("/api/jobs").get("running").size() == 0; }));
        CHECK(ann.get("/api/models/typed").get("weights").asString() == "f16" && ann.ask("DELETE", "/api/models/typed").status == 200);
        s.change({{"engine.models", before}}, p);

        // The library.
        CHECK(ann.ask("POST", "/api/models/Bob-one/print", "{\"print.size\":\"50\",\"print.base\":\"round\"}").status == 200);
        CHECK(std::abs(ann.get("/api/models/Bob-one").get("stats").get("size").at(2).asNumber() - 51.5) < 1.1);
        CHECK(ann.ask("POST", "/api/models/Bob-one/print", "{\"shape.steps\":\"5\"}").status == 422 && ann.ask("POST", "/api/models/Bob-one/print", "{\"print.size\":\"-5\"}").status == 422);
        CHECK(ann.ask("POST", "/api/models/Bob-one/rename", "{\"title\":\"Caf\xC3\xA9\"}").status == 200 && ann.get("/api/models?q=caf").get("total").asNumber() == 1);
        CHECK(ann.ask("GET", "/api/models/Bob-one/stl?download").headers["Content-Disposition"].find("Caf%C3%A9.stl") != std::string::npos);
        CHECK(ann.ask("GET", "/api/models/Bob-one/obj").body.find("\nf ") != std::string::npos && ann.ask("GET", "/api/models/Bob-one/glb").status == 200);
        CHECK(ann.ask("GET", "/api/models/../m/stl").status == 404 && ann.ask("GET", "/api/models/.meshkiln/stl").status == 404 && ann.ask("GET", "/api/jobs/../../m.ini/log").status == 404);
        std::string stl;
        readFile(d + "/CONVERTED/Ann-one.stl", stl);
        CHECK(ann.ask("POST", "/api/models?name=mine", stl).status == 201 && ann.ask("POST", "/api/models?name=bad", "zzz").status == 422);
        writeFile(d + "/CONVERTED/dropped.stl", stl);   // copied in by hand
        CHECK(ann.ask("GET", "/api/models/dropped/thumb").status == 200 && ann.get("/api/models/dropped").get("stats").get("watertight").asBool());
        CHECK(symlink((d + "/m.ini").c_str(), (d + "/CONVERTED/link.stl").c_str()) == 0 && ann.ask("GET", "/api/models/link/stl").status == 404);
        const size_t trashed = listDir(d + "/CONVERTED/.trash").size();
        CHECK(ann.ask("DELETE", "/api/models/dropped").status == 200 && !exists(d + "/CONVERTED/dropped.stl") && listDir(d + "/CONVERTED/.trash").size() > trashed);
        s.change({{"access.anyone_deletes", "off"}}, p);
        // Smoother, sharper or another size stays open to everyone as a new model; writing the model itself again does not.
        CHECK(ann.ask("POST", "/api/models/mine/print", "{\"print.sharp\":\"-20\"}").status == 403 && ann.ask("POST", "/api/models/mine/copy", "{\"title\":\"Mine smooth\",\"print.sharp\":\"-20\"}").status == 201);
        CHECK(ann.ask("DELETE", "/api/models/mine").status == 403 && host.ask("DELETE", "/api/models/mine").status == 200);

        // Who may change settings.
        const std::string prog = "{\"changes\":{\"engine.program\":{\"to\":\"/bin/sh\"}}}", theme = "{\"changes\":{\"view.theme\":{\"to\":\"light\"}}}";
        CHECK(ann.ask("PUT", "/api/settings", prog).status == 403 && s.get("engine.program") == engine);
        CHECK(ann.ask("PUT", "/api/settings", theme).status == 200);
        s.change({{"access.password", "clay-pot"}}, p);
        CHECK(ann.ask("PUT", "/api/settings", theme).status == 403 && host.ask("PUT", "/api/settings", theme).status == 403 && ann.ask("GET", "/api/settings").body.find("clay-pot") == std::string::npos);
        ann.password = "clay-pot";
        CHECK(ann.ask("PUT", "/api/settings", theme).status == 200 && ann.ask("PUT", "/api/settings", prog).status == 403);
        ann.password = "clay-pox";
        CHECK(ann.ask("PUT", "/api/settings", theme).status == 403);

        // Stop in the middle: the request must be there again after a restart.
        // Pictures from words. Nothing is offered before the files are here.
        s.change({{"draw.program", engine}, {"draw.models", d + "/draw"}, {"queue.max_per_person", "5"}, {"access.password", ""}}, p);
        makeDirs(d + "/draw");
        const auto draws = [&](Client& c, const std::string& words, const std::string& from, const std::string& shape) {
            std::string b = "--B\r\nContent-Disposition: form-data; name=\"prompt\"\r\n\r\n" + words + "\r\n--B\r\nContent-Disposition: form-data; name=\"shape\"\r\n\r\n" + shape;
            if (!from.empty()) b += "\r\n--B\r\nContent-Disposition: form-data; name=\"picture\"; filename=\"a.png\"\r\n\r\n" + from;
            return c.ask("POST", "/api/pictures", b + "\r\n--B--\r\n", "multipart/form-data; boundary=B");
        };
        CHECK(!ann.get("/api/pictures").get("state").get("online").asBool() && draws(ann, "a dragon", "", "portrait").status == 422);
        CHECK(ann.ask("POST", "/api/pictures/model", "{\"use\":\"flux2\"}").status == 422);
        const char* paints[] = {"qwen-image-2.1-turbo-Q8_0.gguf", "qwen_image_2.1-Q8_0.gguf", "Qwen3VL-8B-Instruct-Q4_K_M.gguf", "mmproj-Qwen3VL-8B-Instruct-F16.gguf", "qwen_image_2.1_vae_bf16.safetensors", "flux-2-klein-4b-Q8_0.gguf", "Qwen3-4B-Q8_0.gguf", "flux2-vae.safetensors"};
        for (int i = 0; i < 8; ++i) writeFile(d + "/draw/" + paints[i], "x");
        draw.start();
        {
            const Json u = draw.list("unlucky").get("items");
            CHECK(u.size() == 1 && u.at(0).get("state").asString() == "failed" && u.at(0).get("error").asString().find("twice") != std::string::npos);
        }
        Json art = ann.get("/api/pictures");
        CHECK(art.get("state").get("online").asBool() && art.get("model").asString() == "turbo" && art.get("models").size() == 4);
        CHECK(draws(ann, "", "", "portrait").status == 422 && draws(ann, "x", "not a picture", "portrait").status == 415 && draws(ann, "x", "", "round").status == 422);
        const std::string drawn = idOf(draws(ann, "a \"dragon\"; $(rm -r x)", pic, "portrait"));
        CHECK(!drawn.empty() && waitFor([&]() { const Json i = ann.get("/api/pictures").get("items").at(0); return i.get("state").asString() == "running" && i.get("stage").asString() == "Drawing"; }));
        CHECK(ann.send("behind the picture", pic).status == 202);   // a model waits while a picture is drawn
        CHECK(ann.get("/api/jobs").get("running").size() == 0 && ann.get("/api/jobs").get("waiting").size() == 1);
        CHECK(waitFor([&]() { return ann.get("/api/pictures").get("items").at(0).get("state").asString() == "done"; }));
        CHECK(readFile(d + "/work/pictures/" + drawn + "/log.txt", log) && log.find("-p a \"dragon\"; $(rm -r x) -W 832 -H 1216 --steps 8 --cfg-scale 1.0") != std::string::npos && log.find("--sigmas qwen-image-2.1-turbo") != std::string::npos && log.find("-r " + d + "/work/pictures/" + drawn + "/from1.png") != std::string::npos);
        CHECK(ann.ask("GET", "/api/pictures/" + drawn + "/png").status == 200 && ann.ask("GET", "/api/pictures/..%2f/png").status == 404);
        CHECK(bob.get("/api/pictures").get("items").size() == 0 && bob.ask("DELETE", "/api/pictures/" + drawn).status == 404);   // words are private
        {   // Full precision: asked for by name it must be here; once it is, its files draw; a model without such files stays as it is.
            const auto model = [&](const std::string& id) { const Json l = ann.get("/api/pictures").get("models"); for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").asString() == id) return l.at(i); return Json::object(); };
            const auto state = [&](const std::string& id) { const Json l = ann.get("/api/pictures").get("items"); for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").asString() == id) return l.at(i).get("state").asString(); return std::string("gone"); };
            CHECK(ann.ask("POST", "/api/pictures/model", "{\"use\":\"turbo\",\"precision\":\"finest\"}").status == 422 && ann.ask("POST", "/api/pictures/model", "{\"use\":\"turbo\",\"precision\":\"full\"}").status == 422 && s.get("draw.precision") == "standard");
            CHECK(!model("turbo").get("full").get("have").asBool() && !model("turbo").get("precise").asBool() && model("turbo").get("full").get("command").asString() == "sh tools/get-models.sh qwen-turbo-full models-image" && model("flux2").get("full").get("command").asString().empty());
            s.change({{"draw.precision", "full"}}, p);
            CHECK(!model("turbo").get("precise").asBool() && ann.get("/api/pictures").get("state").get("online").asBool());   // wished for, but not here: the standard files draw
            writeFile(d + "/draw/qwen-image-2.1-turbo-F16.gguf", "x"); writeFile(d + "/draw/Qwen3VL-8B-Instruct-Q8_0.gguf", "x");
            CHECK(model("turbo").get("full").get("have").asBool() && model("turbo").get("precise").asBool() && !model("qwen").get("precise").asBool() && !model("flux2").get("precise").asBool() && ann.get("/api/pictures").get("precision").asString() == "full");
            const std::string fine = idOf(draws(ann, "exactly", "", "square"));
            CHECK(waitFor([&]() { return state(fine) == "done"; }) && readFile(d + "/work/pictures/" + fine + "/log.txt", log) && log.find("--diffusion-model " + d + "/draw/qwen-image-2.1-turbo-F16.gguf --llm " + d + "/draw/Qwen3VL-8B-Instruct-Q8_0.gguf --llm_vision " + d + "/draw/mmproj-Qwen3VL-8B-Instruct-F16.gguf") != std::string::npos);
            std::remove((d + "/draw/qwen-image-2.1-turbo-F16.gguf").c_str()); std::remove((d + "/draw/Qwen3VL-8B-Instruct-Q8_0.gguf").c_str());
            s.change({{"draw.precision", "standard"}}, p);
            CHECK(ann.ask("DELETE", "/api/pictures/" + fine + "?forget").status == 200);
        }
        // A grey statue first: no words needed, shown to its owner, drawn again with a wish, and used once approved.
        const auto form = [&](Client& c, const std::string& path, const std::vector<std::pair<std::string, std::string> >& f) {
            std::string b;
            for (size_t i = 0; i < f.size(); ++i) b += "--B\r\nContent-Disposition: form-data; name=\"" + f[i].first + (f[i].first == "picture" || f[i].first == "original" ? "\"; filename=\"a.png" : "") + "\"\r\n\r\n" + f[i].second + "\r\n";
            return c.ask("POST", path, b + "--B--\r\n", "multipart/form-data; boundary=B");
        };
        const auto item = [&](const std::string& id) { const Json l = ann.get("/api/pictures").get("items"); for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").asString() == id) return l.at(i); return Json::object(); };
        CHECK(form(ann, "/api/pictures", {{"statue", "on"}}).status == 422 && form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"picture", pic}}).status == 422);
        const std::string st = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"name", "Rex"}, {"picture", pic}}));
        CHECK(item(st).get("statue").asBool() && item(st).get("name").asString() == "Rex" && item(st).get("shape").asString() == "square" && form(ann, "/api/jobs", {{"statue", st}}).status == 404);   // not drawn yet
        CHECK(waitFor([&]() { return item(st).get("state").asString() == "done"; }) && !item(st).get("used").asBool());
        CHECK(readFile(d + "/work/pictures/" + st + "/log.txt", log) && log.find("matte light grey clay sculpture") != std::string::npos && log.find("Change this") == std::string::npos);
        CHECK(ann.ask("GET", "/api/pictures/" + st + "/from").status == 200 && bob.ask("GET", "/api/pictures/" + st + "/from").status == 404 && bob.ask("POST", "/api/pictures/" + st + "/again", "{}").status == 422 && form(bob, "/api/jobs", {{"statue", st}}).status == 404);
        const std::string st2 = idOf(ann.ask("POST", "/api/pictures/" + st + "/again", "{\"prompt\":\"without the hat\"}"));
        CHECK(st2 != st && item(st).get("used").asBool() && item(st2).get("name").asString() == "Rex" && item(st2).get("seed").asNumber() != item(st).get("seed").asNumber());
        CHECK(waitFor([&]() { return item(st2).get("state").asString() == "done"; }) && readFile(d + "/work/pictures/" + st2 + "/log.txt", log) && log.find("Change this: without the hat") != std::string::npos);
        {   // asked for the back, the picture model may give the front once more: that is told apart from another side
            auto figure = [](int head, int left, int grey) {   // a head on a body, on white; 128 x 128
                std::vector<unsigned char> p(128 * 128 * 4, 255);
                for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) {
                    const bool in = (y >= 20 && y < 50 && x >= head && x < head + 30) || (y >= 50 && y < 110 && x >= left && x < left + 50);
                    if (in) { unsigned char* c = &p[4 * ((size_t)y * 128 + x)]; c[0] = (unsigned char)(grey + (x + y) % 5); c[1] = (unsigned char)grey; c[2] = (unsigned char)(grey / 2); }
                }
                return p;
            };
            const std::vector<unsigned char> front = figure(40, 30, 150), again = figure(40, 30, 156), other = figure(70, 50, 150), dark = figure(40, 30, 60);
            CHECK(pictureWritePng((d + "/v-front.png").c_str(), 128, 128, front.data()) && pictureWritePng((d + "/v-again.png").c_str(), 128, 128, again.data()) &&
                  pictureWritePng((d + "/v-other.png").c_str(), 128, 128, other.data()) && pictureWritePng((d + "/v-dark.png").c_str(), 128, 128, dark.data()));
            CHECK(sameView(d + "/v-front.png", d + "/v-again.png") && sameView(d + "/v-front.png", d + "/v-front.png"));
            CHECK(!sameView(d + "/v-front.png", d + "/v-other.png") && !sameView(d + "/v-front.png", d + "/v-dark.png") && !sameView(d + "/v-front.png", d + "/missing.png"));
            // a statue that runs out of its picture is drawn once more, a little smaller; the one that touches the edge less is kept,
            // unless the second try left most of it out
            const std::vector<unsigned char> cut = figure(98, 78, 150);   // the body ends at the right edge
            std::vector<unsigned char> lost(128 * 128 * 4, 255);          // a thin post in the middle: whole, but not the same statue
            for (int y = 20; y < 110; ++y) for (int x = 60; x < 68; ++x) lost[4 * (y * 128 + x)] = lost[4 * (y * 128 + x) + 1] = lost[4 * (y * 128 + x) + 2] = 120;
            CHECK(pictureWritePng((d + "/v-cut.png").c_str(), 128, 128, cut.data()) && pictureWritePng((d + "/v-lost.png").c_str(), 128, 128, lost.data()));
            CHECK(edgePoints(d + "/v-front.png") == 0 && edgePoints(d + "/v-lost.png") == 0 && edgePoints(d + "/v-cut.png") > 30 && edgePoints(d + "/missing.png") == 0);
            setenv("MESHKILN_FAKE_CUT", (d + "/v-cut.png").c_str(), 1);
            setenv("MESHKILN_FAKE_LOST", (d + "/v-lost.png").c_str(), 1);
            setenv("MESHKILN_FAKE_WHOLE", (d + "/v-front.png").c_str(), 1);
            const std::string once = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"prompt", "cut once"}, {"picture", pic}})), ever = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"prompt", "cut always"}, {"picture", pic}})),
                gone = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"prompt", "cut and lost"}, {"picture", pic}}));
            CHECK(waitFor([&]() { return item(once).get("state").asString() == "done" && item(ever).get("state").asString() == "done" && item(gone).get("state").asString() == "done"; }, 30000));
            CHECK(readFile(d + "/work/pictures/" + once + "/log.txt", log) && log.find("Zoom out a little.") != std::string::npos && edgePoints(d + "/work/pictures/" + once + "/out.png") <= 4);
            CHECK(edgePoints(d + "/work/pictures/" + ever + "/out.png") > 30 && !exists(d + "/work/pictures/" + ever + "/out.png.first") && !exists(d + "/work/pictures/" + once + "/out.png.first"));
            CHECK(edgePoints(d + "/work/pictures/" + gone + "/out.png") > 30 && !exists(d + "/work/pictures/" + gone + "/out.png.first") && ann.ask("DELETE", "/api/pictures/" + gone).status == 200);
            CHECK(ann.ask("DELETE", "/api/pictures/" + once).status == 200 && ann.ask("DELETE", "/api/pictures/" + ever).status == 200);
        }
        {   // a statue full of colors is the rubbish of a chip that hung: drawn once more, then given up
            std::vector<unsigned char> loud(64 * 64 * 4, 255);
            for (size_t i = 0; i < loud.size(); i += 4) loud[i] = loud[i + 1] = 0;
            CHECK(pictureWritePng((d + "/loud.png").c_str(), 64, 64, loud.data()));
            setenv("MESHKILN_FAKE_LOUD", (d + "/loud.png").c_str(), 1);
            const std::string once = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"prompt", "hang once"}, {"picture", pic}})), always = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"prompt", "hang always"}, {"picture", pic}}));
            CHECK(waitFor([&]() { return item(always).get("state").asString() == "failed"; }) && item(always).get("error").asString().find("broken twice") != std::string::npos);
            CHECK(item(once).get("state").asString() == "done" && exists(d + "/work/pictures/" + once + "/out.png.hung"));
            CHECK(ann.ask("DELETE", "/api/pictures/" + once).status == 200 && ann.ask("DELETE", "/api/pictures/" + always).status == 200);
            // a painted statue has colors of its own; rubbish fills its corners too
            const std::string loudly = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"color", "on"}, {"prompt", "hang always"}, {"picture", pic}}));
            CHECK(waitFor([&]() { return item(loudly).get("state").asString() == "failed"; }) && item(loudly).get("error").asString().find("broken twice") != std::string::npos && ann.ask("DELETE", "/api/pictures/" + loudly).status == 200);
        }
        const std::string rex = idOf(form(ann, "/api/jobs", {{"statue", st2}, {"image.statue", "off"}}));
        CHECK(!rex.empty() && item(st2).get("used").asBool() && ann.ask("DELETE", "/api/jobs/" + rex + "?forget").status == 200);
        {   // with a colored copy asked for the statue is painted, another try stays painted, and its 3D model keeps the colored copy; a grey statue has no colors to find
            std::vector<unsigned char> bust(64 * 64 * 4, 255);   // white around a red middle
            for (int y = 16; y < 64; ++y) for (int x = 16; x < 48; ++x) bust[4 * (y * 64 + x) + 1] = bust[4 * (y * 64 + x) + 2] = 0;
            CHECK(pictureWritePng((d + "/bust.png").c_str(), 64, 64, bust.data()));
            const char* const usual = getenv("MESHKILN_FAKE_PNG");
            const std::string before = usual ? usual : "";
            setenv("MESHKILN_FAKE_PNG", (d + "/bust.png").c_str(), 1);
            const std::string col = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"color", "on"}, {"name", "Tint"}, {"picture", pic}}));
            CHECK(item(col).get("color").asBool() && waitFor([&]() { return item(col).get("state").asString() == "done"; }) && readFile(d + "/work/pictures/" + col + "/log.txt", log));
            CHECK(log.find("painted sculpture") != std::string::npos && log.find("true colour") != std::string::npos && log.find("grey clay sculpture") == std::string::npos);
            const std::string col2 = idOf(ann.ask("POST", "/api/pictures/" + col + "/again", "{}"));
            CHECK(item(col2).get("color").asBool() && waitFor([&]() { return item(col2).get("state").asString() == "done"; }));
            setenv("MESHKILN_FAKE_PNG", before.c_str(), 1);
            const std::string tint = idOf(form(ann, "/api/jobs", {{"statue", col2}, {"texture.enabled", "on"}})), plain = idOf(form(ann, "/api/jobs", {{"statue", st2}, {"texture.enabled", "on"}}));
            CHECK(ann.get("/api/jobs/" + tint).get("params").get("texture.enabled").asString() == "on" && ann.get("/api/jobs/" + plain).get("params").get("texture.enabled").asString() == "off");
            CHECK(ann.ask("DELETE", "/api/jobs/" + tint + "?forget").status == 200 && ann.ask("DELETE", "/api/jobs/" + plain + "?forget").status == 200 && ann.ask("DELETE", "/api/pictures/" + col).status == 200 && ann.ask("DELETE", "/api/pictures/" + col2).status == 200);
        }
        CHECK(ann.ask("DELETE", "/api/pictures/" + st).status == 200 && ann.ask("DELETE", "/api/pictures/" + st2).status == 200);
        {   // one picture drawn from all four sides, on a base; another try keeps both, and the 3D model gets four views
            const std::string all = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"turn", "all"}, {"base", "on"}}));
            CHECK(item(all).get("turn").asString() == "all" && item(all).get("base").asBool() && item(all).get("sides").asString() == "front,right,back,left");
            CHECK(waitFor([&]() { return item(all).get("state").asString() == "done"; }) && readFile(d + "/work/pictures/" + all + "/log.txt", log));
            CHECK(log.find("to the left. What looked") != std::string::npos && log.find("low flat round base") != std::string::npos && log.find("-W 1024 -H 1024") != std::string::npos && readFile(d + "/work/pictures/times.json", times) && times.find("turbo-turn") != std::string::npos);
            {   // every side is a picture of its own; what is shown holds all four
                int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
                std::string one, sheet;
                CHECK(exists(d + "/work/pictures/" + all + "/one-back.png") && readFile(d + "/work/pictures/" + all + "/one-right.png", one) && readFile(d + "/work/pictures/" + all + "/out.png", sheet));
                CHECK(pictureSize((const unsigned char*)one.data(), (int)one.size(), w1, h1) && pictureSize((const unsigned char*)sheet.data(), (int)sheet.size(), w2, h2) && w2 == 2 * w1 && h2 == 2 * h1);
            }
            const std::string next = idOf(ann.ask("POST", "/api/pictures/" + all + "/again", "{}")), job = idOf(form(ann, "/api/jobs", {{"statue", all}, {"image.base", "off"}}));
            CHECK(item(next).get("turn").asString() == "all" && item(next).get("base").asBool() && item(next).get("sides").asString() == "front,right,back,left");
            const Json made = ann.get("/api/jobs/" + job);
            {   // only the back beside the front, and a wrong word is refused
                const std::string two = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"turn", "back"}}));
                CHECK(!two.empty() && waitFor([&]() { return item(two).get("state").asString() == "done"; }));
                CHECK(item(two).get("turn").asString() == "back" && item(two).get("sides").asString() == "front,back" && exists(d + "/work/pictures/" + two + "/one-back.png") && !exists(d + "/work/pictures/" + two + "/one-left.png"));
                CHECK(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"turn", "up"}}).status == 422 && ann.ask("DELETE", "/api/pictures/" + two).status == 200);
            }
            {   // the front once more for a back: one more try in other words and from another seed, and after two the person is told
                const std::string once = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"turn", "back"}, {"prompt", "copy once"}})), ever = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"turn", "back"}, {"prompt", "copy always"}}));
                CHECK(waitFor([&]() { return item(once).get("state").asString() == "done" && item(ever).get("state").asString() == "failed"; }, 30000));
                CHECK(readFile(d + "/work/pictures/" + once + "/log.txt", log) && log.find("Turn the sculpture around.") != std::string::npos && exists(d + "/work/pictures/" + once + "/one-back.png"));
                CHECK(item(ever).get("error").asString().find("came out as the front again, twice") != std::string::npos && item(ever).get("error").asString().find("As is") != std::string::npos);
                CHECK(ann.ask("DELETE", "/api/pictures/" + once).status == 200 && ann.ask("DELETE", "/api/pictures/" + ever).status == 200);
            }
            CHECK(made.get("views").asNumber() == 4 && made.get("params").get("image.turn").asString() == "all" && made.get("params").get("image.base").asString() == "on" && made.get("params").get("image.stages").asString() == "shape,tex");
            const std::string plain = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"base", "on"}}));
            CHECK(item(plain).get("sides").asString().empty() && waitFor([&]() { return item(plain).get("state").asString() == "done"; }) && readFile(d + "/work/pictures/" + plain + "/log.txt", log) && log.find("wider than the feet.") != std::string::npos && log.find("same camera") != std::string::npos);
            for (const std::string& x : {all, next, plain}) CHECK(ann.ask("DELETE", "/api/pictures/" + x).status == 200);
        }
        // A sheet of several views: drawn as one statue, then cut along its cells; the front gives the pose. Other models get the front.
        CHECK(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"sides", "back,front"}, {"cols", "2"}}).status == 422 && form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"sides", "front,back,back"}, {"cols", "3"}}).status == 422);
        CHECK(form(ann, "/api/pictures", {{"statue", "on"}, {"picture", pic}, {"sides", "front,back"}}).status == 422 && form(ann, "/api/pictures", {{"prompt", "a cat"}, {"picture", pic}, {"sides", "front,back"}, {"cols", "2"}}).status == 422);
        const std::string sh = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"name", "Two"}, {"picture", pic}, {"original", pic}, {"sides", "front,right,back"}, {"cols", "2"}}));
        CHECK(item(sh).get("sides").asString() == "front,right,back" && waitFor([&]() { return item(sh).get("state").asString() == "done"; }));
        CHECK(readFile(d + "/work/pictures/" + sh + "/log.txt", log) && log.find("three views of one and the same subject, from the front, from one side and from behind, in rows of two") != std::string::npos);
        const std::string many = idOf(form(ann, "/api/jobs", {{"statue", sh}, {"texture.enabled", "on"}})), alone = idOf(form(ann, "/api/jobs", {{"statue", sh}, {"shape.model", "direct3d"}}));
        const Json cutUp = ann.get("/api/jobs/" + many);
        CHECK(!cutUp.get("color").asBool());   // grey clay has no colors
        CHECK(cutUp.get("views").asNumber() == 3 && cutUp.get("params").get("image.stages").asString() == "shape,tex" && (alone.empty() || ann.get("/api/jobs/" + alone).get("views").asNumber() == 1));
        {   // Look-alike gets the front of such a statue, or every side as it is where the engine and its files are for that
            const std::string front = idOf(form(ann, "/api/jobs", {{"statue", sh}, {"shape.model", "pixal3d"}}));
            CHECK(!front.empty() && ann.get("/api/jobs/" + front).get("views").asNumber() == 1);
            CHECK(s.change({{"engine.program", d + "/engine/trellis-cli"}}, p));
            const std::string sides = idOf(form(ann, "/api/jobs", {{"statue", sh}, {"shape.model", "pixal3d"}}));
            const Json of = ann.get("/api/jobs/" + sides);
            CHECK(!sides.empty() && of.get("views").asNumber() == 3 && of.get("params").get("image.stages").asString() == "all");
            CHECK(s.change({{"engine.program", engine}}, p));
        }
        {
            std::string cell;
            int cw = 0, ch = 0, aw = 0, ah = 0;
            CHECK(readFile(d + "/work/pictures/" + sh + "/back.png", cell) && pictureSize((const unsigned char*)cell.data(), (int)cell.size(), cw, ch) && pictureSize((const unsigned char*)pic.data(), (int)pic.size(), aw, ah) && cw == aw / 2 && ch == ah / 2);
        }
        {   // what the person sent goes along: with the statue, with another try, and with the 3D model's request
            const std::string own = ann.ask("GET", "/api/pictures/" + sh + "/from").file, kept = ann.ask("GET", "/api/jobs/" + many + "/picture").file;
            CHECK(own.find("original.png") != std::string::npos && kept.find("original.png") != std::string::npos && exists(kept));
        }
        // Several views take longer, and are timed apart from one; a number of views not measured yet counts each in full.
        CHECK(waitFor([&]() { return ann.get("/api/jobs/" + many).get("state").asString() == "done"; }) && readFile(d + "/work/times.json", times) && times.find("\"512-3v\"") != std::string::npos);
        { const Json t = ann.get("/api/jobs").get("times"); CHECK(t.get("512-3v").asNumber() > 0 && std::fabs(t.get("512-color-4v").asNumber() - 4 * t.get("512-color").asNumber()) < 1e-3); }
        const std::string sh2 = idOf(ann.ask("POST", "/api/pictures/" + sh + "/again", "{}"));
        CHECK(ann.ask("GET", "/api/pictures/" + sh2 + "/from").file.find("original.png") != std::string::npos);
        {   // the line tells everybody what is being drawn, and only its owner whose it is
            const std::string lined = idOf(form(ann, "/api/pictures", {{"statue", "on"}, {"name", "Lined"}, {"picture", pic}}));
            const Json hers = ann.get("/api/jobs").get("pictures"), his = bob.get("/api/jobs").get("pictures");
            CHECK(hers.size() >= 1 && his.size() >= 1);
            const Json h = hers.at(hers.size() - 1), b = his.at(his.size() - 1);
            CHECK(h.get("mine").asBool() && h.get("name").asString() == "Lined" && h.get("statue").asBool() && !b.get("mine").asBool() && b.get("statue").asBool() && b.get("name").asString().empty() && b.get("id").asString().empty());
            ann.ask("DELETE", "/api/pictures/" + lined + "?forget");
        }
        CHECK(item(sh2).get("sides").asString() == "front,right,back");
        ann.ask("DELETE", "/api/jobs/" + many + "?forget"); if (!alone.empty()) ann.ask("DELETE", "/api/jobs/" + alone + "?forget");
        ann.ask("DELETE", "/api/pictures/" + sh2 + "?forget"); ann.ask("DELETE", "/api/pictures/" + sh);
        // One click: the other model waits for the 3D model being made, is loaded, tried, and then online.
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() == 1; }));
        CHECK(ann.ask("POST", "/api/pictures/model", "{\"use\":\"flux2\",\"precision\":\"full\"}").status == 200 && s.get("draw.model") == "flux2" && s.get("draw.precision") == "full");   // it has no such files: as it is
        art = ann.get("/api/pictures").get("state");
        CHECK(art.get("changing").asBool() && !art.get("online").asBool() && art.get("steps").at(0).get("state").asString() == "done" && art.get("steps").at(1).get("state").asString() == "now" && !art.get("steps").at(1).get("note").asString().empty());
        CHECK(waitFor([&]() { return ann.get("/api/pictures").get("state").get("steps").at(4).get("state").asString() == "now"; }));
        CHECK(ann.get("/api/jobs").get("running").size() == 0);   // never both on the chip
        CHECK(waitFor([&]() { return ann.get("/api/pictures").get("state").get("online").asBool(); }) && ann.get("/api/pictures").get("state").get("steps").at(4).get("state").asString() == "done");
        const std::string broken = idOf(draws(ann, "break it", "", "portrait"));
        CHECK(waitFor([&]() { return ann.get("/api/pictures").get("items").at(1).get("state").asString() == "failed"; }) && ann.get("/api/pictures").get("items").at(1).get("error").asString().find("out of memory") != std::string::npos);
        CHECK(ann.ask("DELETE", "/api/pictures/" + broken).status == 200 && ann.get("/api/pictures").get("items").size() == 1);
        s.change({{"draw.program", "/bin/false"}}, p);
        CHECK(ann.ask("POST", "/api/pictures/model", "{\"use\":\"qwen\"}").status == 200 && waitFor([&]() { return ann.get("/api/pictures").get("state").get("failed").asBool(); }));
        art = ann.get("/api/pictures").get("state");
        CHECK(!art.get("online").asBool() && !art.get("error").asString().empty() && art.get("steps").at(2).get("state").asString() == "failed");
        s.change({{"access.password", "secret1"}}, p);
        CHECK(ann.ask("POST", "/api/pictures/model", "{\"use\":\"flux2\"}").status == 403);
        s.change({{"access.password", ""}}, p);

        // The model that stays: started once, asked over its socket, and out of the way of a 3D model.
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() == 0; }));
        const std::string sock = d + "/work/pictures/painter.sock";
        q.clearing([&](bool all) { draw.clear(all); });
        q.beside([&]() { return draw.plan().get("kept").asNumber(); });
        s.change({{"draw.program", engine}, {"draw.server", engine}, {"draw.model", "turbo"}}, p);
        {
            std::string all(300, ' '), back;
            for (size_t i = 0; i < all.size(); ++i) all[i] = (char)(i * 7);
            CHECK(unbase64(base64(all), back) && back == all && base64("ab") == "YWI=" && !unbase64("a*b", back));
            const std::string kept = idOf(draws(ann, "a kept dragon", pic, "square"));
            // The program removes an old socket before it starts; ours takes the place of the one it would make.
            CHECK(waitFor([&]() { return ann.get("/api/pictures").get("loaded").asBool(); }));
            Sitter sit(sock, pic);
            const auto one = [&](const std::string& id) { const Json l = ann.get("/api/pictures").get("items"); for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").asString() == id) return l.at(i).get("state").asString(); return std::string("gone"); };
            CHECK(waitFor([&]() { return one(kept) == "done"; }) && sit.asked == 1 && sit.last.find("a kept dragon") != std::string::npos && sit.last.find("\"ref_images\":[\"iVBOR") != std::string::npos);
            std::string made;
            CHECK(readFile(d + "/work/pictures/" + kept + "/out.png", made) && made == pic);
            const std::string second = idOf(draws(ann, "another one", "", "square"));
            CHECK(waitFor([&]() { return one(second) == "done"; }) && sit.asked == 2 && ann.get("/api/pictures").get("loaded").asBool());
            CHECK(ann.send("needs the chip", pic).status == 202 && waitFor([&]() { return !ann.get("/api/pictures").get("loaded").asBool(); }));
            {   // with room for both, the picture model stays while a 3D model is made
                CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() == 0; }));
                s.change({{"draw.beside", "on"}}, p);
                const std::string third = idOf(draws(ann, "stays loaded", "", "square"));
                const auto says = [&](const std::string& id) { const Json l = ann.get("/api/pictures").get("items"); for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").asString() == id) return l.at(i).get("stage").asString(); return std::string("gone"); };
                CHECK(waitFor([&]() { return ann.get("/api/pictures").get("loaded").asBool() && says(third) == "Loading the model"; }));
                Sitter stay(sock, pic);
                CHECK(waitFor([&]() { return one(third) == "done"; }) && stay.asked == 1);
                const std::string job = idOf(ann.send("beside the painter", pic));
                const auto ended = [&]() { const Json r = ann.get("/api/jobs").get("recent"); for (size_t i = 0; i < r.size(); ++i) if (r.at(i).get("id").asString() == job) return r.at(i).get("state").asString() == "done"; return false; };
                CHECK(waitFor(ended) && ann.get("/api/pictures").get("loaded").asBool());
                // The model is in memory now: the page says what it does before the first step, and that is not loading.
                stay.reads = 8;
                const std::string fourth = idOf(draws(ann, "right after", "", "square"));
                CHECK(waitFor([&]() { const Json l = ann.get("/api/pictures").get("items"); for (size_t i = 0; i < l.size(); ++i) if (l.at(i).get("id").asString() == fourth) return l.at(i).get("stage").asString() == "Drawing" && l.at(i).get("progress").asNumber() < 0.15; return false; }));   // words: before the first step already
                const std::string fifth = idOf(draws(ann, "from a picture", pic, "square"));
                CHECK(waitFor([&]() { return says(fifth) == "Reading your picture"; }));
                CHECK(waitFor([&]() { return one(fourth) == "done" && one(fifth) == "done"; }) && stay.asked == 3);   // the same program answered: it never left
                s.change({{"draw.beside", "off"}}, p);
            }

            {   // Several pictures at the same time: each hand has its own copy of the model, the second started when the first is in memory.
                CHECK(ann.send("room for copies", pic).status == 202 && waitFor([&]() { const Json x = ann.get("/api/jobs"); return !ann.get("/api/pictures").get("loaded").asBool() && x.get("running").size() == 0 && x.get("waiting").size() == 0; }));
                const std::string sock2 = d + "/work/pictures/painter-2.sock", log2 = d + "/work/pictures/painter-2.txt";
                std::remove(log2.c_str());
                setenv("MESHKILN_CHIP_GB", "0", 1);   // not this machine's chip: unknown, so the setting counts
                s.change({{"draw.concurrent", "2"}}, p);
                CHECK(ann.get("/api/pictures").get("fit").asNumber() == 0 && ann.get("/api/pictures").get("together").asNumber() == 2);
                setenv("MESHKILN_CHIP_GB", "30", 1);  // a chip that holds one copy of Turbo while it draws, and 65 GB three
                CHECK(ann.get("/api/pictures").get("fit").asNumber() == 1 && ann.get("/api/pictures").get("together").asNumber() == 1);
                setenv("MESHKILN_CHIP_GB", "65", 1);
                CHECK(ann.get("/api/pictures").get("fit").asNumber() == 3 && ann.get("/api/pictures").get("together").asNumber() == 2);
                setenv("MESHKILN_CHIP_GB", "0", 1);
                const std::string a = idOf(draws(ann, "side one", "", "square")), b = idOf(draws(ann, "side two", "", "square")), c = idOf(draws(ann, "side three", "", "square"));
                CHECK(waitFor([&]() { return ann.get("/api/pictures").get("loaded").asBool(); }) && ann.get("/api/pictures").get("together").asNumber() == 2);
                Sitter first(sock, pic, 12);
                std::string up;
                CHECK(waitFor([&]() { return readFile(log2, up) && up.find("up") != std::string::npos; }));
                Sitter second(sock2, pic, 12);
                const auto drawn = [&]() { int n = 0; const Json l = ann.get("/api/pictures").get("items"); for (size_t i = 0; i < l.size(); ++i) n += l.at(i).get("state").asString() == "running"; return n; };
                CHECK(waitFor([&]() { return drawn() == 2; }));
                CHECK(waitFor([&]() { return one(a) == "done" && one(b) == "done" && one(c) == "done"; }, 20000) && first.asked >= 1 && second.asked >= 1 && first.asked + second.asked == 3);
                // Back to one: the second copy is not asked again.
                s.change({{"draw.concurrent", "1"}}, p);
                const int before = second.asked, mine = first.asked;
                const std::string e = idOf(draws(ann, "alone one", "", "square")), f = idOf(draws(ann, "alone two", "", "square"));
                bool two = false;
                CHECK(waitFor([&]() { two = two || drawn() > 1; return one(e) == "done" && one(f) == "done"; }, 20000) && !two && second.asked == before && first.asked == mine + 2 && ann.get("/api/pictures").get("together").asNumber() == 1);
                // No room for the second copy: it falls, its picture goes back in line, and the first copy draws both.
                setenv("MESHKILN_FAKE_FALL", "painter-2.sock", 1);
                s.change({{"draw.concurrent", "2"}}, p);
                const std::string g = idOf(draws(ann, "tight one", "", "square")), h = idOf(draws(ann, "tight two", "", "square"));
                CHECK(waitFor([&]() { return one(g) == "done" && one(h) == "done"; }, 20000) && second.asked == before && first.asked == mine + 4 && ann.get("/api/pictures").get("together").asNumber() == 1);
                unsetenv("MESHKILN_FAKE_FALL");
                setenv("MESHKILN_CHIP_GB", "0", 1);
                s.change({{"draw.concurrent", "1"}}, p);
            }

            // Stop keeps a picture on the list, forget takes it off.
            CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() == 0; }));
            s.change({{"draw.keep", "off"}}, p);
            const std::string away = idOf(draws(ann, "not wanted", "", "square")), halted = idOf(draws(ann, "stopped", "", "square"));
            CHECK(waitFor([&]() { return one(away) == "running"; }) && ann.ask("DELETE", "/api/pictures/" + away + "?forget").status == 200 && waitFor([&]() { return one(away) == "gone"; }));
            CHECK(waitFor([&]() { return one(halted) == "running"; }) && ann.ask("DELETE", "/api/pictures/" + halted).status == 200 && waitFor([&]() { return one(halted) == "cancelled"; }));
        }

        // Pieces: cut with the model, again later, and at a new size; a failure leaves the model alone.
        {
            q.painter([&](const std::string& sheet, bool small, const std::string& list, int again, const std::string& out, const std::string& l, const std::function<bool()>& halted, const std::function<void(double)>& tell) { return draw.colorParts(sheet, small, list, again, out, l, halted, tell); });
            const auto state = [&](const std::string& id) { const Json r = ann.get("/api/jobs").get("recent"); for (size_t i = 0; i < r.size(); ++i) if (r.at(i).get("id").asString() == id) return r.at(i); return Json::object(); };
            const auto over = [&](const std::string& id) { return waitFor([&]() { return !state(id).get("state").asString().empty(); }); };
            const std::string job = idOf(ann.send("Cut me", pic, "parts.cut", "few"));
            CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() == 1; }));
            CHECK(ann.ask("GET", "/api/jobs/" + job + "/picture").status == 200 && ann.ask("GET", "/api/jobs/" + job + "/picture").file.find("front.png") != std::string::npos && bob.ask("GET", "/api/jobs/" + job + "/picture").status == 404);
            {   // everything it is made with, for all who see the queue, and nothing that is not about this model
                const Json one = bob.get("/api/jobs/" + job);
                CHECK(one.get("id").asString() == job && !one.get("mine").asBool() && !one.get("params").get("shape.steps").asString().empty() && one.get("params").get("engine.program").asString().empty() && one.get("params").get("access.password").asString().empty());
                CHECK(bob.ask("GET", "/api/jobs/none").status == 404);
            }
            CHECK(over(job) && state(job).get("state").asString() == "done");
            CHECK((log = ann.ask("GET", "/api/jobs/" + job + "/log").body).find("--subject ") != std::string::npos && log.find("--subject ") < log.find("--image ") && log.find("front.png.cut.png --") != std::string::npos);
            const std::string m = state(job).get("model").asString(), at = "/api/models/" + m;
            CHECK(ann.get(at).get("parts").get("parts").size() == 2 && ann.get(at).get("params").get("parts.cut").asString() == "few");
            CHECK(ann.ask("GET", at + "/part?n=2").status == 200 && ann.ask("GET", at + "/part?n=0").status == 200 && ann.ask("GET", at + "/assembled").status == 200 && ann.ask("GET", at + "/part?n=7").status == 404);
            CHECK(ann.get("/api/jobs").get("times").get("pieces").asNumber() >= 0 && (log = ann.ask("GET", "/api/jobs/" + job + "/log").body).find("--most 6 --fit 0.12 --map ") != std::string::npos);
            const inix::Response zip = ann.ask("GET", at + "/parts");
            CHECK(zip.status == 200 && zip.type == "application/zip" && zip.body.compare(0, 4, "PK\3\4") == 0 && zip.body.find("01.stl") != std::string::npos && zip.body.find("How it goes together.txt") != std::string::npos);
            writeFile(d + "/p.zip", zip.body);
            CHECK(std::system(("command -v unzip > /dev/null || exit 0; unzip -tq " + d + "/p.zip > /dev/null").c_str()) == 0);
            // The parts first: marked in colours with a person's own pieces, looked at, and then cut exactly so.
            {
                const std::string own = "RED: the head; BLUE: the body with both arms; ORANGE: the spears on the back", ask = "{\"parts.cut\":\"few\",\"parts.list\":\"" + own + "\"";
                CHECK(Draw::partsWords("", false) == "The picture shows one grey statue from four sides: front, right, back, left. Repaint it with only six flat colours, as a map of its main body parts. RED: the whole head, with face, hair, helmet, hat and horns. BLUE: the whole upper body, with neck, chest, both arms, sleeves, shoulder armour, elbows, gloves, hands and belt. YELLOW: the whole lower body, with hips, skirt, both legs, trousers, knees, boots and feet. GREEN: the cape, cloak, wings or tail. MAGENTA: every thing held in a hand, such as a sword or a shield, all of it. CYAN: the stand under the feet. Each part is one solid colour from edge to edge, without any other colour inside it. The same part has the same colour in all four views. No shading, no light, no lines, no texture. Keep every outline, pose and position exactly as it is. White background.");   // the words measured with Turbo (D26)
                CHECK(Draw::partsWords("", true).find("only seven flat colours") != std::string::npos && Draw::partsWords("", true).find("belt. ORANGE: both arms, with shoulder armour, sleeves, elbows, gloves and hands. YELLOW:") != std::string::npos);
                CHECK(Draw::partsWords(own, false).find("only three flat colours, as a map of the pieces of a model kit. RED: the head. BLUE: the body with both arms. ORANGE: the spears on the back. Each piece is one solid") != std::string::npos);
                CHECK(ann.ask("POST", at + "/cut", "{\"parts.list\":\"RED: the head\"}").status == 422 && ann.ask("POST", at + "/cut", "{\"parts.list\":\"RED: a; red: b\"}").status == 422 &&
                      ann.ask("POST", at + "/cut", "{\"parts.list\":\"PINK: a; RED: b\"}").status == 422 && ann.ask("POST", at + "/cut", "{\"parts.list\":\"PURPLE: a; RED: b\"}").status == 422 && ann.ask("POST", at + "/cut", "{\"parts.list\":\"the head; the body\"}").status == 422);
                CHECK(ann.get("/api/info").get("pieces").get("paints").size() == 7 && paintsOf("RED: a; blue: b; ORANGE: c") == "ff0000,0060ff,ff8000" && paintsOf("RED: a") == "" && ann.get("/api/info").get("pieces").get("normal").asString().find("RED: the whole head") == 0 && ann.get("/api/info").get("pieces").get("many").asString().find("ORANGE: both arms") != std::string::npos);
                CHECK(ann.ask("GET", at + "/map").status == 200 && ann.get(at).get("marked").get("key").asString() == "normal");   // every painted cut leaves its colours with the model
                const std::string look = idOf(ann.ask("POST", at + "/cut", ask + ",\"parts.first\":\"on\"}"));
                CHECK(over(look) && state(look).get("state").asString() == "done" && state(look).get("first").asBool());
                CHECK(ann.get(at).get("marked").get("list").asString() == own && ann.get(at).get("marked").get("tries").asNumber() == 1 && ann.ask("GET", at + "/map").status == 200);
                CHECK(ann.get(at).get("parts").get("parts").size() == 2 && ann.get(at).get("params").get("parts.list").asString().empty() && ann.ask("GET", "/api/jobs/" + look + "/log").body.find("--most ") == std::string::npos);   // nothing was cut
                const std::string twice = idOf(ann.ask("POST", at + "/cut", ask + ",\"parts.first\":\"on\"}"));   // painted again, as another try
                CHECK(over(twice) && state(twice).get("state").asString() == "done" && ann.get(at).get("marked").get("tries").asNumber() == 2);
                // The first painting is still there, and the cut follows the one that is picked.
                CHECK(ann.get(at).get("marked").get("kept").size() == 2 && ann.get(at).get("marked").get("use").asNumber() == 2 && ann.ask("GET", at + "/map?n=1").status == 200 && ann.ask("GET", at + "/map?n=3").status == 404);
                CHECK(ann.ask("POST", at + "/map", "{\"use\":9}").status == 404 && ann.ask("POST", at + "/map", "{\"use\":1}").status == 200 && ann.get(at).get("marked").get("use").asNumber() == 1 && ann.ask("GET", at + "/map").body == ann.ask("GET", at + "/map?n=1").body);
                const std::string so = idOf(ann.ask("POST", at + "/cut", ask + "}"));
                CHECK(over(so) && state(so).get("state").asString() == "done" && !state(so).get("first").asBool() && ann.get(at).get("parts").get("parts").size() == 2 && ann.get(at).get("params").get("parts.list").asString() == own);
                CHECK((log = ann.ask("GET", "/api/jobs/" + so + "/log").body).find("The parts as they were marked before.") != std::string::npos && log.find(m + ".map.png --paints ff0000,0060ff,ff8000") != std::string::npos && ann.get(at).get("marked").get("tries").asNumber() == 2 && ann.get(at).get("marked").get("use").asNumber() == 1);
            }
            const std::string many = idOf(ann.ask("POST", at + "/cut", "{\"parts.cut\":\"many\",\"parts.paint\":\"off\"}"));
            CHECK(over(many) && state(many).get("state").asString() == "failed" && state(many).get("error").asString().find("not closed") != std::string::npos && ann.ask("GET", at + "/stl").status == 200);
            CHECK(ann.ask("POST", at + "/cut", "{\"mesh.faces\":\"1\"}").status == 422 && ann.ask("GET", at + "/parts").status == 404 && !ann.get(at).get("parts_error").asString().empty());
            const std::string again = idOf(ann.ask("POST", at + "/cut", "{\"parts.paint\":\"off\"}"));
            CHECK(over(again) && state(again).get("state").asString() == "done" && ann.get(at).get("parts").get("parts").size() == 2);
            Json sized; Json::parse(host.ask("POST", at + "/print", "{\"print.size\":\"50\"}").body, sized);
            CHECK(!sized.get("cutting").asString().empty() && over(sized.get("cutting").asString()) && ann.get(at).get("parts").get("parts").size() == 2);
            CHECK(ann.ask("GET", at + "/map").status == 404 && ann.ask("GET", at + "/map?n=1").status == 404 && !ann.get(at).get("marked").isObject());   // the colours were for the old shape; this cut went by shape alone
            const std::string bad = idOf(ann.send("Whole", pic, "parts.cut", "many"));
            CHECK(over(bad) && state(bad).get("state").asString() == "done" && !ann.get("/api/models/" + state(bad).get("model").asString()).get("parts_error").asString().empty());
            // Saved as new: another model with the change in its shape, neutral itself; the first stays as it was.
            std::string first, second; Json fresh, after;
            CHECK(readFile(d + "/CONVERTED/" + m + ".stl", first) && Json::parse(ann.ask("POST", at + "/copy", "{\"title\":\"Softer\",\"print.sharp\":\"-3\",\"print.size\":\"70\",\"print.base\":\"round\",\"print.rotate_z\":\"90\"}").body, fresh));
            const std::string n = "/api/models/" + fresh.get("id").asString(), nf = d + "/CONVERTED/" + fresh.get("id").asString() + ".stl";
            CHECK(fresh.get("title").asString() == "Softer" && n != at && fresh.get("params").get("print.sharp").asString() == "0" && fresh.get("params").get("print.base").asString() == "none" && fresh.get("params").get("print.rotate_z").asString() == "0" && fresh.get("params").get("shape.model").asString() == "trellis");
            CHECK(readFile(d + "/CONVERTED/" + m + ".stl", second) && first == second && ann.ask("POST", at + "/copy", "{\"mesh.faces\":\"1\"}").status == 422 && !ann.get(n).get("parts").isObject());
            CHECK(readFile(nf, first) && host.ask("POST", n + "/print", "{\"print.sharp\":\"-2\"}").status == 200 && Json::parse(host.ask("POST", n + "/print", "{\"print.sharp\":\"0\"}").body, after));
            CHECK(std::fabs(after.get("stats").get("size").at(2).asNumber() - fresh.get("stats").get("size").at(2).asNumber()) < 0.02 && std::fabs(after.get("stats").get("volume").asNumber() / fresh.get("stats").get("volume").asNumber() - 1) < 0.001 && after.get("params").get("shape.model").asString() == "trellis" && host.ask("DELETE", n).status == 200);
            // An STL from elsewhere: cut as it is, or at another height; with a hole it is closed first, and the file stays.
            Mesh added; std::string whole, holed, no;
            CHECK(loadStl(d + "/CONVERTED/" + m + ".stl", added, no) && readFile(d + "/CONVERTED/" + m + ".stl", whole));
            const std::string sound = idOf(ann.ask("POST", "/api/models?name=Added", whole)), a1 = "/api/models/" + sound;
            const std::string c1 = idOf(host.ask("POST", a1 + "/cut", "{\"parts.paint\":\"off\",\"print.size\":\"80\"}"));
            CHECK(over(c1) && state(c1).get("state").asString() == "done" && ann.get(a1).get("parts").get("parts").size() == 2 && std::fabs(ann.get(a1).get("stats").get("size").at(2).asNumber() - 80) < 0.1);
            CHECK(!ann.get(a1).get("params").has("shape.model") && ann.ask("GET", "/api/jobs/" + c1 + "/log").body.find("[finish") == std::string::npos);
            added.tri.resize(added.tri.size() - 3);
            CHECK(writeStl(d + "/holed.stl", added, false) && readFile(d + "/holed.stl", holed));
            const std::string open = idOf(ann.ask("POST", "/api/models?name=Holed", holed)), a2 = "/api/models/" + open, c2 = idOf(ann.ask("POST", a2 + "/cut", "{\"parts.paint\":\"off\"}"));
            CHECK(over(c2) && state(c2).get("state").asString() == "done" && ann.get(a2).get("parts").get("parts").size() == 2 && ann.ask("GET", "/api/jobs/" + c2 + "/log").body.find("[finish") != std::string::npos);
            CHECK(readFile(d + "/CONVERTED/" + open + ".stl", whole) && whole == holed);
            added.tri.clear();
            CHECK(loadStl(d + "/CONVERTED/" + m + ".stl", added, no) && writeStl(d + "/words.stl", added, true) && readFile(d + "/words.stl", holed));
            const std::string a3 = "/api/models/" + idOf(ann.ask("POST", "/api/models?name=Words", holed)), c3 = idOf(ann.ask("POST", a3 + "/cut", "{\"parts.paint\":\"off\"}"));
            CHECK(over(c3) && state(c3).get("state").asString() == "done" && ann.ask("GET", "/api/jobs/" + c3 + "/log").body.find("[finish") == std::string::npos && host.ask("DELETE", a3).status == 200);
            CHECK(host.ask("DELETE", a1).status == 200 && !exists(d + "/CONVERTED/.meshkiln/" + sound + ".came.stl") && host.ask("DELETE", a2).status == 200);
            CHECK(host.ask("DELETE", at).status == 200 && !exists(d + "/CONVERTED/.meshkiln/" + m + ".parts"));
        }
        draw.stop();

        {   // who holds the memory: a made-up system in which this program started a picture model and an engine
            const std::string sys = d + "/system", proc = sys + "/proc/", dev = sys + "/sys/class/drm/card0/device/", me = num((double)getpid());
            const double gib = 1073741824.0;
            makeDirs(dev); makeDirs(proc);
            writeFile(dev + "mem_info_gtt_total", "68719476736\n"); writeFile(dev + "mem_info_gtt_used", "34359738368\n");
            writeFile(dev + "mem_info_vram_total", "536870912\n"); writeFile(dev + "mem_info_vram_used", "536870912\n");
            writeFile(proc + "meminfo", "MemTotal:       94371840 kB\nMemFree:        20971520 kB\nMemAvailable:   52428800 kB\n");
            const auto program = [&](const std::string& id, const std::string& name, const std::string& parent, const std::string& command, const std::string& status) {
                makeDirs(proc + id + "/fdinfo");
                writeFile(proc + id + "/stat", id + " (" + name + ") S " + parent + " 1 1 0 -1 4194304\n");
                writeFile(proc + id + "/cmdline", command + std::string(1, '\0') + "--more" + std::string(1, '\0'));
                writeFile(proc + id + "/status", "Name:\t" + name + "\n" + status);
            };
            program("501", "sd-server", me, "build/painter/bin/sd-server", "RssAnon:\t 1048576 kB\nRssFile:\t 2097152 kB\nRssShmem:\t       0 kB\n");
            const std::string handle = "pos:\t0\ndrm-driver:\tamdgpu\ndrm-client-id:\t7\ndrm-pdev:\t0000:c4:00.0\ndrm-total-gtt:\t31457280 KiB\ndrm-resident-gtt:\t20971520 KiB\ndrm-resident-vram:\t0\ndrm-memory-gtt:\t31457280 KiB\n";
            writeFile(proc + "501/fdinfo/3", "pos:\t0\nflags:\t02\n");
            writeFile(proc + "501/fdinfo/5", handle); writeFile(proc + "501/fdinfo/9", handle);   // one handle held twice counts once
            program("502", "sh", me, "/bin/sh", "RssAnon:\t    1024 kB\n");
            program("503", "trellis (x) cli", "502", "build/engine/trellis-cli", "RssAnon:\t 2097152 kB\nRssFile:\t 1048576 kB\n");   // started by the shell: the same part
            writeFile(proc + "503/fdinfo/4", "drm-driver:\tamdgpu\ndrm-client-id:\t9\ndrm-memory-vram:\t0 KiB\ndrm-memory-gtt:\t8388608 KiB\ndrm-memory-cpu:\t99 KiB\n");   // an older system
            program("504", "helper", me, "/bin/helper", "RssAnon:\t   10240 kB\n");   // too small to name
            program("600", "other", "1", "/usr/bin/other", "RssAnon:\t 5242880 kB\n");
            writeFile(proc + "600/fdinfo/4", "drm-client-id:\t3\ndrm-resident-gtt:\t4194304 KiB\n");
            setenv("MESHKILN_SYSTEM", sys.c_str(), 1);
            const Json m = ann.get("/api/memory"), c = m.get("chip"), r = m.get("ram");
            CHECK(c.get("total").asNumber() == 64.5 * gib && c.get("used").asNumber() == 32.5 * gib && c.get("free").asNumber() == 32 * gib && c.get("other").asNumber() == 4.5 * gib);
            CHECK(c.get("parts").size() == 2 && c.get("parts").at(0).get("kind").asString() == "picture" && c.get("parts").at(0).get("bytes").asNumber() == 20 * gib);
            CHECK(c.get("parts").at(1).get("kind").asString() == "shape" && c.get("parts").at(1).get("bytes").asNumber() == 8 * gib);
            CHECK(r.get("total").asNumber() == 90 * gib && r.get("used").asNumber() == 40 * gib && r.get("chip").asNumber() == 32 * gib && r.get("kept").asNumber() == 30 * gib && r.get("free").asNumber() == 20 * gib);
            CHECK(r.get("parts").size() == 2 && r.get("parts").at(0).get("bytes").asNumber() == gib && r.get("parts").at(0).get("files").asNumber() == 2 * gib);
            CHECK(r.get("parts").at(1).get("bytes").asNumber() == 2 * gib + 1048576 && r.get("other").asNumber() == 40 * gib - 32 * gib - 3 * gib - 1048576);
            CHECK(memory().get("ram").get("total").asNumber() == 90 * gib);   // the same answer within a second
            // What the work may take: pictures by the model's files, 3D models by the most one of a kind held, learned from a model made.
            const Json before = ann.get("/api/memory").get("plan");
            CHECK(before.get("pictures").get("copies").asNumber() >= 1 && before.get("pictures").get("each").asNumber() > 7.5 * gib && before.get("shapes").get("each").asNumber() == 4 * gib && before.get("shapes").get("measured").size() == 0);   // the largest measured stands in
            CHECK(s.change({{"queue.paused", "on"}}, p));
            const std::string held = idOf(ann.send("held", pic));
            writeFile(proc + "503/cmdline", "build/engine/trellis-cli" + std::string(1, '\0') + "--image" + std::string(1, '\0') + d + "/work/jobs/" + held + "/front.png" + std::string(1, '\0'));
            std::this_thread::sleep_for(std::chrono::milliseconds(1100));   // past the answer of a second ago
            CHECK(chipHeld("/" + held + "/") == 8 * gib && chipHeld("/nobody/") == 0);
            CHECK(s.change({{"queue.paused", "off"}}, p) && waitFor([&]() { return ann.get("/api/jobs/" + held).get("state").asString() == "done"; }));
            const Json shapes = ann.get("/api/memory").get("plan").get("shapes");
            CHECK(shapes.get("each").asNumber() == 8 * gib && shapes.get("kind").asString() == before.get("shapes").get("kind").asString() && shapes.get("jobs").asNumber() >= 1);
            std::string learned2;
            CHECK(readFile(d + "/work/times.json", learned2) && learned2.find("\"chip:" + shapes.get("kind").asString() + "\"") != std::string::npos && learned2.find("\"ram:" + shapes.get("kind").asString() + "\"") != std::string::npos);
            // What the page works out the fit from: the chip, every picture model at rest and at work, and the most each sort of 3D model held.
            const Json room = ann.get("/api/memory").get("room"), turbo = room.get("painters").get("turbo");
            CHECK(room.get("jobs").asNumber() == shapes.get("jobs").asNumber() && room.get("grid").asString() == "512" && room.get("maker").asString() == "trellis");
            CHECK(turbo.get("standard").get("each").asNumber() == turbo.get("standard").get("files").asNumber() + 7.5 * gib && turbo.get("full").get("files").asNumber() > turbo.get("standard").get("files").asNumber() && !room.get("painters").get("flux2").get("full").isObject());
            CHECK(room.get("peaks").get("1024-color").asNumber() > 7 * gib && room.get("peaks").get(shapes.get("kind").asString()).asNumber() == 8 * gib && room.get("rams").get(shapes.get("kind").asString()).asNumber() > 2 * gib && room.get("measured").size() == 1);
            // One more is made beside another only where both fit: 8 GB each on the chip here, and 2 GB of memory of their own.
            CHECK(s.change({{"queue.concurrent", "3"}}, p));
            setenv("MESHKILN_FAKE_SLEEP", "1", 1);
            setenv("MESHKILN_RAM_GB", "64", 1);
            setenv("MESHKILN_CHIP_GB", "20", 1);   // two fit, the third does not
            Json fit = ann.get("/api/memory");
            CHECK(fit.get("plan").get("shapes").get("jobs").asNumber() == 2 && fit.get("plan").get("shapes").get("asked").asNumber() == 3 && fit.get("room").get("jobs").asNumber() == 3);
            CHECK(fit.get("room").get("chip").asNumber() == 20 * gib && fit.get("room").get("ram").asNumber() == 64 * gib && fit.get("room").get("shared").asBool() && ann.get("/api/jobs").get("concurrent").asNumber() == 2);
            const std::string f1 = idOf(ann.send("fit one", pic)), f2 = idOf(ann.send("fit two", pic)), f3 = idOf(ann.send("fit three", pic));
            CHECK(waitFor([&]() { const Json x = ann.get("/api/jobs"); return x.get("running").size() == 2 && x.get("waiting").size() == 1; }));
            CHECK(waitFor([&]() { return ann.get("/api/jobs/" + f3).get("state").asString() == "done"; }, 30000));
            setenv("MESHKILN_CHIP_GB", "12", 1);   // one at a time
            CHECK(ann.get("/api/memory").get("plan").get("shapes").get("jobs").asNumber() == 1);
            const std::string f4 = idOf(ann.send("fit four", pic)), f5 = idOf(ann.send("fit five", pic));
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            fit = ann.get("/api/jobs");
            CHECK(fit.get("running").size() == 1 && fit.get("waiting").size() == 1 && fit.get("concurrent").asNumber() == 1);
            CHECK(waitFor([&]() { return ann.get("/api/jobs/" + f5).get("state").asString() == "done"; }, 30000));
            setenv("MESHKILN_CHIP_GB", "30", 1);   // three on the chip, but the chip takes its memory from the computer's:
            setenv("MESHKILN_RAM_GB", "32", 1);    // 24 GB there, 6 GB of their own and 4 GB for the rest are more than 32
            CHECK(ann.get("/api/memory").get("plan").get("shapes").get("jobs").asNumber() == 2);
            setenv("MESHKILN_RAM_GB", "35", 1);
            CHECK(ann.get("/api/memory").get("plan").get("shapes").get("jobs").asNumber() == 3);
            // The picture model stays beside them where one fits beside it, and that many are made at once; else it leaves for them.
            CHECK(s.change({{"draw.keep", "on"}, {"draw.beside", "on"}}, p));
            const double stays = ann.get("/api/memory").get("plan").get("pictures").get("kept").asNumber();
            setenv("MESHKILN_RAM_GB", "64", 1);
            CHECK(stays > 8 * gib && stays < 14 * gib);
            fit = ann.get("/api/memory").get("plan").get("shapes");      // 30 GB: the picture model and two of 8 GB
            CHECK(fit.get("kept").asNumber() == stays && fit.get("jobs").asNumber() == 2);
            setenv("MESHKILN_CHIP_GB", "20", 1);                         // 20 GB: not one beside it, two without it
            fit = ann.get("/api/memory").get("plan").get("shapes");
            CHECK(fit.get("kept").asNumber() == 0 && fit.get("jobs").asNumber() == 2);
            const std::string f6 = idOf(ann.send("fit six", pic));
            CHECK(waitFor([&]() { return ann.get("/api/jobs/" + f6).get("state").asString() == "done"; }, 30000));
            CHECK(s.change({{"draw.beside", "off"}}, p));
            setenv("MESHKILN_CHIP_GB", "0", 1); unsetenv("MESHKILN_RAM_GB");
            setenv("MESHKILN_FAKE_SLEEP", "0.1", 1);
            CHECK(s.change({{"queue.concurrent", "1"}}, p));
            setenv("MESHKILN_SYSTEM", (d + "/nothing").c_str(), 1);
        }
        ann.send("survivor", pic);
        CHECK(waitFor([&]() { return ann.get("/api/jobs").get("running").size() > 0; }));
        const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        q.stop();
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(3));
    }
    setenv("MESHKILN_FAKE_SLEEP", "0", 1);
    {
        Library l(s);
        Queue q(s, l);
        q.start();
        CHECK(waitFor([&]() { return l.info("survivor").isObject(); }));
        q.stop();
    }
    removeTree(d);
    return finish("queue");
}
