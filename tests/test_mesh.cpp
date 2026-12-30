// Placing, measuring, writing and reading models. SPDX-License-Identifier: MIT
#include "Check.h"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include "Mesh.h"
#include "Stb.h"
#include "Util.h"
using namespace mk;

static Mesh box(float x, float y, float z) {
    Mesh m;
    for (int i = 0; i < 8; ++i) { m.pos.push_back(i & 1 ? x : 0); m.pos.push_back(i & 2 ? y : 0); m.pos.push_back(i & 4 ? z : 0); }
    const unsigned t[] = {0,2,1, 1,2,3, 4,5,6, 5,7,6, 0,1,4, 1,5,4, 2,6,3, 3,6,7, 0,4,2, 2,4,6, 1,3,5, 3,7,5};
    m.tri.assign(t, t + 36);
    return m;
}
// A ball of latitude rings, and a table: a top on four legs.
static Mesh ballFor() {
    Mesh m;
    const int R = 24, S = 48;
    for (int r = 1; r < R; ++r) for (int k = 0; k < S; ++k) {
        const double t = M_PI * r / R, a = 2 * M_PI * k / S;
        m.pos.push_back((float)(10 * std::sin(t) * std::cos(a))); m.pos.push_back((float)(10 * std::sin(t) * std::sin(a))); m.pos.push_back((float)(-10 * std::cos(t)));
    }
    const unsigned lo = (unsigned)m.pos.size() / 3; m.pos.push_back(0); m.pos.push_back(0); m.pos.push_back(-10);
    const unsigned hi = lo + 1; m.pos.push_back(0); m.pos.push_back(0); m.pos.push_back(10);
    for (unsigned k = 0; k < (unsigned)S; ++k) {
        const unsigned n = (k + 1) % S;
        m.tri.push_back(lo); m.tri.push_back(n); m.tri.push_back(k);
        m.tri.push_back(hi); m.tri.push_back((R - 2) * S + k); m.tri.push_back((R - 2) * S + n);
        for (unsigned r = 0; r + 2 < (unsigned)R; ++r) {
            const unsigned a = r * S + k, b = r * S + n, c = a + S, d = b + S;
            m.tri.push_back(a); m.tri.push_back(b); m.tri.push_back(c); m.tri.push_back(b); m.tri.push_back(d); m.tri.push_back(c);
        }
    }
    return m;
}
static void add(Mesh& m, float x, float y, float z, float w, float d, float h) {
    const unsigned at = (unsigned)m.pos.size() / 3;
    for (int i = 0; i < 8; ++i) { m.pos.push_back(x + (i & 1 ? w : 0)); m.pos.push_back(y + (i & 2 ? d : 0)); m.pos.push_back(z + (i & 4 ? h : 0)); }
    const unsigned t[] = {0,2,1, 1,2,3, 4,5,6, 5,7,6, 0,1,4, 1,5,4, 2,6,3, 3,6,7, 0,4,2, 2,4,6, 1,3,5, 3,7,5};
    for (int i = 0; i < 36; ++i) m.tri.push_back(at + t[i]);
}
static Mesh table() {
    Mesh m;
    add(m, 0, 0, 17, 40, 30, 3);
    add(m, 0, 0, 0, 5, 5, 17); add(m, 35, 0, 0, 5, 5, 17); add(m, 0, 25, 0, 5, 5, 17); add(m, 35, 25, 0, 5, 5, 17);
    return m;
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-3 * std::max(1.0, std::fabs(b)); }

