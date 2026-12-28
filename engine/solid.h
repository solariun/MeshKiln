// MeshKiln - one solid body from a thin, leaky skin. SPDX-License-Identifier: MIT
//
// The networks decode a surface, not a volume, and the engine's own remesh wraps that skin on
// both sides: the result is closed, yet hollow, with walls half a millimetre thick on a 100 mm
// figure. Here the inside is found first, and only the outer boundary is meshed:
//   1. distance to the skin on a grid; nodes closer than one cell are "wall"
//   2. flood from outside. If the inside leaks out through gaps, thicken the wall step by step
//      until it holds, then let the outside grow back by as much, so real hollows stay open
//   3. everything not outside is solid, and is meshed with marching tetrahedra (always closed and two-sided)
//   4. parts of real size that do not touch the body (a wheel in its arch) are joined to it with a short
//      rod, because a print of loose parts falls apart; crumbs are removed
//   5. pull the vertices back onto the skin, which restores sharp detail
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "threads.h"
#include "tri_bvh.h"

namespace mk {

template <class F> void parallel(int64_t n, F f) {
    const int nt = trellis::cores();
    std::vector<std::thread> t;
    for (int i = 0; i < nt; ++i) t.emplace_back([=]() { f(n * i / nt, n * (i + 1) / nt); });
    for (auto& x : t) x.join();
}

// A loose part is no crumb when it is this long, as a share of the whole, and has this share of the body.
const double kLong = 0.08, kBulk = 0.003;

// Works on a grid where 1 is air and 0 is solid. Parts under `drop` of the body's size go, unless they are of real
// size; those are joined over a gap of up to `reach` cells with a rod of `radius` cells. Farther ones stay apart.
inline void joinLoose(std::vector<uint8_t>& out, int64_t X, int64_t Y, int64_t Z, double drop, int reach, double radius) {
    const int64_t sx = Y * Z, sy = Z, N = X * Y * Z, side[6] = {sx, -sx, sy, -sy, 1, -1};
    std::vector<int64_t> near;   // the edges of the tetrahedra, both ways: what they connect is one piece
    for (int b = 1; b < 8; ++b) { const int64_t d = ((b & 1) ? sx : 0) + ((b & 2) ? sy : 0) + ((b & 4) ? 1 : 0); near.push_back(d); near.push_back(-d); }
    struct Part { int64_t seed, cells, lo[3], hi[3]; };
    std::vector<int64_t> q;
    // Turns a whole piece from one value into another; the rim of the grid is air, so nothing runs off it.
    auto paint = [&](int64_t seed, uint8_t from, uint8_t to, Part* p) {
        q.assign(1, seed); out[(size_t)seed] = to;
        while (!q.empty()) {
            const int64_t i = q.back(); q.pop_back();
            if (p) {
                const int64_t at[3] = {i / sx, i % sx / sy, i % sy};
                ++p->cells;
                for (int k = 0; k < 3; ++k) { p->lo[k] = std::min(p->lo[k], at[k]); p->hi[k] = std::max(p->hi[k], at[k]); }
            }
            for (size_t d = 0; d < near.size(); ++d) { const int64_t j = i + near[d]; if (out[(size_t)j] == from) { out[(size_t)j] = to; q.push_back(j); } }
        }
    };
    std::vector<Part> parts;   // 2 = solid, not decided yet
    for (int64_t i = 0; i < N; ++i) if (!out[(size_t)i]) { Part p = {i, 0, {X, Y, Z}, {0, 0, 0}}; paint(i, 0, 2, &p); parts.push_back(p); }
    if (parts.empty()) return;
    std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.cells > b.cells; });
    auto length = [](const Part& p) { double s = 0; for (int k = 0; k < 3; ++k) s += (double)(p.hi[k] - p.lo[k]) * (double)(p.hi[k] - p.lo[k]); return std::sqrt(s); };
    const Part body = parts[0];
    paint(body.seed, 2, 0, nullptr);
    std::vector<Part> loose;
    int gone = 0, joined = 0, apart = 0;
    for (size_t n = 1; n < parts.size(); ++n) {
        const Part& p = parts[n];
        if ((double)p.cells >= kBulk * (double)body.cells && length(p) >= kLong * length(body)) loose.push_back(p);
        else if ((double)p.cells < drop * (double)body.cells) { paint(p.seed, 2, 1, nullptr); ++gone; }
        else paint(p.seed, 2, 0, nullptr);
    }
    // A part may reach the body only by way of another one, so go round until nothing changes.
    for (bool again = true; again;) {
        again = false;
        for (size_t n = 0; n < loose.size(); ++n) {
            // Outwards from the part through the air (3 = seen), until the body is met.
            std::vector<std::pair<int64_t, int64_t>> ring, next;   // where, and from which cell of the part
            std::vector<int64_t> seen;
            const Part p = loose[n];
            for (int64_t x = p.lo[0]; x <= p.hi[0]; ++x) for (int64_t y = p.lo[1]; y <= p.hi[1]; ++y) for (int64_t z = p.lo[2]; z <= p.hi[2]; ++z) {
                const int64_t i = x * sx + y * sy + z;
                if (out[(size_t)i] == 2) for (int d = 0; d < 6; ++d) if (out[(size_t)(i + side[d])] == 1) { ring.push_back(std::make_pair(i, i)); break; }
            }
            // The box may hold cells of another loose part; only this one's count.
            paint(p.seed, 2, 4, nullptr);
            size_t keep = 0;
            for (size_t r = 0; r < ring.size(); ++r) if (out[(size_t)ring[r].first] == 4) ring[keep++] = ring[r];
            ring.resize(keep);
            int64_t from = -1, to = -1;
            double best = 1e30;
            // First like an axle: from its middle along its shortest side, where the part itself hides the rod.
            int64_t mid[3], far[3] = {0, 1, 2};
            for (int k = 0; k < 3; ++k) mid[k] = (p.lo[k] + p.hi[k]) / 2;
            std::sort(far, far + 3, [&](int64_t a, int64_t b) { return p.hi[a] - p.lo[a] < p.hi[b] - p.lo[b]; });
            const int64_t one[3] = {sx, sy, 1}, most[3] = {X, Y, Z};
            for (int k = 0; k < 2 && from < 0; ++k) for (int64_t sign = -1; sign <= 1; sign += 2) {
                int64_t at = mid[far[k]], i = mid[0] * sx + mid[1] * sy + mid[2], last = -1;
                for (int gap = 0; at > 0 && at < most[far[k]] - 1 && gap <= 2 * reach; at += sign, i += sign * one[far[k]]) {
                    if (out[(size_t)i] == 4) { last = i; gap = 0; }
                    else if (last < 0) continue;
                    else if (out[(size_t)i] == 0) { if ((double)gap * gap < best) { best = (double)gap * gap; from = last; to = i; } break; }
                    else if (out[(size_t)i] == 1) ++gap;
                    else break;
                }
            }
            // Else where it is nearest.
            for (int step = 0; step <= reach && from < 0 && !ring.empty(); ++step) {
                next.clear();
                for (size_t r = 0; r < ring.size(); ++r) for (int d = 0; d < 6; ++d) {
                    const int64_t j = ring[r].first + side[d], x = j / sx, y = j % sx / sy, z = j % sy;
                    if (out[(size_t)j] == 0) {
                        const int64_t o = ring[r].second;
                        const double a = (double)(x - o / sx), b = (double)(y - o % sx / sy), c = (double)(z - o % sy), l = a * a + b * b + c * c;
                        if (l < best) { best = l; from = o; to = j; }
                    } else if (out[(size_t)j] == 1 && x > 0 && y > 0 && z > 0 && x < X - 1 && y < Y - 1 && z < Z - 1) {
                        out[(size_t)j] = 3; seen.push_back(j); next.push_back(std::make_pair(j, ring[r].second));
                    }
                }
                ring.swap(next);
            }
            for (size_t i = 0; i < seen.size(); ++i) out[(size_t)seen[i]] = 1;
            if (from < 0) { paint(p.seed, 4, 2, nullptr); continue; }
            paint(p.seed, 4, 0, nullptr);
            // The rod, a little into both, so that it holds.
            const double a[3] = {(double)(from / sx), (double)(from % sx / sy), (double)(from % sy)}, b[3] = {(double)(to / sx), (double)(to % sx / sy), (double)(to % sy)};
            const double l = std::max(1.0, std::sqrt(best)), u[3] = {(b[0] - a[0]) / l, (b[1] - a[1]) / l, (b[2] - a[2]) / l}, more = 0.5 * radius;
            const int64_t w = (int64_t)std::ceil(radius + more) + 1, size[3] = {X, Y, Z};
            int64_t s[3], e[3];
            for (int k = 0; k < 3; ++k) { s[k] = std::max((int64_t)1, (int64_t)std::min(a[k], b[k]) - w); e[k] = std::min(size[k] - 2, (int64_t)std::max(a[k], b[k]) + w); }
            for (int64_t x = s[0]; x <= e[0]; ++x) for (int64_t y = s[1]; y <= e[1]; ++y) for (int64_t z = s[2]; z <= e[2]; ++z) {
                const double c[3] = {(double)x - a[0], (double)y - a[1], (double)z - a[2]}, t = c[0] * u[0] + c[1] * u[1] + c[2] * u[2];
                const double r2 = c[0] * c[0] + c[1] * c[1] + c[2] * c[2] - t * t;
                uint8_t& o = out[(size_t)(x * sx + y * sy + z)];
                if (t >= -more && t <= l + more && r2 <= radius * radius && o == 1) o = 0;
            }
            std::printf("      joined a loose part of %.1f%% over a gap of %.0f cells\n", 100.0 * (double)p.cells / (double)body.cells, l);
            loose.erase(loose.begin() + (long)n);
            ++joined; again = true;
            break;
        }
    }
    for (size_t n = 0; n < loose.size(); ++n) { if (out[(size_t)loose[n].seed] == 2) paint(loose[n].seed, 2, 0, nullptr); ++apart; }
    std::printf("      loose parts: %d joined, %d left apart, %d crumbs removed\n", joined, apart, gone);
}

