// MeshKiln - from painted faces to pieces that can be put together. SPDX-License-Identifier: MIT
//
// The solid is a grid of small cells, each belonging to one piece. Pieces are taken off one by one,
// always one that slides away in a straight line from what is left; the few cells that would catch
// are given to the piece in the way. Put together in the opposite order, everything fits.
#pragma once
#include <atomic>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <set>

#include "Labels.h"

namespace split {

struct Grid {
    int nx, ny, nz;
    double h;
    Vec lo;                       // corner of cell 0
    std::vector<int16_t> part;    // -1 outside, -2 a pin's hole
    size_t at(int x, int y, int z) const { return ((size_t)z * ny + y) * nx + x; }
    bool in(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz; }
    Vec center(size_t i) const { return {lo.x + ((double)(i % nx) + 0.5) * h, lo.y + ((double)(i / nx % ny) + 0.5) * h, lo.z + ((double)(i / nx / ny) + 0.5) * h}; }
    int find(Vec p) const {
        const int x = (int)std::floor((p.x - lo.x) / h), y = (int)std::floor((p.y - lo.y) / h), z = (int)std::floor((p.z - lo.z) / h);
        return in(x, y, z) ? part[at(x, y, z)] : -1;
    }
    template <class F> void around(size_t i, F f) const {
        const int x = (int)(i % nx), y = (int)(i / nx % ny), z = (int)(i / nx / ny);
        if (x > 0) f(i - 1);
        if (x + 1 < nx) f(i + 1);
        if (y > 0) f(i - nx);
        if (y + 1 < ny) f(i + nx);
        if (z > 0) f(i - (size_t)nx * ny);
        if (z + 1 < nz) f(i + (size_t)nx * ny);
    }
};

// Every cell below 0 where `fill` says so takes the label of the nearest labelled one.
inline std::vector<int32_t> spread(std::vector<int16_t>& lab, int nx, int ny, int nz) {
    const size_t n = lab.size();
    std::vector<int32_t> seed(n, -1);
    for (size_t i = 0; i < n; ++i) if (lab[i] >= 0) seed[i] = (int32_t)i;
    const auto far2 = [&](int32_t s, int x, int y, int z) { const double a = s % nx - x, b = s / nx % ny - y, c = s / nx / ny - z; return a * a + b * b + c * c; };
    for (int round = 0; round < 2; ++round) for (int way = 1; way >= -1; way -= 2) {
        for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int inner = 1; inner >= -1; inner -= 2) for (int i = 0; i < nx; ++i) {
            const int z = way > 0 ? k : nz - 1 - k, y = way > 0 ? j : ny - 1 - j, x = inner > 0 ? i : nx - 1 - i;
            const size_t at = ((size_t)z * ny + y) * nx + x;
            double best = seed[at] < 0 ? 1e30 : far2(seed[at], x, y, z);
            if (best == 0) continue;
            const int n6[][3] = {{-inner, 0, 0}, {0, -way, 0}, {0, 0, -way}, {-inner, -way, 0}, {inner, -way, 0}, {0, -way, -way}, {0, way, -way}, {-inner, 0, -way}, {inner, 0, -way}};
            for (const auto& d : n6) {
                const int a = x + d[0], b = y + d[1], c = z + d[2];
                if (a < 0 || b < 0 || c < 0 || a >= nx || b >= ny || c >= nz) continue;
                const int32_t s = seed[((size_t)c * ny + b) * nx + a];
                if (s < 0) continue;
                const double e = far2(s, x, y, z);
                if (e < best) { best = e; seed[at] = s; }
            }
        }
    }
    for (size_t i = 0; i < n; ++i) if (lab[i] < 0 && seed[i] >= 0) lab[i] = lab[seed[i]];
    return seed;
}

inline Grid fill(const Surface& s, int cells) {
    Vec lo = {1e30, 1e30, 1e30}, hi = {-1e30, -1e30, -1e30};
    for (const Vec& p : s.v) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    Grid g;
    g.h = std::max(hi.x - lo.x, std::max(hi.y - lo.y, hi.z - lo.z)) / cells;
    const int pad = 4;
    g.nx = (int)std::ceil((hi.x - lo.x) / g.h) + 2 * pad; g.ny = (int)std::ceil((hi.y - lo.y) / g.h) + 2 * pad; g.nz = (int)std::ceil((hi.z - lo.z) / g.h) + 2 * pad;
    g.lo = lo - Vec{1, 1, 1} * (pad * g.h) + Vec{0.00137, 0.00171, 0} * g.h;   // no ray through a vertex
    g.part.assign((size_t)g.nx * g.ny * g.nz, -1);
    std::vector<std::vector<std::pair<double, int>>> hits((size_t)g.nx * g.ny);
    for (size_t i = 0; i < s.faces(); ++i) {
        const Vec a = s.at(i, 0), b = s.at(i, 1), c = s.at(i, 2);
        const double area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (area == 0) continue;
        const int x0 = std::max(0, (int)std::floor((std::min({a.x, b.x, c.x}) - g.lo.x) / g.h - 0.5)), x1 = std::min(g.nx - 1, (int)std::ceil((std::max({a.x, b.x, c.x}) - g.lo.x) / g.h));
        const int y0 = std::max(0, (int)std::floor((std::min({a.y, b.y, c.y}) - g.lo.y) / g.h - 0.5)), y1 = std::min(g.ny - 1, (int)std::ceil((std::max({a.y, b.y, c.y}) - g.lo.y) / g.h));
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
            const double px = g.lo.x + (x + 0.5) * g.h, py = g.lo.y + (y + 0.5) * g.h;
            const double u = ((b.x - px) * (c.y - py) - (c.x - px) * (b.y - py)) / area, w = ((c.x - px) * (a.y - py) - (a.x - px) * (c.y - py)) / area;
            if (u < 0 || w < 0 || u + w > 1) continue;
            hits[(size_t)y * g.nx + x].push_back({u * a.z + w * b.z + (1 - u - w) * c.z, area > 0 ? -1 : 1});
        }
    }
    for (int y = 0; y < g.ny; ++y) for (int x = 0; x < g.nx; ++x) {
        auto& v = hits[(size_t)y * g.nx + x];
        std::sort(v.begin(), v.end());
        int deep = 0;
        for (size_t k = 0; k + 1 < v.size(); ++k) {
            deep += v[k].second;
            if (deep <= 0) continue;
            for (int z = std::max(0, (int)std::ceil((v[k].first - g.lo.z) / g.h - 0.5)); z < g.nz && g.lo.z + (z + 0.5) * g.h < v[k + 1].first; ++z) g.part[g.at(x, y, z)] = 0;
        }
    }
    return g;
}

