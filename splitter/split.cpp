// MeshKiln - meshkiln-split: one solid model -> pieces that print flat, are painted apart and snap together.
// SPDX-License-Identifier: MIT
//
//   meshkiln-split --sheet IN.stl OUT.png            the model from four sides, for the picture model to paint
//   meshkiln-split IN.stl OUT_DIR [--map PNG] [--paints rrggbb,...] [--most N] [--fit MM] [--smallest MM3] [--cells N] [--threads N]
//
// OUT_DIR gets NN.stl (each piece as it should lie on the bed), pins.stl, assembled.stl (all pieces in
// place; the two spare bytes of each face hold the piece's number) and parts.json.
#include <cstring>
#include <fstream>
#include <map>
#include <string>

#include "Joint.h"
#include "Shape.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

using namespace split;

namespace {

bool load(const std::string& path, Surface& s) {
    std::ifstream f(path, std::ios::binary);
    std::string d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    uint32_t n = 0;
    if (d.size() < 84) return false;
    std::memcpy(&n, &d[80], 4);
    if (d.size() < 84 + (size_t)n * 50 || !n) return false;
    std::vector<std::pair<std::array<float, 3>, uint32_t>> v(n * 3ull);
    for (size_t i = 0; i < n; ++i) for (int k = 0; k < 3; ++k) { std::memcpy(v[i * 3 + k].first.data(), &d[84 + i * 50 + 12 + k * 12], 12); v[i * 3 + k].second = (uint32_t)(i * 3 + k); }
    std::sort(v.begin(), v.end());
    s.f.assign(n * 3ull, 0);
    for (size_t i = 0; i < v.size(); ++i) {
        if (!i || v[i].first != v[i - 1].first) s.v.push_back({v[i].first[0], v[i].first[1], v[i].first[2]});
        s.f[v[i].second] = (uint32_t)s.v.size() - 1;
    }
    size_t k = 0;
    for (size_t i = 0; i < s.f.size(); i += 3) if (s.f[i] != s.f[i + 1] && s.f[i + 1] != s.f[i + 2] && s.f[i] != s.f[i + 2]) { for (int j = 0; j < 3; ++j) s.f[k + j] = s.f[i + j]; k += 3; }
    s.f.resize(k);
    double volume = 0;   // some programs write the surface inside out
    for (size_t i = 0; i < s.faces(); ++i) volume += dot(s.at(i, 0), cross(s.at(i, 1), s.at(i, 2)));
    if (volume < 0) for (size_t i = 0; i < k; i += 3) std::swap(s.f[i], s.f[i + 1]);
    return k > 0;
}

struct Writer {
    std::string d;
    uint32_t n = 0;
    Writer() : d(84, ' ') {}
    void add(const Surface& s, uint16_t mark = 0) {
        for (size_t i = 0; i < s.faces(); ++i) {
            const Vec m = unit(s.across(i));
            const float t[12] = {(float)m.x, (float)m.y, (float)m.z, (float)s.at(i, 0).x, (float)s.at(i, 0).y, (float)s.at(i, 0).z, (float)s.at(i, 1).x, (float)s.at(i, 1).y, (float)s.at(i, 1).z, (float)s.at(i, 2).x, (float)s.at(i, 2).y, (float)s.at(i, 2).z};
            d.append((const char*)t, 48); d.append((const char*)&mark, 2); ++n;
        }
    }
    bool save(const std::string& path) {
        std::memcpy(&d[80], &n, 4);
        std::ofstream f(path, std::ios::binary);
        f.write(d.data(), (std::streamsize)d.size());
        return (bool)f;
    }
};

Surface surface(const Manifold& m) {
    const manifold::MeshGL64 g = m.GetMeshGL64();
    Surface s;
    for (size_t i = 0; i < g.NumVert(); ++i) s.v.push_back({g.vertProperties[i * g.numProp], g.vertProperties[i * g.numProp + 1], g.vertProperties[i * g.numProp + 2]});
    for (uint64_t i : g.triVerts) s.f.push_back((uint32_t)i);
    return s;
}

// The space that belongs to `part` among the pieces still there, and the same a little smaller.
void territory(const Grid& g, int part, const std::vector<uint8_t>& here, double fit, Manifold& all, Manifold& less) {
    int a[3] = {g.nx, g.ny, g.nz}, b[3] = {0, 0, 0};
    for (size_t i = 0; i < g.part.size(); ++i) if (g.part[i] == part) {
        const int c[3] = {(int)(i % g.nx), (int)(i / g.nx % g.ny), (int)(i / g.nx / g.ny)};
        for (int k = 0; k < 3; ++k) { a[k] = std::min(a[k], c[k]); b[k] = std::max(b[k], c[k]); }
    }
    const int pad = 7;
    int n[3];
    for (int k = 0; k < 3; ++k) { a[k] -= pad; n[k] = b[k] + pad + 1 - a[k]; }
    std::vector<int16_t> lab((size_t)n[0] * n[1] * n[2], -1);
    for (int z = 0; z < n[2]; ++z) for (int y = 0; y < n[1]; ++y) for (int x = 0; x < n[0]; ++x) if (g.in(x + a[0], y + a[1], z + a[2])) {
        const int p = g.part[g.at(x + a[0], y + a[1], z + a[2])];
        if (p >= 0 && here[p]) lab[((size_t)z * n[1] + y) * n[0] + x] = p == part ? 1 : 0;
    }
    spread(lab, n[0], n[1], n[2]);
    std::vector<float> v(lab.begin(), lab.end()), w(v.size());
    const double sigma = 1.4;
    float kernel[9], sum = 0;
    for (int i = -4; i <= 4; ++i) sum += kernel[i + 4] = (float)std::exp(-i * i / (2 * sigma * sigma));
    for (float& k : kernel) k /= sum;
    const size_t stride[3] = {1, (size_t)n[0], (size_t)n[0] * n[1]};
    for (int axis = 0; axis < 3; ++axis) {
        for (int z = 0; z < n[2]; ++z) for (int y = 0; y < n[1]; ++y) for (int x = 0; x < n[0]; ++x) {
            const int c[3] = {x, y, z};
            const size_t at = ((size_t)z * n[1] + y) * n[0] + x;
            float t = 0;
            for (int i = -4; i <= 4; ++i) { const int q = std::min(n[axis] - 1, std::max(0, c[axis] + i)); t += kernel[i + 4] * v[at + stride[axis] * q - stride[axis] * c[axis]]; }
            w[at] = t;
        }
        v.swap(w);
    }
    const Vec lo = g.lo + Vec{a[0] + 0.5, a[1] + 0.5, a[2] + 0.5} * g.h;
    const double h = g.h;
    const std::function<double(vec3)> field = [&](vec3 p) {
        const double q[3] = {(p.x - lo.x) / h, (p.y - lo.y) / h, (p.z - lo.z) / h};
        int c[3]; double r[3];
        for (int k = 0; k < 3; ++k) { c[k] = std::min(n[k] - 2, std::max(0, (int)std::floor(q[k]))); r[k] = std::min(1.0, std::max(0.0, q[k] - c[k])); }
        double t = 0;
        for (int i = 0; i < 8; ++i) t += v[((size_t)(c[2] + (i >> 2)) * n[1] + c[1] + (i >> 1 & 1)) * n[0] + c[0] + (i & 1)] * (i & 1 ? r[0] : 1 - r[0]) * (i >> 1 & 1 ? r[1] : 1 - r[1]) * (i >> 2 ? r[2] : 1 - r[2]);
        return t - 0.5;
    };
    const manifold::Box box(vec3(lo.x + 2.5 * h, lo.y + 2.5 * h, lo.z + 2.5 * h), vec3(lo.x + (n[0] - 3.5) * h, lo.y + (n[1] - 3.5) * h, lo.z + (n[2] - 3.5) * h));
    all = Manifold::LevelSet(field, box, h * 1.1);
    less = fit > 0 ? Manifold::LevelSet(field, box, h * 1.1, fit / h * 0.3989 / sigma) : all;
}

Manifold largest(const Manifold& m, double& dropped) {
    std::vector<Manifold> v = m.Decompose();
    if (v.size() < 2) return m;
    size_t best = 0;
    for (size_t i = 1; i < v.size(); ++i) if (v[i].Volume() > v[best].Volume()) best = i;
    std::vector<Manifold> keep;
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = v[i].Volume();
        if (i == best) keep.push_back(v[i]); else dropped += std::fabs(t);
    }
    return Manifold::BatchBoolean(keep, manifold::OpType::Add);
}

