// MeshKiln - one solid body from a thin, leaky skin. SPDX-License-Identifier: MIT
//
// The networks decode a surface, not a volume, and the engine's own remesh wraps that skin on
// both sides: the result is closed, yet hollow, with walls half a millimetre thick on a 100 mm
// figure. Here the inside is found first, and only the outer boundary is meshed:
//   1. distance to the skin on a grid; nodes closer than one cell are "wall"
//   2. flood from outside. If the inside leaks out through gaps, thicken the wall step by step
//      until it holds, then let the outside grow back by as much, so real hollows stay open
//   3. everything not outside is solid: marching tetrahedra (always closed and two-sided)
//   4. pull the vertices back onto the skin, which restores sharp detail
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <unordered_map>
#include <vector>

#include "tri_bvh.h"

namespace mk {

template <class F> void parallel(int64_t n, F f) {
    const int nt = (int)std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> t;
    for (int i = 0; i < nt; ++i) t.emplace_back([=]() { f(n * i / nt, n * (i + 1) / nt); });
    for (auto& x : t) x.join();
}

// verts/faces: the skin. maxGap: widest leak, in cells, that may be closed. False if there is nothing.
inline bool solidify(const std::vector<float>& V, const std::vector<int32_t>& F, int cells, int maxGap,
                     std::vector<float>& outV, std::vector<int32_t>& outF) {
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

    const int64_t side[6] = {sx, -sx, sy, -sy, 1, -1};
    std::vector<uint8_t> out((size_t)N, 0);
    // Marks what the outside reaches past a wall k rings thick; returns the enclosed core, in cells.
    auto flood = [&](int k) -> int64_t {
        std::fill(out.begin(), out.end(), (uint8_t)0);
        // The rim of the grid is outside by construction; seeding it keeps the loop free of bounds checks.
        std::vector<int64_t> q;
        for (int64_t x = 0; x < X; ++x) for (int64_t y = 0; y < Y; ++y) {
            const bool edge = x == 0 || y == 0 || x == X - 1 || y == Y - 1;
            for (int64_t z = 0; z < Z; z += (edge || z == Z - 1) ? 1 : Z - 1) out[(size_t)(x * sx + y * sy + z)] = 1;
        }
        const int64_t s = sx + sy + 1;
        out[(size_t)s] = 1; q.push_back(s);
        while (!q.empty()) {
            const int64_t i = q.back(); q.pop_back();
            for (int d = 0; d < 6; ++d) { const size_t j = (size_t)(i + side[d]); if (!out[j] && layer[j] > k) { out[j] = 1; q.push_back((int64_t)j); } }
        }
        int64_t core = 0;
        for (int64_t i = 0; i < N; ++i) core += !out[(size_t)i] && layer[(size_t)i] == 255;
        return core;
    };
    const int64_t most = flood(steps);
    int k = 0;
    int64_t core = most ? flood(0) : 0;
    while (most && k < steps && core < most - most / 10) core = flood(++k);
    if (!most) flood(0);
    if (k) {
        ring.clear();
        for (int64_t i = 0; i < N; ++i) if (out[(size_t)i] && layer[(size_t)i] <= k + 1) ring.push_back(i);
        for (int g = 0; g < 2 * k + 1; ++g) {
            next.clear();
            for (size_t r = 0; r < ring.size(); ++r) for (int d = 0; d < 6; ++d) {
                const int64_t j = ring[r] + side[d];
                if (layer[(size_t)j] == 0 || layer[(size_t)j] == 255 || out[(size_t)j]) continue;
                out[(size_t)j] = 1; next.push_back(j);
            }
            ring.swap(next);
        }
    }
    std::printf("      solid: grid %lldx%lldx%lld, core %lld cells, closed gaps up to %d cells\n",
                (long long)X, (long long)Y, (long long)Z, (long long)core, 2 * k);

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