// Cells take the piece of the nearest skin. thick: how thick the body is under each face; a cape or a plate
// lying on a body owns no more of the inside than its own thickness, the rest belongs to the body.
inline void assign(Grid& g, const Surface& s, const std::vector<int>& piece, const std::vector<float>& thick, int count) {
    // Something thinner than a cell slips between their middles; there the skin itself is solid.
    for (size_t i = 0; i < s.faces(); ++i) {
        const Vec m = unit(s.across(i)), p[] = {s.center(i), (s.center(i) + s.at(i, 0)) * 0.5, (s.center(i) + s.at(i, 1)) * 0.5, (s.center(i) + s.at(i, 2)) * 0.5};
        for (const Vec& q : p) {
            if (g.find(q - m * g.h) >= 0 || g.find(q - m * (0.5 * g.h)) >= 0) continue;
            const Vec c = (q - g.lo) * (1 / g.h);
            const int x = (int)c.x, y = (int)c.y, z = (int)c.z;
            if (g.in(x, y, z)) g.part[g.at(x, y, z)] = 0;
        }
    }
    std::vector<std::pair<std::pair<uint32_t, int>, float>> v;
    v.reserve(s.faces() * 2);
    for (size_t i = 0; i < s.faces(); ++i) {
        const Vec c = s.center(i);
        const float a = (float)length(s.across(i));
        const Vec p[] = {c, (c + s.at(i, 0)) * 0.5, (c + s.at(i, 1)) * 0.5, (c + s.at(i, 2)) * 0.5};
        for (const Vec& q : p) {
            const int x = (int)((q.x - g.lo.x) / g.h), y = (int)((q.y - g.lo.y) / g.h), z = (int)((q.z - g.lo.z) / g.h);
            if (g.in(x, y, z)) v.push_back({{(uint32_t)g.at(x, y, z), piece[i]}, a});
        }
    }
    std::sort(v.begin(), v.end());
    std::vector<int16_t> lab(g.part.size(), -1);
    for (size_t i = 0; i < v.size();) {
        const uint32_t cell = v[i].first.first;
        double best = -1;
        while (i < v.size() && v[i].first.first == cell) {
            const int p = v[i].first.second;
            double sum = 0;
            for (; i < v.size() && v[i].first.first == cell && v[i].first.second == p; ++i) sum += v[i].second;
            if (sum > best) { best = sum; lab[cell] = (int16_t)p; }
        }
    }
    std::vector<std::vector<std::pair<float, float>>> how(count);
    std::vector<double> reach(count, 1e9);
    for (size_t i = 0; i < s.faces(); ++i) how[piece[i]].push_back({thick[i], (float)length(s.across(i))});
    bool thin = false, full = false;
    for (int a = 0; a < count; ++a) if (!how[a].empty()) {
        std::sort(how[a].begin(), how[a].end());
        double all = 0, sum = 0;
        for (const auto& t : how[a]) all += t.second;
        size_t k = 0;
        while (k + 1 < how[a].size() && (sum += how[a][k].second) < 0.35 * all) ++k;
        const double own = how[a][k].first / g.h;   // in cells
        const int longest = std::max(g.nx, std::max(g.ny, g.nz));
        if (own < 0.045 * longest) { reach[a] = std::max(2.5, 1.1 * own); thin = true; } else full = true;
    }
    std::vector<int16_t> body = lab;
    const std::vector<int32_t> seed = spread(lab, g.nx, g.ny, g.nz);
    if (thin && full) {
        for (int16_t& l : body) if (l >= 0 && reach[l] < 1e8) l = -1;
        spread(body, g.nx, g.ny, g.nz);
        for (size_t i = 0; i < lab.size(); ++i) if (g.part[i] >= 0 && lab[i] >= 0 && reach[lab[i]] < 1e8 && length(g.center(i) - g.center(seed[i])) / g.h > reach[lab[i]] && body[i] >= 0) lab[i] = body[i];
    }
    for (size_t i = 0; i < lab.size(); ++i) if (g.part[i] >= 0) g.part[i] = lab[i];
}