// The way up that leaves a broad flat foot and little hanging in the air.
Surface laid(const Surface& s, const std::vector<Vec>& hints) {
    std::vector<Vec> ways = hints;
    for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) if (x || y || z) ways.push_back(unit(Vec{(double)x, (double)y, (double)z}));
    double best = 1e30;
    Vec down = {0, 0, -1};
    for (const Vec& d : ways) {
        double low = -1e30, high = 1e30, foot = 0, hang = 0;
        for (const Vec& p : s.v) { low = std::max(low, dot(p, d)); high = std::min(high, dot(p, d)); }
        for (size_t i = 0; i < s.faces(); ++i) {
            const Vec c = s.across(i);
            const double a = length(c) / 2, face = a > 0 ? dot(c, d) / (2 * a) : 0;
            if (face < 0.72) continue;
            if (low - dot(s.center(i), d) < 0.35) foot += a * face; else hang += a * face;
        }
        const double score = hang - 2.5 * foot + 0.15 * (low - high) * (low - high) * (foot < 12 ? 1 : 0.15);
        if (score < best - 1e-6) { best = score; down = d; }
    }
    const Vec z = down * -1, x = unit(cross(std::fabs(z.y) < 0.9 ? Vec{0, 1, 0} : Vec{1, 0, 0}, z)), y = cross(z, x);
    Surface o = s;
    Vec lo = {1e30, 1e30, 1e30}, hi = {-1e30, -1e30, -1e30};
    for (Vec& p : o.v) {
        p = {dot(p, x), dot(p, y), dot(p, z)};
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    for (Vec& p : o.v) p = p - Vec{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z};
    return o;
}
std::string two(int n) { return (n < 10 ? "0" : "") + std::to_string(n); }