// Without a grid, for a skin that is kept as it came: only the crumbs go.
inline int dropCrumbs(const std::vector<float>& V, std::vector<int32_t>& F, double drop) {
    std::vector<int32_t> up(V.size() / 3);
    for (size_t i = 0; i < up.size(); ++i) up[i] = (int32_t)i;
    auto find = [&](int32_t x) { while (up[(size_t)x] != x) { up[(size_t)x] = up[(size_t)up[(size_t)x]]; x = up[(size_t)x]; } return x; };
    for (size_t i = 0; i + 2 < F.size(); i += 3) { up[(size_t)find(F[i + 1])] = find(F[i]); up[(size_t)find(F[i + 2])] = find(F[i]); }
    struct Part { int64_t faces; float lo[3], hi[3]; };
    std::unordered_map<int32_t, Part> parts;
    for (size_t i = 0; i < F.size(); i += 3) {
        const Part none = {0, {1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}};
        Part& p = parts.emplace(find(F[i]), none).first->second;
        ++p.faces;
        for (int c = 0; c < 3; ++c) for (int k = 0; k < 3; ++k) { const float x = V[3 * (size_t)F[i + (size_t)c] + (size_t)k]; p.lo[k] = std::min(p.lo[k], x); p.hi[k] = std::max(p.hi[k], x); }
    }
    auto length = [](const Part& p) { return std::sqrt(std::pow(p.hi[0] - p.lo[0], 2.0) + std::pow(p.hi[1] - p.lo[1], 2.0) + std::pow(p.hi[2] - p.lo[2], 2.0)); };
    const Part* body = nullptr;
    for (const auto& p : parts) if (!body || p.second.faces > body->faces) body = &p.second;
    if (!body) return 0;
    auto crumb = [&](const Part& p) { return (double)p.faces < drop * (double)body->faces && !((double)p.faces >= kBulk * (double)body->faces && length(p) >= kLong * length(*body)); };
    int gone = 0;
    for (const auto& p : parts) gone += crumb(p.second);
    size_t w = 0;
    for (size_t i = 0; i < F.size(); i += 3) if (!crumb(parts.at(find(F[i])))) for (int c = 0; c < 3; ++c) F[w++] = F[i + (size_t)c];
    F.resize(w);
    return gone;
}