int main() {
    std::string err;
    Stats s = measure(box(10, 20, 30));
    CHECK(s.watertight && s.pieces == 1 && s.triangles == 12 && near(s.volume, 6) && near(s.area, 22));
    Mesh open = box(1, 1, 1);
    open.tri.resize(33);
    CHECK(!measure(open).watertight && measure(open).openEdges == 3);
    Mesh flipped = box(1, 1, 1);
    std::swap(flipped.tri[0], flipped.tri[1]);
    CHECK(!measure(flipped).watertight && measure(flipped).badEdges == 3);

    Values v;
    v["print.size"] = "60";
    Mesh m = box(10, 20, 30);
    CHECK(place(m, v, err));
    s = measure(m);
    CHECK(near(s.size[0], 20) && near(s.size[1], 40) && near(s.size[2], 60) && s.watertight);
    float low = 1e9f, left = 1e9f;
    for (size_t i = 0; i < m.pos.size(); i += 3) { low = std::min(low, m.pos[i + 2]); left = std::min(left, m.pos[i]); }
    CHECK(near(low, 0) && near(left, -10));
    v["print.axis"] = "longest"; v["print.rotate_x"] = "90";
    m = box(10, 20, 30);
    CHECK(place(m, v, err) && near(measure(m).size[1], 60) && near(measure(m).size[2], 40));
    v["print.rotate_x"] = "0"; v["print.mirror"] = "on";
    m = box(10, 20, 30);
    CHECK(place(m, v, err) && measure(m).watertight && near(measure(m).volume, 48));
    v["print.mirror"] = "off";
    const char* bases[] = {"round", "square"};
    for (int i = 0; i < 2; ++i) {
        v["print.base"] = bases[i];
        m = box(10, 20, 30);
        CHECK(place(m, v, err));
        s = measure(m);
        CHECK(s.watertight && s.pieces == 2 && s.size[2] > 60 && s.size[2] < 63 && s.size[0] >= 26 - 1e-3);
    }
    {   // a triangle shrunk to a point is not a shell of its own
        Mesh dot = box(10, 10, 10);
        const unsigned at = (unsigned)(dot.pos.size() / 3);
        for (int i = 0; i < 9; ++i) dot.pos.push_back(5);
        for (unsigned i = 0; i < 3; ++i) dot.tri.push_back(at + i);
        CHECK(measure(dot).pieces == 1 && measure(dot).watertight);
    }
    // Sharpness: a ball with ripples loses them when smoothed and gains when sharpened, keeps its size, and stays closed.
    {
        Mesh ball;
        const int U = 180, V = 90;
        for (int j = 0; j <= V; ++j) for (int i = 0; i < U; ++i) {
            const double a = 2 * M_PI * i / U, b = M_PI * j / V, r = 50 + 0.4 * std::sin(36 * a) * std::pow(std::sin(b), 4);
            ball.pos.push_back((float)(j == 0 || j == V ? 0 : r * std::sin(b) * std::cos(a))); ball.pos.push_back((float)(j == 0 || j == V ? 0 : r * std::sin(b) * std::sin(a))); ball.pos.push_back((float)(-r * std::cos(b)));
        }
        for (int j = 0; j < V; ++j) for (int i = 0; i < U; ++i) {
            const unsigned p = j * U + i, q = j * U + (i + 1) % U, t[] = {p, q, p + U, q, q + U, p + U};
            if (j) ball.tri.insert(ball.tri.end(), t, t + 3);
            if (j < V - 1) ball.tri.insert(ball.tri.end(), t + 3, t + 6);
        }
        struct Ripple { static double of(const Mesh& m) {   // how far the belt of the ball goes in and out
            float lo = 1e9f, hi = 0;
            for (int i = 0; i < U; ++i) { const float *p = &m.pos[3 * (V / 2 * U + i)], r = std::sqrt(p[0] * p[0] + p[1] * p[1]); lo = std::min(lo, r); hi = std::max(hi, r); }
            return hi - lo;
        } };
        Values w;
        w["print.size"] = "100";
        const char* levels[] = {"0", "-75", "75", "-100", "100", "-20"};
        double ripple[6];
        for (int i = 0; i < 6; ++i) {
            w["print.sharp"] = levels[i];
            m = ball;
            CHECK(place(m, w, err));
            s = measure(m);
            CHECK(s.watertight && s.triangles == measure(ball).triangles && near(s.size[2], 100));
            ripple[i] = Ripple::of(m);
        }
        CHECK(ripple[1] < 0.5 * ripple[0] && ripple[2] > 1.2 * ripple[0] && ripple[2] < 3 * ripple[0]);
        CHECK(ripple[3] < ripple[1] && ripple[1] < ripple[5] && ripple[5] < ripple[0] && ripple[4] > ripple[2]);
        std::printf("ripple %.3f, smoothed %.3f, sharpened %.3f\n", ripple[0], ripple[1], ripple[2]);
    }
    {   // A model that came out leaning is stood on what it stands on; one with nothing level under it is left alone.
        Values u;
        u["print.size"] = "60";
        struct Turn { static Mesh of(Mesh b, double fwd, double side) {
            const double rx = fwd * M_PI / 180, ry = side * M_PI / 180;
            for (size_t i = 0; i < b.pos.size(); i += 3) {
                double x = b.pos[i], y = b.pos[i + 1], z = b.pos[i + 2], t;
                t = y * std::cos(rx) - z * std::sin(rx); z = y * std::sin(rx) + z * std::cos(rx); y = t;
                t = x * std::cos(ry) + z * std::sin(ry); z = -x * std::sin(ry) + z * std::cos(ry); x = t;
                b.pos[i] = (float)x; b.pos[i + 1] = (float)y; b.pos[i + 2] = (float)z;
            }
            return b;
        } };
        Mesh t = Turn::of(box(10, 20, 30), -14, 0);
        CHECK(std::fabs(lean(t) - 14) < 0.3);
        CHECK(place(t, u, err));
        s = measure(t);
        CHECK(std::fabs(s.size[0] - 20) < 0.1 && std::fabs(s.size[1] - 40) < 0.1 && near(s.size[2], 60) && s.watertight && near(s.volume, 48));
        t = Turn::of(box(10, 20, 30), 9, -6);                    // both ways at once
        CHECK(lean(t) > 10 && lean(t) < 11.5 && upright(t) && lean(t) == 0);
        s = measure(t);
        CHECK(std::fabs(s.size[2] - 30) < 0.05 && s.size[0] < 10.3 && s.size[1] < 20.3);   // the shortest turn leaves a small turn about the upright
        t = Turn::of(box(10, 20, 30), -14, 0);
        u["print.upright"] = "off";                              // asked to stay as it came
        CHECK(place(t, u, err) && measure(t).size[1] > 45);
        u["print.upright"] = "on"; u["print.rotate_x"] = "90";   // the turns asked for start from the standing model
        t = Turn::of(box(10, 20, 30), -14, 0);
        CHECK(place(t, u, err) && std::fabs(measure(t).size[1] / measure(t).size[2] - 1.5) < 0.01);
        t = box(10, 20, 30);
        CHECK(lean(t) == 0 && !upright(t));                      // level already
        t = Turn::of(box(10, 20, 30), 0.5, 0);
        CHECK(!upright(t));                                      // under a degree is the engine's noise, not a lean
        t = Turn::of(box(10, 20, 30), 40, 0);
        CHECK(!upright(t));                                      // too far to be a lean: lying, or meant
        Mesh tip;                                                // a cone on its tip, cut slanted at the top: nothing to stand on
        for (int i = 0; i < 64; ++i) { const double a = 2 * M_PI * i / 64; tip.pos.push_back((float)(10 * std::cos(a))); tip.pos.push_back((float)(10 * std::sin(a))); tip.pos.push_back((float)(30 + 2 * std::cos(a))); }
        tip.pos.push_back(0); tip.pos.push_back(0); tip.pos.push_back(0);
        tip.pos.push_back(0); tip.pos.push_back(0); tip.pos.push_back(30);
        for (unsigned i = 0; i < 64; ++i) { const unsigned k = (i + 1) % 64; tip.tri.push_back(64); tip.tri.push_back(k); tip.tri.push_back(i); tip.tri.push_back(65); tip.tri.push_back(i); tip.tri.push_back(k); }
        CHECK(lean(tip) == 0 && !upright(tip));
        Mesh round = ballFor();                                  // a ball rests on a point
        CHECK(lean(round) == 0 && !upright(round));
        Mesh feet = Turn::of(table(), -12, 0);                   // four legs and no plate: the plane through the feet
        CHECK(std::fabs(lean(feet) - 12) < 0.5 && upright(feet) && std::fabs(measure(feet).size[2] - 20) < 0.1);
    }
    Mesh flat = box(10, 10, 0);
    v["print.axis"] = "height";
    CHECK(!place(flat, v, err) && !err.empty());

    char dir[] = "/tmp/meshkiln-test-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    const std::string d = dir;
    m = box(10, 20, 30);
    CHECK(writeStl(d + "/b.stl", m, false) && fileSize(d + "/b.stl") == 84 + 12 * 50 && writeStl(d + "/a.stl", m, true));
    Mesh b, a;
    CHECK(loadStl(d + "/b.stl", b, err) && loadStl(d + "/a.stl", a, err));
    CHECK(b.pos.size() == 24 && a.pos.size() == 24 && near(measure(b).volume, 6) && near(measure(a).volume, 6) && measure(b).watertight);
    std::string raw;
    readFile(d + "/b.stl", raw);
    CHECK(raw.compare(0, 5, "solid") != 0);
    const char* bad[] = {"", "solid x\nvertex 1 2\n", "hello", "solid empty\nendsolid"};
    for (int i = 0; i < 4; ++i) { writeFile(d + "/x.stl", bad[i]); CHECK(!loadStl(d + "/x.stl", b, err)); }
    writeFile(d + "/x.stl", raw.substr(0, raw.size() - 7));
    CHECK(!loadStl(d + "/x.stl", b, err));
    writeFile(d + "/x.glb", raw);
    CHECK(!loadGlb(d + "/x.glb", b, err));

    // A one-triangle GLB, then every way to cut or corrupt it: refused, never a crash.
    std::string js = "{\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3},{\"bufferView\":1,\"componentType\":5125,\"count\":3}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":12}]}";
    while (js.size() % 4) js += ' ';
    const float p[9] = {0, 0, 0, 1, 0, 0, 0, 2, 3};
    const unsigned ix[3] = {0, 1, 2};
    std::string g("glTF\2\0\0\0", 8);
    const unsigned jl = (unsigned)(js.size() / 4 * 4), total = 28 + jl + 48, bl = 48;
    g.append((const char*)&total, 4).append((const char*)&jl, 4).append("JSON").append(js, 0, jl).append((const char*)&bl, 4).append("BIN\0", 4).append((const char*)p, 36).append((const char*)ix, 12);
    writeFile(d + "/t.glb", g);
    CHECK(loadGlb(d + "/t.glb", b, err) && b.triangles() == 1 && near(b.pos[7], -3) && near(b.pos[8], 2));
    bool refused = true;
    for (size_t n = 0; n < g.size(); n += 7) { writeFile(d + "/t.glb", g.substr(0, n)); refused = refused && !loadGlb(d + "/t.glb", b, err); }
    CHECK(refused);
    std::string w = g;
    w[w.size() - 4] = 9;
    writeFile(d + "/t.glb", w);
    CHECK(!loadGlb(d + "/t.glb", b, err));

    CHECK(writeThumbnail(d + "/t.png", m, NULL, 64));
    std::string png, ext;
    int pw = 0, ph = 0;
    CHECK(readFile(d + "/t.png", png) && pictureInfo(png, ext, pw, ph) && ext == "png" && pw == 64 && ph == 64);
    CHECK(!pictureInfo("GIF89a", ext, pw, ph) && !pictureInfo(png.substr(0, 12), ext, pw, ph));
    CHECK(objText(m).find("f 1 3 2") != std::string::npos);
    CHECK(slug("Caf\xC3\xA9 / ../x") == "Caf-x" && slug("...") == "model" && !safeId("../x") && !safeId(".x") && safeId("a b"));
    // Nearly opaque becomes opaque; a real cut-out stays as it is.
    std::vector<unsigned char> dots(64 * 64 * 4, 255);
    dots[3] = 248;
    pw = ph = 0;
    CHECK(pictureWritePng((d + "/a.png").c_str(), 64, 64, &dots[0]) && settleAlpha(d + "/a.png") && !settleAlpha(d + "/a.png"));
    unsigned char* back = pictureLoad((d + "/a.png").c_str(), pw, ph);
    CHECK(back && pw == 64 && back[3] == 255 && back[0] == 255);
    pictureFree(back);
    for (int i = 0; i < 64 * 32; ++i) dots[4 * i + 3] = 0;
    CHECK(pictureWritePng((d + "/b.png").c_str(), 64, 64, &dots[0]) && !settleAlpha(d + "/b.png"));
    removeTree(d);
    return finish("mesh");
}