int run(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--sheet") {
        Surface s;
        if (!load(argv[2], s)) { std::fprintf(stderr, "[split] cannot read %s\n", argv[2]); return 1; }
        const int cell = 512, w = 2 * cell;
        const Views v(s, 2 * cell);
        const std::vector<unsigned char> big = v.sheet(s);
        std::vector<unsigned char> out((size_t)w * w * 3);
        for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) for (int k = 0; k < 3; ++k) {
            const size_t p = ((size_t)y * 2 * 2 * w + x * 2) * 3 + k;
            out[((size_t)y * w + x) * 3 + k] = (unsigned char)((big[p] + big[p + 3] + big[p + 6ull * w] + big[p + 6ull * w + 3]) / 4);
        }
        return stbi_write_png(argv[3], w, w, 3, out.data(), 0) ? 0 : 1;
    }
    if (argc < 3) { std::fprintf(stderr, "usage: meshkiln-split --sheet IN.stl OUT.png\n       meshkiln-split IN.stl OUT_DIR [--map PNG] [--paints rrggbb,...] [--most N] [--fit MM] [--smallest MM3] [--cells N] [--threads N]\n"); return 2; }
    const std::string in = argv[1], dir = argv[2];
    std::string map;
    int most = 12, cells = 240, threads = std::max(1, std::min(8, (int)std::thread::hardware_concurrency() - 1));
    double fit = 0.12, smallest = 60;
    bool verify = false;
    std::vector<Color> paints;
    for (int i = 3; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--map") map = v;
        else if (a == "--most") most = std::atoi(v.c_str());
        else if (a == "--fit") fit = std::atof(v.c_str());
        else if (a == "--smallest") smallest = std::atof(v.c_str());
        else if (a == "--cells") cells = std::atoi(v.c_str());
        else if (a == "--verify") verify = v == "on";
        else if (a == "--paints") {   // the colours the painter was asked for: rrggbb,rrggbb
            for (size_t at = 0; at + 6 <= v.size(); at += 7) {
                const unsigned long x = std::strtoul(v.substr(at, 6).c_str(), NULL, 16);
                paints.push_back(Color{(double)(x >> 16 & 255), (double)(x >> 8 & 255), (double)(x & 255)});
            }
        }
        else if (a == "--threads") threads = std::max(1, std::atoi(v.c_str()));
        else { std::fprintf(stderr, "[split] unknown option %s\n", a.c_str()); return 2; }
    }
    if (most < 2 || most > 60 || cells < 40 || cells > 500 || fit < 0 || fit > 1) { std::fprintf(stderr, "[split] a value is out of range\n"); return 2; }
    Surface s;
    if (!load(in, s)) { std::fprintf(stderr, "[split] cannot read %s\n", in.c_str()); return 1; }

    // One body without anything inside it: bubbles, and shells within shells, would only make pieces nobody sees.
    Manifold body;
    {
        manifold::MeshGL64 gl;
        gl.numProp = 3;
        for (const Vec& p : s.v) { gl.vertProperties.push_back(p.x); gl.vertProperties.push_back(p.y); gl.vertProperties.push_back(p.z); }
        gl.triVerts.assign(s.f.begin(), s.f.end());
        body = Manifold(gl);
        if (body.Status() != Manifold::Error::NoError) { std::fprintf(stderr, "[split] The surface is not closed, so it cannot be cut. For a model made here, turn \"Solid inside\" on.\n"); return 3; }
        std::vector<Manifold> all = body.Decompose(), full;
        for (const Manifold& m : all) if (m.Volume() > 0) full.push_back(m);
        if (full.empty()) { std::fprintf(stderr, "[split] The surface is inside out, so it cannot be cut.\n"); return 3; }
        if (all.size() > 1) { body = Manifold::BatchBoolean(full, manifold::OpType::Add); s = surface(body); std::printf("      %d shells made one body\n", (int)all.size()); }
    }
    std::printf("[split 1/5] find the parts: F=%d\n", (int)s.faces());
    const Neighbours near = neighbours(s);
    Painted paint;
    if (!map.empty()) {
        int w = 0, h = 0, c = 0;
        unsigned char* rgb = stbi_load(map.c_str(), &w, &h, &c, 3);
        if (!rgb || w != h) { std::fprintf(stderr, "[split] cannot read %s\n", map.c_str()); return 1; }
        paint = read(s, Views(s, 1024), rgb, w, 16, threads, paints);
        stbi_image_free(rgb);
        for (size_t k = 0; k < paint.colors.size(); ++k) std::printf("      colour %d: %02x%02x%02x, %.1f%% of the sheet\n", (int)k + 1, (int)paint.colors[k].r, (int)paint.colors[k].g, (int)paint.colors[k].b, k < paint.share.size() ? 100 * paint.share[k] : 0.0);
    }
    if (paint.colors.size() < 2) { paint = Painted(); std::printf("      by shape alone\n"); }
    double area = 0;
    for (size_t i = 0; i < s.faces(); ++i) area += length(s.across(i)) / 2;
    std::vector<float> thick;
    std::vector<int> label = shapes(s, near, paint, most, threads, thick), kind;
    straighten(s, near, paint, label, threads);
    const std::vector<int> piece = pieces(s, near, label, area * 0.0025, kind);
    std::printf("      %d colours, %d areas\n", (int)paint.colors.size(), (int)kind.size());

    std::printf("[split 2/5] plan how they come apart\n");
    Grid g = fill(s, cells);
    assign(g, s, piece, thick, (int)kind.size());
    Planner plan(g, (int)kind.size());
    // How much of the skin border between two pieces the painter drew.
    {
        std::vector<std::vector<double>> all(kind.size(), std::vector<double>(kind.size(), 0));
        plan.painted = all;
        for (size_t i = 0; i < s.f.size(); ++i) if (near.to[i] != ~0u && piece[i / 3] != piece[near.to[i]]) {
            const int apart = paint.parted(i / 3, near.to[i]);
            if (apart >= 0) { all[piece[i / 3]][piece[near.to[i]]] += 1; plan.painted[piece[i / 3]][piece[near.to[i]]] += apart; }
        }
        for (size_t a = 0; a < kind.size(); ++a) for (size_t c = 0; c < kind.size(); ++c) if (all[a][c] > 0) plan.painted[a][c] /= all[a][c];
    }
    plan.look();
    // Two areas of one colour that meet inside are one part: a cape seen behind the legs is still the cape.
    if (!paint.seen.empty()) {
        const size_t K = paint.colors.size();
        std::vector<double> shows(kind.size() * K, 0);
        for (size_t i = 0; i < s.faces(); ++i) for (int k = 0; k < Views::kViews; ++k) if (paint.seen[i * 4 + k] >= 0) shows[piece[i] * K + paint.seen[i * 4 + k]] += length(s.across(i));
        const auto color = [&](int a) { const double* x = &shows[a * K]; double all = 0; for (size_t k = 0; k < K; ++k) all += x[k]; const size_t b = std::max_element(x, x + K) - x; return x[b] > 0.6 * all && all > 0 ? (int)b : -1; };
        for (int a = 0; a < (int)kind.size(); ++a) for (int b = 0; b < (int)kind.size(); ++b)
            if (a != b && plan.cells[a] > 0 && plan.cells[b] >= plan.cells[a] && color(a) >= 0 && color(a) == color(b) && plan.touch[a][b] > 0.15 * std::pow(plan.cells[a], 2.0 / 3)) { plan.join(a, b); break; }
    }
    // What the painter gave a colour of its own stays a piece however small: a spear, a horn, a feather.
    if (!paint.seen.empty()) {
        const size_t K = paint.colors.size();
        std::vector<double> shows(kind.size() * K, 0), used(K, 0), size(kind.size(), 0);
        for (size_t i = 0; i < s.faces(); ++i) {
            const double a = length(s.across(i)) / 2;
            size[piece[i]] += a;
            for (int k = 0; k < Views::kViews; ++k) if (paint.seen[i * 4 + k] >= 0) { shows[piece[i] * K + paint.seen[i * 4 + k]] += a; used[paint.seen[i * 4 + k]] += a; }
        }
        plan.keep.assign(kind.size(), 0);
        for (size_t a = 0; a < kind.size(); ++a) {
            const double* x = &shows[a * K];
            double all = 0;
            for (size_t k = 0; k < K; ++k) all += x[k];
            const size_t m = std::max_element(x, x + K) - x;
            if (all > 0.2 * size[a] && x[m] > 0.6 * all && x[m] > 0.15 * used[m]) plan.keep[a] = (int)m + 1;
        }
    }
    {   // The smallest piece is meant for a model of 100 mm: a smaller model has smaller pieces.
        Vec lo = s.v[0], hi = s.v[0];
        for (const Vec& p : s.v) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
        const double tall = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z}) / 100;
        if (tall < 1) smallest *= tall * tall * tall;
    }
    plan.tidy();
    plan.shrink(smallest, 5, most);
    plan.flatten(threads);
    std::printf("      %d joints made flat\n", plan.level(std::max(1.0, cells * g.h * 0.014)));
    plan.tidy();
    plan.fins(threads); plan.tidy();
    plan.shrink(smallest, 5, most);
    if (!plan.keep.empty()) plan.thread();
    const std::vector<Step> steps = plan.takeApart(0.12);
    if (steps.empty()) { std::fprintf(stderr, "[split] This model has no parts that come apart. Try more pieces, or print it whole.\n"); return 3; }

    std::printf("[split 3/5] place the pins\n");
    const std::vector<int16_t> owner = g.part;
    std::vector<Joint> joints = pins(g, steps, fit);
    g.part = owner;
    const std::vector<Pin> sizes = pinSizes();

    std::printf("[split 4/5] cut %d pieces\n", (int)steps.size() + 1);
    Manifold rest = body;
    const double whole = rest.Volume();
    std::vector<uint8_t> here(kind.size(), 0);
    for (size_t i = 0; i < owner.size(); ++i) if (owner[i] >= 0) here[owner[i]] = 1;
    double dropped = 0;
    struct Piece { int part; Manifold m; Vec away; };
    std::vector<Piece> done;
    for (const Step& t : steps) {
        Manifold all, less;
        territory(g, t.part, here, fit, all, less);
        done.push_back({t.part, largest(rest ^ less, dropped), t.away});
        rest = rest - all;
        here[t.part] = 0;
    }
    // What is left are the bodies everything else goes onto; mostly one.
    std::map<int, std::vector<Manifold>> roots;
    for (const Manifold& m : rest.Decompose()) {
        if (m.Volume() < 1) { dropped += std::fabs(m.Volume()); continue; }
        std::map<int, int> votes;
        const Surface o = surface(m);
        for (const Vec& p : o.v) { const int l = g.find(p); if (l >= 0 && here[l]) ++votes[l]; }
        int root = -1;
        for (const auto& t : votes) if (root < 0 || t.second > votes[root]) root = t.first;
        if (root >= 0) roots[root].push_back(m); else dropped += m.Volume();
    }
    for (const auto& t : roots) done.push_back({t.first, largest(Manifold::BatchBoolean(t.second, manifold::OpType::Add), dropped), Vec{0, 0, 0}});
    for (size_t i = 0; i < joints.size(); ) {
        const Joint& j = joints[i];
        const int own = j.stud > 0 ? j.part : j.stud < 0 ? j.to : -1;
        if (own >= 0) {   // a stud becomes one with its piece, and nothing of its foot shows outside
            Piece& p = *std::find_if(done.begin(), done.end(), [&](const Piece& q) { return q.part == own; });
            const Frame f = j.snap();
            const double far = 4 * j.pin().half;
            const Manifold grown = p.m + (put(studBody(j.pin()), f) ^ (body + put(Manifold::Cube({far, far, 30}).Translate({-far / 2, -far / 2, 0}), f)));
            if (grown.Decompose().size() != p.m.Decompose().size()) { joints.erase(joints.begin() + i); continue; }
            p.m = grown;
        }
        const Manifold hole = own >= 0 ? put(studHole(j.pin(), fit), j.snap()) : put(pinHole(j.pin(), fit), j.at);
        bool from = false;
        for (Piece& p : done) { from = from || p.part == j.part; if (from && p.part != own) p.m = own >= 0 ? largest(p.m - hole, dropped) : p.m - hole; }
        ++i;
    }
    if (verify) {   // each piece moves out of all that is put together before it, and each pin fits
        for (size_t i = 0; i + 1 < done.size(); ++i) {
            std::vector<Manifold> below;
            for (size_t k = i + 1; k < done.size(); ++k) below.push_back(done[k].m);
            Manifold base = Manifold::BatchBoolean(below, manifold::OpType::Add);
            for (const Joint& j : joints) if (j.stud && j.part == done[i].part) {   // the bulges of a stud press on their neck, and should
                const Pin k = j.pin();
                base = base - put(bar(k.half + k.bulge + 0.01, k.half + 0.01, -kRoot, k.deep), j.snap());
            }
            double most = 0;
            for (double t : {0.0, 0.5, 1.5, 4.0, 10.0, 25.0}) most = std::max(most, (base ^ done[i].m.Translate({done[i].away.x * t, done[i].away.y * t, done[i].away.z * t})).Volume());
            std::printf("      verify: piece %d touches %.3f mm3 on its way out of %.0f\n", done[i].part, most, done[i].m.Volume());
        }
        for (const Joint& j : joints) for (const Piece& p : done) if (p.part == j.part || p.part == j.to) {
            const Pin k = j.pin();
            Manifold into = p.m;   // it may hold in more than one of the pieces under it
            if (p.part == j.to) { bool from = false; for (const Piece& q : done) { if (from) into = into + q.m; from = from || q.part == j.part; } }
            if (j.stud) {
                if (p.part != (j.stud > 0 ? j.to : j.part)) continue;
                const Frame f = j.snap();
                const Manifold stud = put(studBody(k) ^ Manifold::Cube({40, 40, 40}).Translate({-20, -20, 0}), f);
                const double t = -(0.4 + 0.5 * k.bulge);
                std::printf("      verify: stud %.1f x %.1f of piece %d in piece %d, %.3f mm3 pressed, %s when pulled\n", k.half * 2, k.deep - 0.3, j.stud > 0 ? j.part : j.to, p.part, (into ^ stud).Volume(), (into ^ stud.Translate({f.d.x * t, f.d.y * t, f.d.z * t})).Volume() > 0.01 ? "holds" : "SLIPS");
                continue;
            }
            const Manifold pin = put(pinBody(k), j.at);
            std::printf("      verify: pin %.1f x %.1f, %.0f of %.0f mm3 inside piece %d, %.3f mm3 pressed", k.half * 2, k.deep * 2 - 0.6, (Manifold::Hull({p.m}) ^ pin).Volume(), pin.Volume(), p.part, (into ^ pin).Volume());
            const double t = (p.part == j.part ? -1 : 1) * (0.4 + 0.5 * k.bulge);   // pulled out a little: the bulge must meet the neck
            if (k.bulge > 0) std::printf(", %s when pulled\n", (into ^ pin.Translate({j.at.d.x * t, j.at.d.y * t, j.at.d.z * t})).Volume() > 0.02 ? "holds" : "SLIPS"); else std::printf("\n");
        }
    }
    std::reverse(done.begin(), done.end());   // the body first: the order to put it together

    std::printf("[split 5/5] write\n");
    std::map<int, int> number;
    for (size_t i = 0; i < done.size(); ++i) number[done[i].part] = (int)i + 1;
    Writer together;
    std::string js = "{\"parts\":[";
    char b[400];
    double sum = 0;
    for (size_t i = 0; i < done.size(); ++i) {
        const Surface o = surface(done[i].m);
        if (!o.faces()) { std::fprintf(stderr, "[split] piece %d came out empty\n", (int)i + 1); return 3; }
        together.add(o, (uint16_t)(i + 1));
        std::vector<Vec> hints;
        if (length(done[i].away) > 0) hints.push_back(done[i].away * -1);
        for (const Joint& j : joints) { if (j.to == done[i].part) hints.push_back(j.at.d); if (j.stud && (j.stud > 0 ? j.part : j.to) == done[i].part) hints.push_back(j.snap().d * -1); }
        const Surface flat = laid(o, hints);
        Writer one;
        one.add(flat);
        if (!one.save(dir + "/" + two((int)i + 1) + ".stl")) { std::fprintf(stderr, "[split] cannot write to %s\n", dir.c_str()); return 1; }
        Vec hi = {0, 0, 0};
        for (const Vec& p : flat.v) hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        const double vol = done[i].m.Volume();
        sum += vol;
        std::snprintf(b, sizeof b, "%s{\"n\":%d,\"size\":[%.1f,%.1f,%.1f],\"volume\":%.2f,\"away\":[%.3f,%.3f,%.3f],\"triangles\":%d,\"glue\":%s,\"joints\":[", i ? "," : "", (int)i + 1, hi.x * 2, hi.y * 2, hi.z, vol / 1000, done[i].away.x, done[i].away.y, done[i].away.z, (int)o.faces(), length(done[i].away) > 0 && std::none_of(joints.begin(), joints.end(), [&](const Joint& j) { return j.part == done[i].part; }) ? "true" : "false");
        js += b;
        bool more = false;
        std::map<std::pair<int, std::pair<int, int>>, int> mine;
        for (const Joint& j : joints) if (j.part == done[i].part) ++mine[{number[j.to], {j.stud, j.size}}];
        for (const auto& m : mine) {   // grown: the piece the pin is part of, 0 for a loose one
            const int stud = m.first.second.first;
            const Pin k = stud ? studSizes()[m.first.second.second] : sizes[m.first.second.second];
            std::snprintf(b, sizeof b, "%s{\"to\":%d,\"pins\":%d,\"width\":%.1f,\"long\":%.1f,\"grown\":%d,\"snaps\":%s}", more ? "," : "", m.first.first, m.second, k.half * 2, (k.deep - 0.3) * (stud ? 1 : 2), stud > 0 ? (int)i + 1 : stud < 0 ? m.first.first : 0, k.bulge > 0 ? "true" : "false");
            js += b; more = true;
        }
        js += "]}";
        std::printf("      %s: %.1f x %.1f x %.1f mm, %.2f cm3, %d pins%s\n", two((int)i + 1).c_str(), hi.x * 2, hi.y * 2, hi.z, vol / 1000, (int)std::count_if(joints.begin(), joints.end(), [&](const Joint& j) { return j.part == done[i].part; }), length(done[i].away) > 0 && !more ? ", to be glued" : "");
    }
    js += "],\"pins\":[";
    std::map<int, int> need;
    for (const Joint& j : joints) if (!j.stud) ++need[j.size];
    Writer pinFile;
    double y = 0;
    bool more = false;
    for (const auto& t : need) {   // lying down, one spare of each size
        const Pin& k = sizes[t.first];
        const Surface p = surface(pinBody(k).Rotate(0, 90, 0).Rotate(90, 0, 0));
        double low = 1e30;
        for (const Vec& v : p.v) low = std::min(low, v.z);
        y += k.half + 2;
        for (int i = 0; i <= t.second; ++i) {
            Surface q = p;
            for (Vec& v : q.v) v = v + Vec{(i % 5) * (2 * k.deep + 3), y + i / 5 * (2 * k.half + 3), -low};
            pinFile.add(q);
        }
        y += t.second / 5 * (2 * k.half + 3) + k.half + 1;
        std::snprintf(b, sizeof b, "%s{\"width\":%.1f,\"long\":%.1f,\"need\":%d,\"made\":%d,\"snaps\":%s}", more ? "," : "", k.half * 2, (k.deep - 0.3) * 2, t.second, t.second + 1, k.bulge > 0 ? "true" : "false");
        js += b; more = true;
    }
    if (!joints.empty()) {   // the try-out: the snapping pin used most, or the middle one
        int pick = 4, most = 0;
        for (const auto& t : need) if (sizes[t.first].bulge > 0 && t.second > most) { most = t.second; pick = t.first; }
        const Pin& k = sizes[pick];
        Writer w;
        w.add(surface(testBlock(k)));
        for (int i = 0; i < 2; ++i) {
            Surface p = surface(pinBody(k).Rotate(0, 90, 0).Rotate(90, 0, 0));
            double low = 1e30;
            for (const Vec& v : p.v) low = std::min(low, v.z);
            for (Vec& v : p.v) v = v + Vec{k.deep + 1 + i * (2 * k.deep + 3), -k.half - 4, -low};
            w.add(p);
        }
        if (!w.save(dir + "/test.stl")) return 1;
    }
    // The loose pins in their places too, numbered from 1001: links says which two pieces each one holds.
    std::string links = "[";
    int loose = 0;
    for (const Joint& j : joints) if (!j.stud) {
        together.add(surface(put(pinBody(j.pin()), j.at)), (uint16_t)(1001 + loose));
        links += std::string(loose++ ? "," : "") + "[" + std::to_string(number[j.part]) + "," + std::to_string(number[j.to]) + "]";
    }
    links += "]";
    js += "],\"links\":" + links;
    std::snprintf(b, sizeof b, ",\"test\":%s,\"fit\":%.2f,\"by\":\"%s\",\"kept\":%.4f}", joints.empty() ? "false" : "true", fit, paint.colors.empty() ? "shape" : "picture", sum / whole);
    js += b;
    std::ofstream j(dir + "/parts.json");
    j << js;
    if (!need.empty() && !pinFile.save(dir + "/pins.stl")) return 1;
    if (!together.save(dir + "/assembled.stl") || !j) return 1;
    std::printf("      %.1f%% of the model is in the pieces; %.2f mm3 of crumbs left out\n", 100 * sum / whole, dropped);
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try { return run(argc, argv); }
    catch (const std::exception& e) { std::fprintf(stderr, "[split] failed: %s\n", e.what()); return 1; }
}