struct Step { int part; Vec away; };   // taken off in this order, moving this way

struct Planner {
    Grid& g;
    int n;                         // pieces, some of them empty
    std::vector<double> cells;
    std::vector<std::vector<double>> touch;   // cell faces shared by two pieces
    std::vector<std::vector<Vec>> facing;     // sum of directions from b to a over those faces
    std::vector<size_t> solid;     // cells inside the model
    std::vector<int> into;         // where a piece went when it was joined to another

    Planner(Grid& grid, int count) : g(grid), n(count), into(count) {
        for (int i = 0; i < n; ++i) into[i] = i;
        for (size_t i = 0; i < g.part.size(); ++i) if (g.part[i] >= 0) solid.push_back(i);
    }
    void look() {
        cells.assign(n, 0); touch.assign(n, std::vector<double>(n, 0)); facing.assign(n, std::vector<Vec>(n, Vec{0, 0, 0}));
        for (size_t i : solid) {
            const int a = g.part[i];
            ++cells[a];
            g.around(i, [&](size_t j) {
                const int b = g.part[j];
                if (b < 0 || b == a) return;
                ++touch[a][b];
                facing[a][b] = facing[a][b] + (g.center(i) - g.center(j)) * (1 / g.h);
            });
        }
    }
    // Cells set to -3 take the label of a neighbouring piece that ok() allows, nearest first.
    void give(std::vector<size_t> loose, const std::function<bool(int)>& ok) {
        while (!loose.empty()) {
            std::vector<std::pair<size_t, int>> now;
            std::vector<size_t> later;
            for (size_t i : loose) {
                int votes[6], k = 0, best = -1, most = 0;
                g.around(i, [&](size_t j) { if (g.part[j] >= 0 && ok(g.part[j])) votes[k++] = g.part[j]; });
                for (int a = 0; a < k; ++a) { int c = 0; for (int b = 0; b < k; ++b) c += votes[a] == votes[b]; if (c > most) { most = c; best = votes[a]; } }
                if (best >= 0) now.push_back({i, best}); else later.push_back(i);
            }
            if (now.empty()) { for (size_t i : later) g.part[i] = lost; return; }
            for (const auto& p : now) g.part[p.first] = (int16_t)p.second;
            loose.swap(later);
        }
    }
    int lost = 0;   // for cells that touch nothing allowed
    void join(int a, int b) {
        for (size_t i : solid) if (g.part[i] == a) g.part[i] = (int16_t)b;
        for (int& t : into) if (t == a) t = b;
        look();
    }
    std::vector<std::vector<double>> painted;   // 1 where the painter gave two pieces different colours
    double bond(int a, int b) const { return touch[a][b] * (1.15 - (painted.empty() ? 0 : painted[a][b])); }
    int closest(int a) const { int best = -1; for (int b = 0; b < n; ++b) if (b != a && touch[a][b] > 0 && (best < 0 || bond(a, b) > bond(a, best))) best = b; return best; }
    // Only the largest body of each piece stays with it.
    void tidy(int only = -1) {
        std::vector<uint8_t> seen(g.part.size(), 0);
        std::vector<std::vector<size_t>> biggest(n);
        std::vector<size_t> loose, stack, body;
        for (size_t i : solid) if (!seen[i] && (only < 0 || g.part[i] == only)) {
            const int a = g.part[i];
            body.clear(); stack.assign(1, i); seen[i] = 1;
            while (!stack.empty()) { const size_t c = stack.back(); stack.pop_back(); body.push_back(c); g.around(c, [&](size_t j) { if (!seen[j] && g.part[j] == a) { seen[j] = 1; stack.push_back(j); } }); }
            if (body.size() > biggest[a].size()) body.swap(biggest[a]);
            loose.insert(loose.end(), body.begin(), body.end());
        }
        if (loose.empty()) return;
        std::vector<int> was(loose.size());
        for (size_t k = 0; k < loose.size(); ++k) { was[k] = g.part[loose[k]]; g.part[loose[k]] = -3; }
        // Loose bodies with no other neighbour (a model of several bodies) stay what they were.
        std::vector<size_t> left = loose;
        give(left, [](int) { return true; });
    }
    // Thin sheets and spikes of one piece on or in another (a film of the stand under a foot) go to that other:
    // a cell that has little of its own piece around it, and much of one other, changes over.
    void fins(int threads) {
        const int R = 3;
        for (int round = 0; round < 3; ++round) {
            std::vector<int16_t> to(solid.size(), -1);
            parallel((int64_t)solid.size(), threads, [&](int64_t from, int64_t end) {
                std::vector<int> votes(n, 0), met;
                for (int64_t k = from; k < end; ++k) {
                    const size_t i = solid[k];
                    const int a = g.part[i];
                    bool border = false;
                    g.around(i, [&](size_t j) { border = border || (g.part[j] >= 0 && g.part[j] != a); });
                    if (!border) continue;
                    const int x = (int)(i % g.nx), y = (int)(i / g.nx % g.ny), z = (int)(i / g.nx / g.ny);
                    int all = 0;
                    for (int c = -R; c <= R; ++c) for (int b = -R; b <= R; ++b) for (int d = -R; d <= R; ++d) {
                        if (b * b + c * c + d * d > R * R + 1 || !g.in(x + d, y + b, z + c)) continue;
                        const int l = g.part[g.at(x + d, y + b, z + c)];
                        if (l < 0) continue;
                        if (!votes[l]++) met.push_back(l);
                        ++all;
                    }
                    int best = a;
                    for (int l : met) if (votes[l] > votes[best]) best = l;
                    if (best != a && votes[a] < 0.4 * all && votes[best] > 0.5 * all) to[k] = (int16_t)best;
                    for (int l : met) votes[l] = 0;
                    met.clear();
                }
            });
            for (size_t k = 0; k < solid.size(); ++k) if (to[k] >= 0) g.part[solid[k]] = to[k];
        }
        look();
    }
    // Joints inside the body pull straight, a little; what shows on the skin stays where it is.
    void flatten(int threads) {
        std::vector<uint8_t> deep(g.part.size(), 0), edge(g.part.size(), 0);
        for (size_t i : solid) { bool in = true; g.around(i, [&](size_t j) { in = in && g.part[j] >= 0; }); edge[i] = !in; }
        for (size_t i : solid) { bool in = !edge[i]; g.around(i, [&](size_t j) { in = in && !edge[j]; }); deep[i] = in; }
        std::vector<int> live;
        look();
        for (int a = 0; a < n; ++a) if (cells[a] > 0) live.push_back(a);
        const int R = 5;
        float kernel[2 * R + 1];
        for (int i = -R; i <= R; ++i) kernel[i + R] = (float)std::exp(-i * i / (2 * 2.2 * 2.2));
        std::vector<float> best(g.part.size());
        std::vector<int16_t> to(g.part.size());
        for (int round = 0; round < 8; ++round) {
            std::fill(best.begin(), best.end(), -1.0f);
            std::mutex m;
            std::atomic<size_t> next(0);
            parallel(std::min(threads, 8), std::min(threads, 8), [&](int64_t, int64_t) {
                for (size_t q; (q = next++) < live.size();) {
                    const int a = live[q];
                    int lo[3] = {g.nx, g.ny, g.nz}, hi[3] = {0, 0, 0};
                    for (size_t i : solid) if (g.part[i] == a) { const int c[3] = {(int)(i % g.nx), (int)(i / g.nx % g.ny), (int)(i / g.nx / g.ny)}; for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); } }
                    const int size[3] = {g.nx, g.ny, g.nz};
                    int w[3];
                    for (int k = 0; k < 3; ++k) { lo[k] = std::max(0, lo[k] - R); hi[k] = std::min(size[k] - 1, hi[k] + R); w[k] = hi[k] - lo[k] + 1; }
                    std::vector<float> v((size_t)w[0] * w[1] * w[2]), t(v.size());
                    for (int z = 0; z < w[2]; ++z) for (int y = 0; y < w[1]; ++y) for (int x = 0; x < w[0]; ++x) v[((size_t)z * w[1] + y) * w[0] + x] = g.part[g.at(x + lo[0], y + lo[1], z + lo[2])] == a;
                    const size_t stride[3] = {1, (size_t)w[0], (size_t)w[0] * w[1]};
                    for (int axis = 0; axis < 3; ++axis) {
                        for (int z = 0; z < w[2]; ++z) for (int y = 0; y < w[1]; ++y) for (int x = 0; x < w[0]; ++x) {
                            const int c = axis == 0 ? x : axis == 1 ? y : z;
                            const size_t at = ((size_t)z * w[1] + y) * w[0] + x;
                            float sum = 0;
                            for (int i = std::max(-R, -c); i <= std::min(R, w[axis] - 1 - c); ++i) sum += kernel[i + R] * v[at + (ptrdiff_t)stride[axis] * i];
                            t[at] = sum;
                        }
                        v.swap(t);
                    }
                    std::lock_guard<std::mutex> lock(m);
                    for (int z = 0; z < w[2]; ++z) for (int y = 0; y < w[1]; ++y) for (int x = 0; x < w[0]; ++x) {
                        const size_t i = g.at(x + lo[0], y + lo[1], z + lo[2]);
                        const float f = v[((size_t)z * w[1] + y) * w[0] + x];
                        if (deep[i] && f > best[i]) { best[i] = f; to[i] = (int16_t)a; }
                    }
                }
            });
            for (size_t i : solid) if (deep[i] && best[i] > 0) g.part[i] = to[i];
        }
    }
    // A joint whose edge on the skin nearly lies in a plane is made flat, edge and all: it prints on its own
    // foot. off: how far, in mm, the edge may move.
    int level(double off) {
        int done = 0;
        look();
        for (int a = 0; a < n; ++a) for (int b = a + 1; b < n; ++b) if (touch[a][b] >= 30) {
            std::vector<Vec> rim, all;
            for (size_t i : solid) if (g.part[i] == a) {
                bool skin = false; size_t other = 0;
                g.around(i, [&](size_t j) { if (g.part[j] == b) other = j; else if (g.part[j] < 0) skin = true; });
                if (!other) continue;
                const Vec c = (g.center(i) + g.center(other)) * 0.5;
                all.push_back(c);
                if (skin) rim.push_back(c);
            }
            if (rim.size() < 12) continue;
            Vec mid = {0, 0, 0};
            for (const Vec& p : rim) mid = mid + p * (1.0 / rim.size());
            // The normal: least spread, found by turning the joint's own direction toward it.
            Vec d = unit(facing[a][b]);
            double m[3][3] = {{0}};
            for (const Vec& p : rim) { const double q[3] = {p.x - mid.x, p.y - mid.y, p.z - mid.z}; for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) m[r][c] += q[r] * q[c]; }
            const double trace = m[0][0] + m[1][1] + m[2][2];
            for (int k = 0; k < 200; ++k) d = unit(Vec{trace * d.x - m[0][0] * d.x - m[0][1] * d.y - m[0][2] * d.z, trace * d.y - m[1][0] * d.x - m[1][1] * d.y - m[1][2] * d.z, trace * d.z - m[2][0] * d.x - m[2][1] * d.y - m[2][2] * d.z});
            if (dot(d, unit(facing[a][b])) < 0) d = d * -1;
            if (dot(d, unit(facing[a][b])) < 0.8) continue;
            std::vector<double> gap;
            double reach = 0, bulge = 0;
            for (const Vec& p : rim) gap.push_back(std::fabs(dot(p - mid, d)));
            for (const Vec& p : all) { reach = std::max(reach, length(p - mid)); bulge = std::max(bulge, std::fabs(dot(p - mid, d))); }
            std::nth_element(gap.begin(), gap.begin() + gap.size() * 9 / 10, gap.end());
            if (gap[gap.size() * 9 / 10] > off) continue;
            if (all.size() * g.h * g.h < 0.3 * M_PI * reach * reach) continue;   // a strip, not a cut through a body
            std::vector<size_t> change;
            for (size_t i : solid) if (g.part[i] == a || g.part[i] == b) {
                const Vec p = g.center(i) - mid;
                const double t = dot(p, d);
                if (std::fabs(t) < bulge + g.h && length(p - d * t) < reach + g.h && g.part[i] != (t > 0 ? a : b)) change.push_back(i);
            }
            if (change.size() > 0.12 * std::min(cells[a], cells[b])) continue;
            for (size_t i : change) g.part[i] = (int16_t)(g.part[i] == a ? b : a);
            ++done;
        }
        return done;
    }
    // Pieces the painter gave a colour of their own: the colour's number plus one, 0 for the others. Small is no
    // reason to join them, and those of one colour count as one thing: three spears on a back are "the spears".
    std::vector<int> keep;
    void shrink(double leastMm3, double leastLong, int most) {
        for (;;) {
            look();
            const auto kept = [&](int a) { return (size_t)a < keep.size() ? keep[a] : 0; };
            int worst = -1, least = -1, pieces = 0, count = 0;
            std::vector<int> of;   // how many kept pieces each colour has
            for (int a = 0; a < n; ++a) if (cells[a] > 0) { ++pieces; if (kept(a)) { if ((int)of.size() <= kept(a)) of.resize(kept(a) + 1, 0); if (!of[kept(a)]++) ++count; } else ++count; }
            for (int a = 0; a < n; ++a) if (cells[a] > 0 && closest(a) >= 0) {
                if (worst < 0 || cells[a] < cells[worst]) worst = a;
                if (!kept(a) && (least < 0 || cells[a] < cells[least])) least = a;
            }
            if (worst < 0 || pieces <= 1) return;
            bool small = cells[worst] * g.h * g.h * g.h < leastMm3 / 30;   // too little to hold, named or not
            if (count > most) small = true;   // the smallest goes first, as it always did
            if (!small && least >= 0 && cells[least] * g.h * g.h * g.h < leastMm3) { worst = least; small = true; }
            for (int a = 0; a < n && !small; ++a) if (cells[a] > 0 && closest(a) >= 0) {
                Vec lo = {1e30, 1e30, 1e30}, hi = {-1e30, -1e30, -1e30};
                for (size_t i : solid) if (g.part[i] == a) { const Vec c = g.center(i); lo = {std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z)}; hi = {std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z)}; }
                if (length(hi - lo) < leastLong) { worst = a; small = true; }
            }
            if (!small) return;
            join(worst, closest(worst));
        }
    }
    // A long thin thing held in the middle by another part, a spear in a fist, is one thing: two kept pieces of one
    // colour that lie on one line take the cells between them, and what held them gets a hole. rod: the line of
    // such a piece, the only way it comes out; ring: the line of the rod a piece is around, along which it comes off
    // when the rod is what stays.
    std::vector<Vec> rod, ring;
    int thread() {
        rod.assign(n, Vec{0, 0, 0});
        ring.assign(n, Vec{0, 0, 0});
        int done = 0;
        for (bool again = true; again;) {
            again = false;
            look();
            struct Line { Vec mid, d; double lo, hi, wide; bool is; std::vector<Vec> at; };
            std::vector<Line> line(n);
            for (size_t i : solid) { const int a = g.part[i]; line[a].at.push_back(g.center(i)); }   // named or not: the line says it
            for (int a = 0; a < n; ++a) {
                Line& l = line[a];
                l.is = false;
                if (l.at.size() < 12) continue;
                l.mid = Vec{0, 0, 0};
                for (const Vec& q : l.at) l.mid = l.mid + q * (1.0 / l.at.size());
                double m[3][3] = {{0}};
                for (const Vec& q : l.at) { const double v[3] = {q.x - l.mid.x, q.y - l.mid.y, q.z - l.mid.z}; for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) m[r][c] += v[r] * v[c]; }
                Vec d = unit(Vec{1, 0.7, 0.4});
                for (int k = 0; k < 60; ++k) d = unit(Vec{m[0][0] * d.x + m[0][1] * d.y + m[0][2] * d.z, m[1][0] * d.x + m[1][1] * d.y + m[1][2] * d.z, m[2][0] * d.x + m[2][1] * d.y + m[2][2] * d.z});
                l.d = d; l.lo = 1e30; l.hi = -1e30;
                double off = 0;
                for (const Vec& q : l.at) { const double t = dot(q - l.mid, d); l.lo = std::min(l.lo, t); l.hi = std::max(l.hi, t); off += dot(q - l.mid, q - l.mid) - t * t; }
                l.wide = 2 * std::sqrt(std::max(0.0, off / l.at.size()));
                l.is = l.hi - l.lo > 4 * l.wide && l.hi - l.lo > 10 * g.h;
            }
            for (int a = 0; a < n && !again; ++a) for (int b = a + 1; b < n && !again; ++b) {
                const Line& x = line[a]; const Line& y = line[b];
                if (!x.is || !y.is || x.wide > 2.5 * y.wide || y.wide > 2.5 * x.wide) continue;
                Vec d = unit(y.mid - x.mid);
                if (std::fabs(dot(d, x.d)) < 0.97 || std::fabs(dot(d, y.d)) < 0.97) continue;   // each lies along the line between them
                // Where one ends and the other begins, along that line from the first one's middle.
                double end = -1e30, begin = 1e30;
                for (const Vec& q : x.at) end = std::max(end, dot(q - x.mid, d));
                for (const Vec& q : y.at) begin = std::min(begin, dot(q - x.mid, d));
                const double gap = begin - end, both = (x.hi - x.lo) + (y.hi - y.lo);
                if (gap < -2 * g.h || gap > 0.35 * both) continue;
                // The line itself, from the shaft on both sides of the gap: a blade at one end pulls a middle off it.
                Line z;
                {
                    std::vector<Vec> near;
                    for (const Vec& q : x.at) if (dot(q - x.mid, d) > end - 0.4 * (x.hi - x.lo)) near.push_back(q);
                    for (const Vec& q : y.at) if (dot(q - x.mid, d) < begin + 0.4 * (y.hi - y.lo)) near.push_back(q);
                    z.mid = Vec{0, 0, 0};
                    for (const Vec& q : near) z.mid = z.mid + q * (1.0 / near.size());
                    double m[3][3] = {{0}};
                    for (const Vec& q : near) { const double v[3] = {q.x - z.mid.x, q.y - z.mid.y, q.z - z.mid.z}; for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) m[r][c] += v[r] * v[c]; }
                    Vec e = d;
                    for (int k = 0; k < 60; ++k) e = unit(Vec{m[0][0] * e.x + m[0][1] * e.y + m[0][2] * e.z, m[1][0] * e.x + m[1][1] * e.y + m[1][2] * e.z, m[2][0] * e.x + m[2][1] * e.y + m[2][2] * e.z});
                    if (dot(e, d) < 0.97) continue;
                    end += dot(x.mid - z.mid, d); begin += dot(x.mid - z.mid, d);
                    d = e;
                }
                const Line& from = z;
                // How thick it is where it goes in and comes out. Only a thing far longer than thick is taken for one:
                // two arms held out, or two horns, also lie on one line, and a body is no fist.
                std::vector<double> off;
                for (const Vec& q : x.at) { const double t = dot(q - from.mid, d); if (t > end - 8 * g.h) off.push_back(length(q - from.mid - d * t)); }
                for (const Vec& q : y.at) { const double t = dot(q - from.mid, d); if (t < begin + 8 * g.h) off.push_back(length(q - from.mid - d * t)); }
                if (off.empty()) continue;
                std::nth_element(off.begin(), off.begin() + off.size() / 2, off.end());
                const double thick = 2 * std::max(0.6 * g.h, 1.41 * off[off.size() / 2]);   // the middle cell of a round rod is at 0.71 of its radius
                if (both + gap < 20 * thick) continue;
                // Something must hold it there, air between two things in a row is no fist, and what holds it wraps
                // around it: from the line it is not far to the air.
                const Vec u = unit(cross(d, std::fabs(d.z) < 0.9 ? Vec{0, 0, 1} : Vec{1, 0, 0})), w = cross(d, u);
                int in = 0, all = 0;
                std::vector<double> deep;
                for (double t = end; t <= begin; t += 0.5 * g.h) {
                    const Vec at = from.mid + d * t;
                    ++all;
                    if (g.find(at) < 0) continue;
                    ++in;
                    double least = 1e30;
                    for (int k = 0; k < 8; ++k) {
                        const Vec side = u * std::cos(k * M_PI / 4) + w * std::sin(k * M_PI / 4);
                        double far = 0.5 * g.h;
                        while (far < 4 * thick && g.find(at + side * far) >= 0) far += 0.5 * g.h;
                        least = std::min(least, far);
                    }
                    deep.push_back(least);
                }
                if (all > 0 && in < 0.6 * all) continue;
                if (!deep.empty()) { std::nth_element(deep.begin(), deep.begin() + deep.size() / 2, deep.end()); if (deep[deep.size() / 2] > 2 * thick + g.h) continue; }
                // The thinner side goes through: the hole is its shadow along the line, rings and knobs included, so
                // that nothing of it is shaved off on the way. Put together, the outside is as it was.
                const auto reach = [&](const std::vector<Vec>& at) { double far = 0; for (const Vec& q : at) { const Vec o = q - from.mid; far = std::max(far, length(o - d * dot(o, d))); } return far; };
                const bool first = reach(x.at) <= reach(y.at);   // the first one passes through, the other leads the way out
                std::set<std::pair<int, int>> shadow;
                for (const Vec& q : first ? x.at : y.at) {
                    const Vec o = q - from.mid;
                    const int cu = (int)std::floor(dot(o, u) / g.h), cw = (int)std::floor(dot(o, w) / g.h);
                    for (int du = -1; du <= 1; ++du) for (int dw = -1; dw <= 1; ++dw) shadow.insert({cu + du, cw + dw});
                }
                std::vector<size_t> take;
                const double more = std::max(6 * g.h, 0.5 * gap);   // fingers reach along the shaft on both sides
                for (size_t i : solid) if (g.part[i] != a && g.part[i] != b) {
                    const Vec q = g.center(i) - from.mid;
                    const double t = dot(q, d);
                    if (t > end - more && t < begin + more && shadow.count({(int)std::floor(dot(q, u) / g.h), (int)std::floor(dot(q, w) / g.h)})) take.push_back(i);
                }
                for (size_t i : take) { ring[g.part[i]] = d; g.part[i] = (int16_t)a; }
                for (size_t i : solid) if (g.part[i] == b) g.part[i] = (int16_t)a;
                for (int& t : into) if (t == b) t = a;
                rod[a] = first ? d : d * -1; rod[b] = Vec{0, 0, 0};
                std::printf("      one long thing of two: pieces %d and %d, %.1f mm thick and %.0f mm long, through what holds it for %.1f mm\n", a, b, thick, both + gap, std::max(0.0, gap));
                ++done; again = true;
            }
        }
        look();
        return done;
    }
    // The pieces of `set` that hang together with its first one.
    std::vector<int> bodyOf(const std::vector<int>& set) const {
        std::vector<int> seen(1, set[0]);
        for (size_t k = 0; k < seen.size(); ++k) for (int b : set) if (touch[seen[k]][b] >= 6 && std::find(seen.begin(), seen.end(), b) == seen.end()) seen.push_back(b);
        return seen;
    }
    bool whole(const std::vector<int>& set) const { return set.empty() || bodyOf(set).size() == set.size(); }

    struct Column { float top = -1e30f, second = -1e30f; int part = -1; };
    void columns(Vec d, const std::vector<uint8_t>& here, std::vector<Column>& c, Vec& u, Vec& w, int& side) const {
        u = unit(cross(d, std::fabs(d.z) < 0.9 ? Vec{0, 0, 1} : Vec{1, 0, 0})); w = cross(d, u);
        side = (int)std::ceil(std::sqrt((double)g.nx * g.nx + (double)g.ny * g.ny + (double)g.nz * g.nz)) + 4;
        c.assign((size_t)side * side, Column());
        for (size_t i : solid) if (here[g.part[i]]) {
            const Vec p = g.center(i) - g.center(0);
            const float t = (float)(dot(p, d) / g.h);
            const double a = dot(p, u) / g.h + side / 2.0, b = dot(p, w) / g.h + side / 2.0;
            const size_t k = column(a, b, side);
            Column& q = c[k];
            if (g.part[i] == q.part) q.top = std::max(q.top, t);
            else if (t > q.top) { q.second = q.top; q.top = t; q.part = g.part[i]; }
            else q.second = std::max(q.second, t);
        }
    }
    static size_t column(double a, double b, int side) { return (size_t)std::min(side - 1, std::max(0, (int)b)) * side + std::min(side - 1, std::max(0, (int)a)); }
    static bool caught(const Column& q, int part, float t) { return (q.part == part ? q.second : q.top) > t + 1.6f; }

    std::vector<Step> takeApart(double mayGive) {
        std::vector<Step> out;
        std::vector<Vec> ways;
        for (int x = -2; x <= 2; ++x) for (int y = -2; y <= 2; ++y) for (int z = -2; z <= 2; ++z) if (std::max({std::abs(x), std::abs(y), std::abs(z)}) == 2) ways.push_back(unit(Vec{(double)x, (double)y, (double)z}));
        look();
        for (;;) {
            std::vector<int> set, alive;
            int root = -1;
            for (int a = 0; a < n; ++a) if (cells[a] > 0 && std::find_if(out.begin(), out.end(), [&](const Step& s) { return s.part == a; }) == out.end()) alive.push_back(a);
            // A picture can hold two figures side by side: each is taken apart on its own.
            while (!alive.empty() && set.size() < 2) {
                set = bodyOf(alive);
                alive.erase(std::remove_if(alive.begin(), alive.end(), [&](int a) { return std::find(set.begin(), set.end(), a) != set.end(); }), alive.end());
            }
            if (set.size() < 2) return out;
            for (int a : set) if (root < 0 || cells[a] > cells[root]) root = a;
            lost = root;
            std::vector<uint8_t> here(n, 0);
            for (int a : set) here[a] = 1;
            std::vector<uint8_t> free(n, 0);
            std::vector<Vec> normal(n, Vec{0, 0, 0});
            for (int a : set) if (a != root) {
                std::vector<int> rest;
                int main = -1;   // the piece it mostly sits on says which way it should go in
                for (int b : set) if (b != a) { rest.push_back(b); if (main < 0 || touch[a][b] > touch[a][main]) main = b; }
                free[a] = whole(rest);
                normal[a] = unit(facing[a][main]);
            }
            std::vector<Vec> tries = ways;
            for (int a : set) if (free[a] && length(normal[a]) > 0.5) tries.push_back(normal[a]);
            const auto through = [&](int a) { return (size_t)a < rod.size() && length(rod[a]) > 0.5; };
            const auto around = [&](int a) { return (size_t)a < ring.size() && length(ring[a]) > 0.5; };
            for (int a : set) if (free[a] && through(a)) tries.push_back(rod[a]);
            for (int a : set) if (free[a] && around(a)) { tries.push_back(ring[a]); tries.push_back(ring[a] * -1); }
            std::vector<std::vector<double>> stuck(tries.size(), std::vector<double>(n, 0));
            const int threads = std::max(1, (int)std::thread::hardware_concurrency() / 2);
            parallel((int64_t)tries.size(), std::min(threads, 8), [&](int64_t from, int64_t to) {
                std::vector<Column> c;
                for (int64_t k = from; k < to; ++k) {
                    Vec u, w; int side;
                    columns(tries[k], here, c, u, w, side);
                    for (size_t i : solid) if (here[g.part[i]]) {
                        const Vec p = g.center(i) - g.center(0);
                        if (caught(c[column(dot(p, u) / g.h + side / 2.0, dot(p, w) / g.h + side / 2.0, side)], g.part[i], (float)(dot(p, tries[k]) / g.h))) ++stuck[k][g.part[i]];
                    }
                }
            });
            int best = -1; size_t way = 0; double least = 1e30, held = 1;
            for (int a : set) if (free[a]) for (size_t k = 0; k < tries.size(); ++k) {
                const double b = stuck[k][a] / cells[a], along = through(a) ? (dot(tries[k], rod[a]) > 0.9999 ? 1.0 : 0.0) : around(a) && std::fabs(dot(tries[k], ring[a])) > 0.9999 ? 1.0 : dot(tries[k], normal[a]);   // a rod comes out along itself only, and what is around one may come off along it
                if (along < 0.3) continue;   // it would scrape along the joint, and no pin would hold
                const double score = (b > mayGive ? 10 + 10 * b : b) + 0.3 * (1 - along) + 0.05 * cells[a] / cells[root] - (through(a) ? 0.5 : 0);   // a rod first, before what holds it
                if (score < least) { least = score; best = a; way = k; held = b; }
            }
            if (best < 0 || held > mayGive) {   // nothing slides out: the worst case is a piece to paint in place
                int worst = best;
                if (worst < 0) for (int a : set) if (a != root && (worst < 0 || cells[a] < cells[worst])) worst = a;
                int to = -1;
                for (int b : set) if (b != worst && touch[worst][b] > 0 && (to < 0 || bond(worst, b) > bond(worst, to))) to = b;
                if (to < 0) to = root;
                std::printf("[split] piece %d cannot slide out (%.0f%% caught); it stays with %d\n", worst, held * 100, to);
                join(worst, to);
                continue;
            }
            const Vec d = tries[way];
            std::vector<Column> c;
            Vec u, w; int side;
            columns(d, here, c, u, w, side);
            std::vector<size_t> loose;
            for (size_t i : solid) if (g.part[i] == best) {
                const Vec p = g.center(i) - g.center(0);
                if (caught(c[column(dot(p, u) / g.h + side / 2.0, dot(p, w) / g.h + side / 2.0, side)], best, (float)(dot(p, d) / g.h))) loose.push_back(i);
            }
            for (size_t i : loose) g.part[i] = -3;
            give(loose, [&](int b) { return b != best && here[b]; });
            // What came loose from the piece's own body goes the same way.
            std::vector<size_t> crumbs = scraps(best);
            for (size_t i : crumbs) g.part[i] = -3;
            give(crumbs, [&](int b) { return b != best && here[b]; });
            look();
            std::printf("[split] piece %d slides out toward %.2f %.2f %.2f, %.1f%% given away\n", best, d.x, d.y, d.z, 100.0 * (loose.size() + crumbs.size()) / std::max(1.0, cells[best]));
            out.push_back({best, d});
        }
    }
    std::vector<size_t> scraps(int a) const {
        std::vector<uint8_t> seen(g.part.size(), 0);
        std::vector<size_t> all, big, stack, body;
        for (size_t i : solid) if (g.part[i] == a && !seen[i]) {
            body.clear(); stack.assign(1, i); seen[i] = 1;
            while (!stack.empty()) { const size_t c = stack.back(); stack.pop_back(); body.push_back(c); g.around(c, [&](size_t j) { if (!seen[j] && g.part[j] == a) { seen[j] = 1; stack.push_back(j); } }); }
            if (body.size() > big.size()) body.swap(big);
            all.insert(all.end(), body.begin(), body.end());
        }
        return all;
    }
};

}  // namespace split
