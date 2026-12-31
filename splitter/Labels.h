// MeshKiln - which part every face belongs to. SPDX-License-Identifier: MIT
//
// The picture model paints each part of the four views in one flat colour. Here those colours are
// read back onto the surface: faces seen by a view vote, faces nobody saw take the label that
// reaches them first along the surface (creases are slow to cross), and borders are straightened.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <queue>
#include <thread>
#include <vector>

#include "Views.h"

namespace split {

template <class F> void parallel(int64_t n, int threads, F f) {
    std::vector<std::thread> t;
    for (int i = 0; i < threads; ++i) t.emplace_back([=]() { f(n * i / threads, n * (i + 1) / threads); });
    for (auto& x : t) x.join();
}

struct Color { double r, g, b; };
inline Vec lab(Color c) {
    const auto lin = [](double v) { v /= 255; return v > 0.04045 ? std::pow((v + 0.055) / 1.055, 2.4) : v / 12.92; };
    const auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116; };
    const double r = lin(c.r), g = lin(c.g), b = lin(c.b);
    const double x = f((0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047), y = f(0.2126 * r + 0.7152 * g + 0.0722 * b), z = f((0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883);
    return {116 * y - 16, 500 * (x - y), 200 * (y - z)};
}

struct Neighbours {   // the face across each edge, and how costly it is to step over it
    std::vector<uint32_t> to;
    std::vector<float> cost, tie;   // tie: how strongly two faces want one label
};
inline Neighbours neighbours(const Surface& s) {
    Neighbours n;
    n.to.assign(s.f.size(), ~0u); n.cost.assign(s.f.size(), 0); n.tie.assign(s.f.size(), 0);
    std::vector<std::pair<uint64_t, uint32_t>> e(s.f.size());
    for (size_t i = 0; i < s.f.size(); ++i) {
        const uint64_t a = s.f[i], b = s.f[i / 3 * 3 + (i + 1) % 3];
        e[i] = {std::min(a, b) << 32 | std::max(a, b), (uint32_t)i};
    }
    std::sort(e.begin(), e.end());
    for (size_t i = 0; i + 1 < e.size(); ++i) if (e[i].first == e[i + 1].first) {
        const uint32_t x = e[i].second, y = e[i + 1].second;
        const size_t fx = x / 3, fy = y / 3;
        n.to[x] = (uint32_t)fy; n.to[y] = (uint32_t)fx;
        const Vec cx = s.center(fx), cy = s.center(fy), nx = unit(s.across(fx)), ny = unit(s.across(fy));
        const double bend = std::max(0.0, 1 - dot(nx, ny)), hollow = dot(nx, cy - cx) > 0 ? 1 : 0.15;
        const double len = length(s.v[s.f[x]] - s.v[s.f[x / 3 * 3 + (x + 1) % 3]]);
        n.cost[x] = n.cost[y] = (float)(length(cy - cx) * (1 + 12 * bend * hollow));
        n.tie[x] = n.tie[y] = (float)(len / (1 + 10 * bend * hollow));
        ++i;
    }
    return n;
}

struct Painted {
    std::vector<int8_t> seen;     // per face and view: the colour it has there, -1 when that view does not show it
    std::vector<Color> colors;
    std::vector<double> share;    // how much of what the sheet shows each colour has
    // Did the painter part these two faces? Only within one view: it may colour the back another way.
    // 1 yes, 0 no, -1 no view shows both.
    int parted(size_t a, size_t b) const {
        if (seen.empty()) return -1;
        int same = 0, other = 0;
        for (int k = 0; k < Views::kViews; ++k) { const int x = seen[a * 4 + k], y = seen[b * 4 + k]; if (x >= 0 && y >= 0) { if (x == y) ++same; else ++other; } }
        return same + other == 0 ? -1 : other >= same;   // a border one view draws is one, unless more views show none
    }
};

// rgb: the painted sheet, w * w. paints: the colours the painter was asked to use, when they are known: every
// colour of the sheet is then one of them or none, however it was shaded, and one named thing has one colour.
inline Painted read(const Surface& s, const Views& v, const unsigned char* rgb, int w, int most, int threads, const std::vector<Color>& paints = std::vector<Color>()) {
    Painted out;
    const int side = 2 * v.cell;
    const auto colorAt = [&](int k, int x, int y) {
        const size_t p = v.pixel(k, x, y);
        const size_t q = ((p / side) * w / side) * w + (p % side) * w / side;
        return Color{(double)rgb[q * 3], (double)rgb[q * 3 + 1], (double)rgb[q * 3 + 2]};
    };
    const int rim = std::max(2, v.cell / 200);
    // Outlines blend into the background, so they do not vote.
    const auto inner = [&](int k, int x, int y) {
        for (int dy = -rim; dy <= rim; dy += rim) for (int dx = -rim; dx <= rim; dx += rim) {
            const int a = x + dx, b = y + dy;
            if (a < 0 || b < 0 || a >= v.cell || b >= v.cell || v.face[((size_t)k * v.cell + b) * v.cell + a] == ~0u) return false;
        }
        return true;
    };
    // The colours used: the fullest bins first, each taking in what looks like it.
    std::vector<std::array<double, 4>> bins(4096, {0, 0, 0, 0});
    double total = 0;
    for (int k = 0; k < Views::kViews; ++k) for (int y = 0; y < v.cell; ++y) for (int x = 0; x < v.cell; ++x) if (inner(k, x, y)) {
        const Color c = colorAt(k, x, y);
        auto& b = bins[((int)c.r >> 4) << 8 | ((int)c.g >> 4) << 4 | (int)c.b >> 4];
        b[0] += 1; b[1] += c.r; b[2] += c.g; b[3] += c.b; ++total;
    }
    std::sort(bins.begin(), bins.end(), [](const std::array<double, 4>& a, const std::array<double, 4>& b) { return a[0] > b[0]; });
    std::vector<Vec> labs;
    std::vector<double> share;
    for (const auto& b : bins) {
        if (b[0] < total * 0.0008) break;
        const Color c = {b[1] / b[0], b[2] / b[0], b[3] / b[0]};
        const Vec l = lab(c);
        size_t near = labs.size();
        double best = 1e30;
        for (size_t i = 0; i < labs.size(); ++i) {
            const Vec d = labs[i] - l;   // shading left in the picture counts for less than hue
            const double e = std::sqrt(0.35 * d.x * d.x + d.y * d.y + d.z * d.z);
            if (e < best) { best = e; near = i; }
        }
        if (best < 20 || (int)labs.size() >= most) { share[near] += b[0]; continue; }
        labs.push_back(l); out.colors.push_back(c); share.push_back(b[0]);
    }
    // One that hardly shows is noise or a blend between two others; a shade of a colour that was asked for is kept.
    for (size_t i = labs.size(); i-- > 0;) if (share[i] < total * (paints.empty() ? 0.004 : 0.0015) && labs.size() > 1) { labs.erase(labs.begin() + i); out.colors.erase(out.colors.begin() + i); share.erase(share.begin() + i); }
    // The painter's own shades of one colour that was asked for are that colour; what is like none of them is no colour.
    std::vector<int> name(labs.size());
    for (size_t i = 0; i < labs.size(); ++i) name[i] = (int)i;
    if (!paints.empty()) {
        std::vector<double> has(paints.size(), 0);
        // By hue: a shade keeps its hue however dark the painter made it. A paint without hue, a grey, goes by lightness.
        const auto hue = [](Vec l) { return std::atan2(l.z, l.y) * 180 / M_PI; };
        const auto strong = [](Vec l) { return std::sqrt(l.y * l.y + l.z * l.z); };
        for (size_t i = 0; i < labs.size(); ++i) {
            double best = 30;
            name[i] = -1;
            for (size_t k = 0; k < paints.size(); ++k) {
                const Vec q = lab(paints[k]);
                if (strong(q) < 22) { if (strong(labs[i]) < 22 && std::fabs(labs[i].x - q.x) < 30) { name[i] = (int)k; best = 0; } continue; }
                if (strong(labs[i]) < 22) continue;
                double e = std::fabs(hue(labs[i]) - hue(q));
                if (e > 180) e = 360 - e;
                if (e < best) { best = e; name[i] = (int)k; }
            }
            if (name[i] >= 0) has[name[i]] += share[i];
        }
        std::vector<int> to(paints.size(), -1);
        out.colors.clear(); share.clear();
        for (size_t k = 0; k < paints.size(); ++k) if (has[k] >= total * 0.0015) { to[k] = (int)out.colors.size(); out.colors.push_back(paints[k]); share.push_back(has[k]); }
        for (int& x : name) if (x >= 0) x = to[x];
    }
    const int K = (int)labs.size();
    if (!K || out.colors.empty()) { out.colors.clear(); return out; }
    out.share.assign(share.begin(), share.end());
    for (double& x : out.share) x /= std::max(1.0, total);

    out.seen.assign(s.faces() * 4, -1);
    parallel((int64_t)s.faces(), threads, [&](int64_t a, int64_t b) {
        for (int64_t i = a; i < b; ++i) {
            const Vec c = s.center(i), m = unit(s.across(i));
            for (int k = 0; k < Views::kViews; ++k) {
                if (dot(m, Views::toward(k)) < 0.2) continue;
                const Vec p = v.project(k, c);
                const int x = (int)p.x, y = (int)p.y;
                if (x < 0 || y < 0 || x >= v.cell || y >= v.cell || !inner(k, x, y)) continue;
                if (v.depth[((size_t)k * v.cell + y) * v.cell + x] > p.z + 1.5 / v.scale) continue;   // something is in front
                const Vec l = lab(colorAt(k, x, y));
                double best = 30 * 30;
                for (int j = 0; j < K; ++j) { const Vec d = labs[j] - l; const double e = 0.35 * d.x * d.x + d.y * d.y + d.z * d.z; if (e < best) { best = e; out.seen[i * 4 + k] = (int8_t)name[j]; } }
            }
        }
    });
    return out;
}

// Straight borders: every face leans to the label around it, less across a crease or where the paint changes.
inline void straighten(const Surface& s, const Neighbours& n, const Painted& paint, std::vector<int>& label, int threads) {
    std::vector<int> names = label;
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    const int K = (int)names.size();
    std::vector<float> soft(s.faces() * K, 0.0f), next(soft.size()), tie(n.tie);
    for (size_t i = 0; i < s.f.size(); ++i) if (n.to[i] != ~0u && paint.parted(i / 3, n.to[i]) == 1) tie[i] *= 0.08f;
    for (size_t i = 0; i < s.faces(); ++i) soft[i * K + (std::lower_bound(names.begin(), names.end(), label[i]) - names.begin())] = 1;
    double edge = 0; size_t edges = 0;
    for (float t : n.tie) if (t > 0) { edge += t; ++edges; }
    const float hold = (float)(0.03 * edge / std::max<size_t>(1, edges));
    const std::vector<float> first = soft;
    for (int round = 0; round < 60; ++round) {
        parallel((int64_t)s.faces(), threads, [&](int64_t a, int64_t b) {
            for (int64_t i = a; i < b; ++i) {
                float sum = hold;
                float* o = &next[i * K];
                for (int j = 0; j < K; ++j) o[j] = hold * first[i * K + j];
                for (int k = 0; k < 3; ++k) if (n.to[i * 3 + k] != ~0u) {
                    const float t = tie[i * 3 + k];
                    const float* p = &soft[(size_t)n.to[i * 3 + k] * K];
                    for (int j = 0; j < K; ++j) o[j] += t * p[j];
                    sum += t;
                }
                for (int j = 0; j < K; ++j) o[j] /= sum;
            }
        });
        soft.swap(next);
    }
    for (size_t i = 0; i < s.faces(); ++i) label[i] = names[std::max_element(&soft[i * K], &soft[i * K] + K) - &soft[i * K]];
}

// Joined faces of one label become one piece; those under `least` mm2 go to the neighbour they share most border with.
inline std::vector<int> pieces(const Surface& s, const Neighbours& n, std::vector<int> label, double least, std::vector<int>& kind) {
    std::vector<int> id;
    for (;;) {
        id.assign(s.faces(), -1);
        std::vector<double> area;
        std::vector<int> of;
        std::vector<uint32_t> stack;
        for (size_t i = 0; i < s.faces(); ++i) if (id[i] < 0) {
            const int me = (int)area.size();
            area.push_back(0); of.push_back(label[i]);
            id[i] = me; stack.push_back((uint32_t)i);
            while (!stack.empty()) {
                const uint32_t f = stack.back(); stack.pop_back();
                area[me] += length(s.across(f)) / 2;
                for (int k = 0; k < 3; ++k) { const uint32_t t = n.to[f * 3 + k]; if (t != ~0u && id[t] < 0 && label[t] == label[f]) { id[t] = me; stack.push_back(t); } }
            }
        }
        // Smallest first and only next to a larger one, so two small ones never swap for ever.
        std::vector<std::vector<std::pair<int, double>>> border(area.size());
        for (size_t i = 0; i < s.f.size(); ++i) if (n.to[i] != ~0u && id[n.to[i]] != id[i / 3] && area[id[i / 3]] < least) {
            auto& b = border[id[i / 3]];
            const int t = id[n.to[i]];
            const double len = length(s.v[s.f[i]] - s.v[s.f[i / 3 * 3 + (i + 1) % 3]]);
            auto at = std::find_if(b.begin(), b.end(), [&](const std::pair<int, double>& x) { return x.first == t; });
            if (at == b.end()) b.push_back({t, len}); else at->second += len;
        }
        std::vector<int> into(area.size(), -1);
        bool any = false;
        for (size_t i = 0; i < area.size(); ++i) {
            double best = 0;
            for (const auto& b : border[i]) if ((area[b.first] > area[i] || (area[b.first] == area[i] && b.first > (int)i)) && b.second > best) { best = b.second; into[i] = of[b.first]; }
            any = any || into[i] >= 0;
        }
        if (!any) { kind = of; return id; }
        for (size_t i = 0; i < s.faces(); ++i) if (into[id[i]] >= 0) label[i] = into[id[i]];
    }
}

}  // namespace split