// verts/faces: the skin. maxGap: widest leak, in cells, that may be closed. False if there is nothing.
// up: the axis that points away from the bed (0, 1 or 2), or -1. A skin that is open, as a bust cut off at the chest or at an
// arm is, has no inside for the outside to stay out of, and only its wall would be left. Such a model is filled by count
// (see "Inside by count" below), and with `up` given one that is open underneath is closed flat where it stands: the bed counts
// as a wall when that finds half as much inside again. A model that is closed already comes out as before, and a hollow with
// walls of its own, a bowl or a mouth, stays a hollow.
inline bool solidify(const std::vector<float>& V, const std::vector<int32_t>& F, int cells, int maxGap, double drop,
                     std::vector<float>& outV, std::vector<int32_t>& outF, int up = -1) {
    if (F.empty()) return false;
    const trellis::TriBvh bvh = trellis::TriBvh::build(V.data(), (int64_t)V.size() / 3, F.data(), (int64_t)F.size() / 3);
    const int steps = std::max(1, (maxGap + 1) / 2);
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t i = 0; i < V.size(); ++i) { lo[i % 3] = std::min(lo[i % 3], V[i]); hi[i % 3] = std::max(hi[i % 3], V[i]); }
    const float h = 1.0f / (float)cells, eps = h;
    int64_t n[3];
    for (int k = 0; k < 3; ++k) { lo[k] -= (float)(steps + 4) * h; n[k] = (int64_t)std::ceil((hi[k] - lo[k]) / h) + steps + 5; }
    const int64_t X = n[0], Y = n[1], Z = n[2], N = X * Y * Z, sx = Y * Z, sy = Z;

    // Distance in 1/127 cells, up to two cells; 255 = farther.
    std::vector<std::atomic<uint8_t>> mark((size_t)N);
    parallel(N, [&](int64_t b, int64_t e) { for (int64_t i = b; i < e; ++i) mark[(size_t)i].store(0, std::memory_order_relaxed); });
    parallel((int64_t)F.size() / 3, [&](int64_t b, int64_t e) {
        for (int64_t f = b; f < e; ++f) {
            int64_t a[3], z[3];
            for (int k = 0; k < 3; ++k) {
                const float p = V[3 * F[3 * f] + k], q = V[3 * F[3 * f + 1] + k], r = V[3 * F[3 * f + 2] + k];
                a[k] = (int64_t)std::floor((std::min(p, std::min(q, r)) - lo[k]) / h) - 1;
                z[k] = (int64_t)std::ceil((std::max(p, std::max(q, r)) - lo[k]) / h) + 1;
            }
            for (int64_t x = a[0]; x <= z[0]; ++x) for (int64_t y = a[1]; y <= z[1]; ++y) for (int64_t w = a[2]; w <= z[2]; ++w)
                mark[(size_t)(x * sx + y * sy + w)].store(1, std::memory_order_relaxed);
        }
    });
    std::vector<uint8_t> dist((size_t)N, 255), layer((size_t)N, 255);
    parallel(X, [&](int64_t b, int64_t e) {
        for (int64_t x = b; x < e; ++x) for (int64_t y = 0; y < Y; ++y) for (int64_t z = 0; z < Z; ++z) {
            const int64_t i = x * sx + y * sy + z;
            if (!mark[(size_t)i].load(std::memory_order_relaxed)) continue;
            const float p[3] = {lo[0] + (float)x * h, lo[1] + (float)y * h, lo[2] + (float)z * h};
            const trellis::TriBvh::Hit t = bvh.closest(p, 2 * h);
            if (t.face >= 0) dist[(size_t)i] = (uint8_t)std::min(254.0f, std::sqrt(t.dist2) / h * 127.0f);
        }
    });
    std::vector<std::atomic<uint8_t>>().swap(mark);

    // Rings around the wall; ring k is k cells out. The grid's rim is never reached.
    std::vector<int64_t> ring, next;
    for (int64_t i = 0; i < N; ++i) if (dist[(size_t)i] <= 127) { layer[(size_t)i] = 0; ring.push_back(i); }
    for (int k = 1; k <= steps; ++k) {
        next.clear();
        for (size_t r = 0; r < ring.size(); ++r)
            for (int64_t dx = -1; dx <= 1; ++dx) for (int64_t dy = -1; dy <= 1; ++dy) for (int64_t dz = -1; dz <= 1; ++dz) {
                if ((k & 1) && dx * dx + dy * dy + dz * dz != 1) continue;   // alternate 6 and 26: nearly round
                const int64_t j = ring[r] + dx * sx + dy * sy + dz;
                if (layer[(size_t)j] == 255) { layer[(size_t)j] = (uint8_t)k; next.push_back(j); }
            }
        ring.swap(next);
    }

    // Inside by count. A line from a node out of the grid crosses the skin an odd number of times when the node is inside, and
    // an even number when it is outside, also in a hollow of a model with thick walls: a mouth, a bowl. Where the skin is open
    // (an arm or a body cut off at the edge of the picture, a sleeve with nothing in it) the lines through the opening say
    // "outside" and the others still say "inside". Six lines along the axes vote, and four make a node inside: a lid then
    // lies where the opening is, and what the outside could reach through it is filled all the same. With `up` given, a line
    // down that meets nothing ends on the bed and counts as crossed once.
    const uint8_t enough = 4;
    const int64_t side[6] = {sx, -sx, sy, -sy, 1, -1};
    std::vector<uint8_t> vote((size_t)N, 0), out((size_t)N, 0);
    int64_t counted = 0;
    if (X < 8192 && Y < 8192 && Z < 8192) {
        const double off[2] = {0.00137, 0.00291};   // beside the nodes, so that no line runs along an edge of the skin
        const int64_t stride[3] = {sx, sy, 1};
        for (int a = 0; a < 3; ++a) {
            const int u = a == 0 ? 1 : 0, v = a == 2 ? 1 : 2;
            std::vector<uint64_t> hits;   // column * 8192 + the first node past the crossing
            std::mutex lock;
            parallel((int64_t)F.size() / 3, [&](int64_t b, int64_t e) {
                std::vector<uint64_t> mine;
                for (int64_t f = b; f < e; ++f) {
                    const int32_t* t = &F[(size_t)(3 * f)];
                    double p[3][3];
                    for (int c = 0; c < 3; ++c) for (int k = 0; k < 3; ++k) p[c][k] = ((double)V[(size_t)(3 * t[c] + k)] - (double)lo[k]) / (double)h;
                    const double area = (p[1][u] - p[0][u]) * (p[2][v] - p[0][v]) - (p[1][v] - p[0][v]) * (p[2][u] - p[0][u]);
                    if (area == 0) continue;
                    const int64_t i0 = std::max<int64_t>(0, (int64_t)std::ceil(std::min(p[0][u], std::min(p[1][u], p[2][u])) - off[0]));
                    const int64_t i1 = std::min<int64_t>(n[u] - 1, (int64_t)std::floor(std::max(p[0][u], std::max(p[1][u], p[2][u])) - off[0]));
                    const int64_t j0 = std::max<int64_t>(0, (int64_t)std::ceil(std::min(p[0][v], std::min(p[1][v], p[2][v])) - off[1]));
                    const int64_t j1 = std::min<int64_t>(n[v] - 1, (int64_t)std::floor(std::max(p[0][v], std::max(p[1][v], p[2][v])) - off[1]));
                    for (int64_t i = i0; i <= i1; ++i) for (int64_t j = j0; j <= j1; ++j) {
                        const double x = (double)i + off[0], y = (double)j + off[1];
                        // Each edge from its lower point to its higher one: two faces that share it then get the same number,
                        // and a line near the edge crosses one of them, never both and never neither.
                        auto edge = [&](int c, int d) -> double {
                            const bool turn = t[c] > t[d];
                            const double* q = p[turn ? d : c]; const double* r = p[turn ? c : d];
                            const double w = (q[u] - x) * (r[v] - y) - (q[v] - y) * (r[u] - x);
                            return turn ? -w : w;
                        };
                        const double w0 = edge(1, 2), w1 = edge(2, 0), w2 = edge(0, 1);
                        if (!((w0 > 0 && w1 > 0 && w2 > 0) || (w0 < 0 && w1 < 0 && w2 < 0))) continue;
                        const double depth = (w0 * p[0][a] + w1 * p[1][a] + w2 * p[2][a]) / (w0 + w1 + w2);
                        const int64_t node = std::min<int64_t>(n[a], std::max<int64_t>(0, (int64_t)std::floor(depth) + 1));
                        mine.push_back(((uint64_t)(i * n[v] + j) << 13) | (uint64_t)node);
                    }
                }
                std::lock_guard<std::mutex> hold(lock);
                hits.insert(hits.end(), mine.begin(), mine.end());
            });
            std::sort(hits.begin(), hits.end());
            std::vector<size_t> first;
            for (size_t i = 0; i < hits.size(); ++i) if (i == 0 || (hits[i] >> 13) != (hits[i - 1] >> 13)) first.push_back(i);
            first.push_back(hits.size());
            parallel((int64_t)first.size() - 1, [&](int64_t b, int64_t e) {
                for (int64_t c = b; c < e; ++c) {
                    const size_t from = first[(size_t)c], to = first[(size_t)c + 1];
                    const int64_t column = (int64_t)(hits[from] >> 13), base = column / n[v] * stride[u] + column % n[v] * stride[v];
                    size_t at = from;
                    for (int64_t d = 0; d < n[a]; ++d) {
                        while (at < to && (int64_t)(hits[at] & 8191u) <= d) ++at;
                        const size_t before = at - from, after = to - at;
                        const uint8_t add = (uint8_t)(((before & 1) || (a == up && before == 0) ? 1 : 0) + (after & 1));
                        if (add) vote[(size_t)(base + d * stride[a])] += add;
                    }
                }
            });
        }
        // Loose sheets of the skin, as in hair, make thin flakes of "inside" beside it. What is thinner than a few cells is
        // taken away again: shrunk by `thin` cells and grown back as far as it was. Thin parts of the model lose nothing by
        // that, since the wall keeps them.
        const int thin = std::max(2, cells / 256);
        parallel(N, [&](int64_t b, int64_t e) { for (int64_t i = b; i < e; ++i) vote[(size_t)i] = vote[(size_t)i] >= enough ? 3 : 0; });   // 1 = was, 2 = is
        for (int pass = 0; pass < 2 * thin; ++pass) {
            const bool shrink = pass < thin;
            parallel(X - 2, [&](int64_t b, int64_t e) {
                for (int64_t x = b + 1; x < e + 1; ++x) for (int64_t y = 1; y + 1 < Y; ++y) for (int64_t z = 1; z + 1 < Z; ++z) {
                    const size_t i = (size_t)(x * sx + y * sy + z);
                    int around = 0;
                    for (int d = 0; d < 6; ++d) around += (vote[(size_t)((int64_t)i + side[d])] >> 1) & 1;
                    out[i] = shrink ? (vote[i] & 2) && around == 6 : (vote[i] & 1) && ((vote[i] & 2) || around > 0);
                }
            });
            parallel(N, [&](int64_t b, int64_t e) { for (int64_t i = b; i < e; ++i) vote[(size_t)i] = (uint8_t)((vote[(size_t)i] & 1) | (out[(size_t)i] ? 2 : 0)); });
        }
        parallel(N, [&](int64_t b, int64_t e) { for (int64_t i = b; i < e; ++i) vote[(size_t)i] = (vote[(size_t)i] & 2) ? enough : 0; });
        for (int64_t i = 0; i < N; ++i) counted += vote[(size_t)i] >= enough && layer[(size_t)i] == 255;
    }
    // The bed: everything below the lowest of the skin, and a few cells of it, so that an uneven rim still stands on it.
    const int64_t bed = steps + 4 + std::max(2, cells / 256);
    // Marks what the outside reaches past a wall k rings thick; returns the enclosed core, in cells. With `floor` the outside
    // does not come up through the bed: what is under it is outside (2) without spreading.
    auto flood = [&](int k, bool floor) -> int64_t {
        std::fill(out.begin(), out.end(), (uint8_t)0);
        if (floor) parallel(X, [&](int64_t b, int64_t e) {
            for (int64_t x = b; x < e; ++x) for (int64_t y = 0; y < Y; ++y) for (int64_t z = 0; z < Z; ++z)
                if ((up == 0 ? x : up == 1 ? y : z) < bed) out[(size_t)(x * sx + y * sy + z)] = 2;
        });
        // The rim of the grid is outside by construction; seeding it keeps the loop free of bounds checks.
        std::vector<int64_t> q;
        for (int64_t x = 0; x < X; ++x) for (int64_t y = 0; y < Y; ++y) {
            const bool edge = x == 0 || y == 0 || x == X - 1 || y == Y - 1;
            for (int64_t z = 0; z < Z; z += (edge || z == Z - 1) ? 1 : Z - 1) out[(size_t)(x * sx + y * sy + z)] = 1;
        }
        const int64_t s = (X - 2) * sx + (Y - 2) * sy + Z - 2;   // a corner above the model: outside by the grid's margin
        out[(size_t)s] = 1; q.push_back(s);
        while (!q.empty()) {
            const int64_t i = q.back(); q.pop_back();
            for (int d = 0; d < 6; ++d) { const size_t j = (size_t)(i + side[d]); if (!out[j] && layer[j] > k && vote[j] < enough) { out[j] = 1; q.push_back((int64_t)j); } }
        }
        int64_t core = 0;
        for (int64_t i = 0; i < N; ++i) core += !out[(size_t)i] && layer[(size_t)i] == 255;
        return core;
    };
    int64_t most = flood(steps, false);
    bool floor = false;
    if (up >= 0 && up <= 2) {
        const int64_t stood = flood(steps, true);
        floor = stood > most + most / 2 && stood - most >= N / 500;
        if (floor) most = stood;
    }
    int k = 0;
    int64_t core = most ? flood(0, floor) : 0;
    // Where the count holds the outside back there is a lid, so the skin is open, and such a skin has pinholes too: through
    // them the outside would reach the little that the count left out beside the skin, and leave bubbles there. Those are
    // closed from the start, up to a fifth of a percent of the model to each side. A skin that is whole has no lid.
    int64_t lid = 0;
    if (counted && most) {
        for (int64_t i = 0; i < N; ++i) if (vote[(size_t)i] >= enough && layer[(size_t)i] && !out[(size_t)i])
            for (int d = 0; d < 6; ++d) if (out[(size_t)(i + side[d])] == 1) { ++lid; break; }
        if (lid) core = flood(k = std::min(steps, std::max(1, cells / 512)), floor);
    }
    while (most && k < steps && core < most - most / 10) core = flood(++k, floor);
    if (!most) flood(0, false);
    if (k) {
        ring.clear();
        for (int64_t i = 0; i < N; ++i) if (out[(size_t)i] == 1 && layer[(size_t)i] <= k + 1) ring.push_back(i);   // not from under the bed
        for (int g = 0; g < 2 * k + 1; ++g) {
            next.clear();
            for (size_t r = 0; r < ring.size(); ++r) for (int d = 0; d < 6; ++d) {
                const int64_t j = ring[r] + side[d];
                if (layer[(size_t)j] == 0 || layer[(size_t)j] == 255 || out[(size_t)j] || vote[(size_t)j] >= enough) continue;
                out[(size_t)j] = 1; next.push_back(j);
            }
            ring.swap(next);
        }
    }
    if (floor) parallel(N, [&](int64_t b, int64_t e) { for (int64_t i = b; i < e; ++i) if (out[(size_t)i]) out[(size_t)i] = 1; });
    std::vector<uint8_t>().swap(vote);
    std::printf("      solid: grid %lldx%lldx%lld, core %lld cells (%lld inside by count, a lid of %lld), closed gaps up to %d cells%s\n",
                (long long)X, (long long)Y, (long long)Z, (long long)core, (long long)counted, (long long)lid, 2 * k, floor ? ", closed flat underneath" : "");

    // Up to 4% of a unit away is "not quite touching"; the rod is 1.5% thick to each side.
    joinLoose(out, X, Y, Z, drop, cells * 4 / 100, std::max(2.0, 0.015 * cells));

    // Marching tetrahedra, six to a cell. An edge is its lower node and one of seven directions.
    auto value = [&](int64_t i) -> float {
        const float d = (float)dist[(size_t)i] / 127.0f - 1.0f;   // 0 on the offset skin
        return out[(size_t)i] ? std::max(0.02f, d) : std::min(-0.02f, -std::fabs(d));
    };
    static const int path[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    const int64_t axis[3] = {sx, sy, 1};
    std::unordered_map<int64_t, int32_t> seen;
    seen.reserve(1u << 21);
    outV.clear(); outF.clear();
    for (int64_t x = 0; x + 1 < X; ++x) for (int64_t y = 0; y + 1 < Y; ++y) for (int64_t z = 0; z + 1 < Z; ++z) {
        const int64_t o = x * sx + y * sy + z;
        const int sum = out[o] + out[o + 1] + out[o + sy] + out[o + sy + 1] + out[o + sx] + out[o + sx + 1] + out[o + sx + sy] + out[o + sx + sy + 1];
        if (sum == 0 || sum == 8) continue;
        for (int t = 0; t < 6; ++t) {
            int bits[4] = {0, 1 << path[t][0], (1 << path[t][0]) | (1 << path[t][1]), 7};
            int in[4], ex[4], ni = 0, ne = 0;
            auto node = [&](int b) { return o + ((b & 1) ? axis[0] : 0) + ((b & 2) ? axis[1] : 0) + ((b & 4) ? axis[2] : 0); };
            for (int c = 0; c < 4; ++c) (out[(size_t)node(bits[c])] ? ex[ne++] : in[ni++]) = bits[c];
            if (!ni || !ne) continue;
            float mid[4][3];
            auto cut = [&](int slot, int a, int b) -> int32_t {
                const int l = a & b, m = a | b;   // a tetrahedron's corners are nested, so l and m are a and b
                for (int c = 0; c < 3; ++c) mid[slot][c] = 0.5f * (float)(((a >> c) & 1) + ((b >> c) & 1));
                const int64_t p = node(l), key = p * 7 + (m ^ l) - 1;
                const auto f = seen.find(key);
                if (f != seen.end()) return f->second;
                const float u = value(p), w = value(node(m)), s = std::min(0.95f, std::max(0.05f, u / (u - w)));
                const int64_t g[3] = {x, y, z};
                for (int c = 0; c < 3; ++c) outV.push_back(lo[c] + h * ((float)g[c] + (float)((l >> c) & 1) + s * (float)(((m ^ l) >> c) & 1)));
                const int32_t id = (int32_t)(outV.size() / 3 - 1);
                seen.emplace(key, id);
                return id;
            };
            float dir[3];   // from solid to air
            for (int c = 0; c < 3; ++c) {
                dir[c] = 0;
                for (int i = 0; i < ne; ++i) dir[c] += (float)((ex[i] >> c) & 1) / (float)ne;
                for (int i = 0; i < ni; ++i) dir[c] -= (float)((in[i] >> c) & 1) / (float)ni;
            }
            auto emit = [&](int a, int b, int c, const int32_t* id) {
                float u[3], v[3];
                for (int i = 0; i < 3; ++i) { u[i] = mid[b][i] - mid[a][i]; v[i] = mid[c][i] - mid[a][i]; }
                const float s = (u[1] * v[2] - u[2] * v[1]) * dir[0] + (u[2] * v[0] - u[0] * v[2]) * dir[1] + (u[0] * v[1] - u[1] * v[0]) * dir[2];
                outF.push_back(id[a]); outF.push_back(s > 0 ? id[b] : id[c]); outF.push_back(s > 0 ? id[c] : id[b]);
            };
            int32_t id[4];
            if (ni == 2) {
                id[0] = cut(0, in[0], ex[0]); id[1] = cut(1, in[0], ex[1]); id[2] = cut(2, in[1], ex[1]); id[3] = cut(3, in[1], ex[0]);
                emit(0, 1, 2, id); emit(0, 2, 3, id);
            } else {
                const int one = ni == 1 ? in[0] : ex[0];
                const int* rest = ni == 1 ? ex : in;
                for (int i = 0; i < 3; ++i) id[i] = cut(i, one, rest[i]);
                emit(0, 1, 2, id);
            }
        }
    }
    parallel((int64_t)outV.size() / 3, [&](int64_t b, int64_t e) {
        for (int64_t i = b; i < e; ++i) {
            float* p = &outV[(size_t)(3 * i)];
            const trellis::TriBvh::Hit t = bvh.closest(p, 1.5f * eps);   // none on a cap across a gap: it stays
            if (t.face >= 0) for (int c = 0; c < 3; ++c) p[c] += 0.9f * (t.point[c] - p[c]);
        }
    });
    return !outF.empty();
}

}  // namespace mk
