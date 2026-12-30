// MeshKiln - which faces make one part. SPDX-License-Identifier: MIT
//
// Small patches of skin are joined. The two sides of something thin (a shield, a cape) are one from the
// start. Then the painted views lead: what has one colour becomes one part, whatever its shape. Last,
// the least separate parts join until few enough are left: small ones set into another one go first,
// things held by a narrow neck stay. Without paint the shape alone says what is alike: thickness of
// the body under it, and creases.
#pragma once
#include "Plan.h"

namespace split {

inline std::vector<int> shapes(const Surface& s, const Neighbours& n, const Painted& paint, int most, int threads, std::vector<float>& depth) {
    const Grid g = fill(s, 160);
    const size_t F = s.faces();
    std::vector<float> thick(F);
    // The face on the other side, where the body is thin.
    std::vector<int32_t> facing(F, -1);
    double most3 = 0;
    { Vec lo = s.v[0], hi = s.v[0]; for (const Vec& p : s.v) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; } most3 = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z}); }
    const double thin = 0.045 * most3, box = thin / 3;
    const auto cellOf = [&](Vec p) { const auto q = [&](double v) { return (uint64_t)(int64_t)(std::floor(v / box) + 100000); }; return q(p.x) << 42 | q(p.y) << 21 | q(p.z); };
    std::vector<std::pair<uint64_t, uint32_t>> where(F);
    for (size_t i = 0; i < F; ++i) where[i] = {cellOf(s.center(i)), (uint32_t)i};
    std::sort(where.begin(), where.end());
    parallel((int64_t)F, threads, [&](int64_t a, int64_t b) {
        for (int64_t i = a; i < b; ++i) {
            const Vec m = unit(s.across(i)) * -1, c = s.center(i), u = unit(cross(m, std::fabs(m.z) < 0.9 ? Vec{0, 0, 1} : Vec{1, 0, 0})), w = cross(m, u);
            double t[9];
            for (int k = 0; k < 9; ++k) {
                const double q = k * M_PI / 4, lean = k ? 0.55 : 0;
                const Vec d = unit(m + (u * std::cos(q) + w * std::sin(q)) * lean);
                double r = 1.2 * g.h;
                while (r < 400 * g.h && g.find(c + d * r) >= 0) r += 0.7 * g.h;
                t[k] = r;
            }
            if (t[0] < thin) {
                const Vec out = c + m * t[0];
                double best = box * box;
                for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) {
                    const uint64_t cell = cellOf(out + Vec{x * box, y * box, z * box});
                    for (auto it = std::lower_bound(where.begin(), where.end(), std::make_pair(cell, 0u)); it != where.end() && it->first == cell; ++it) {
                        const Vec d = s.center(it->second) - out;
                        if (dot(d, d) < best && dot(unit(s.across(it->second)), m) > 0.5) { best = dot(d, d); facing[i] = (int32_t)it->second; }
                    }
                }
            }
            std::nth_element(t, t + 4, t + 9);
            thick[i] = (float)std::log(t[4]);
        }
    });
    depth.resize(F);
    for (size_t i = 0; i < F; ++i) depth[i] = std::exp(thick[i]);
    // Patches around seeds spread evenly over the faces.
    const int P = (int)std::min<size_t>(F, 1500);
    std::vector<int> patch(F, -1);
    typedef std::pair<float, std::pair<uint32_t, int>> Step;
    std::priority_queue<Step, std::vector<Step>, std::greater<Step>> q;
    for (int i = 0; i < P; ++i) q.push({0, {(uint32_t)((F * (size_t)i + F / 2) / P), i}});
    while (!q.empty()) {
        const Step t = q.top(); q.pop();
        const uint32_t i = t.second.first;
        if (patch[i] >= 0) continue;
        patch[i] = t.second.second;
        for (int k = 0; k < 3; ++k) if (n.to[i * 3 + k] != ~0u && patch[n.to[i * 3 + k]] < 0) q.push({t.first + n.cost[i * 3 + k] * (paint.parted(i, n.to[i * 3 + k]) == 1 ? 40 : 1), {n.to[i * 3 + k], t.second.second}});
    }
    struct Side { double len = 0, crease = 0, known = 0, parted = 0, back = 0; };   // back: how much of one is the other side of the other
    std::vector<std::map<int, Side>> side(P);
    std::vector<double> area(P, 0), sum(P, 0);
    double whole = 0;
    for (size_t i = 0; i < F; ++i) if (patch[i] >= 0) {
        const int p = patch[i];
        const double a = length(s.across(i)) / 2;
        area[p] += a; sum[p] += a * thick[i]; whole += a;
        for (int k = 0; k < 3; ++k) {
            const uint32_t t = n.to[i * 3 + k];
            if (t == ~0u || patch[t] < 0 || patch[t] == p) continue;
            const double len = length(s.at(i, k) - s.at(i, (k + 1) % 3));
            Side& e = side[p][patch[t]];
            const int apart = paint.parted(i, t);
            if (apart >= 0) { e.known += len; e.parted += apart * len; }
            e.len += len; e.crease += len * std::max(0.0, len / std::max(1e-9, (double)n.tie[i * 3 + k]) - 1);
        }
    }
    for (size_t i = 0; i < F; ++i) if (facing[i] >= 0 && patch[i] >= 0 && patch[facing[i]] >= 0 && patch[i] != patch[facing[i]]) {
        const double a = length(s.across(i)) / 2;
        side[patch[i]][patch[facing[i]]].back += a;
        side[patch[facing[i]]][patch[i]].back += a;
    }
    std::vector<int> to(P);
    for (int i = 0; i < P; ++i) to[i] = i;
    const auto join = [&](int a, int b) {
        area[a] += area[b]; sum[a] += sum[b]; area[b] = 0;
        for (const auto& e : side[b]) if (e.first != a) for (Side* x : {&side[a][e.first], &side[e.first][a]}) { x->len += e.second.len; x->crease += e.second.crease; x->known += e.second.known; x->parted += e.second.parted; x->back += e.second.back; }
        for (const auto& e : side[b]) side[e.first].erase(b);
        side[b].clear();
        for (int& t : to) if (t == b) t = a;
    };
    const bool painted = !paint.seen.empty();
    // How much of each colour a part shows: two parts of other colours stay two where no view shows their border.
    const size_t K = std::max<size_t>(1, paint.colors.size());
    std::vector<double> shows(painted ? P * K : 0, 0.0);
    if (painted) for (size_t i = 0; i < F; ++i) if (patch[i] >= 0) for (int k = 0; k < Views::kViews; ++k) if (paint.seen[i * 4 + k] >= 0) shows[patch[i] * K + paint.seen[i * 4 + k]] += length(s.across(i)) / 2;
    const auto alike = [&](int a, int b) {   // 0 nothing in common, 1 the same colours, 0.5 not seen
        double x = 0, y = 0, both = 0;
        for (size_t k = 0; k < K; ++k) { x += shows[a * K + k]; y += shows[b * K + k]; }
        if (x < 0.03 * area[a] || y < 0.03 * area[b]) return 0.5;
        for (size_t k = 0; k < K; ++k) both += std::min(shows[a * K + k] / x, shows[b * K + k] / y);
        return both;
    };
    // A small part that holds a good share of a colour is a thing the painter named, a spear or a horn, and no crumb.
    std::vector<double> used(K, 0.0);
    if (painted) for (int i = 0; i < P; ++i) for (size_t k = 0; k < K; ++k) used[k] += shows[i * K + k];
    const auto named = [&](int a) {   // the colour's number plus one, or 0
        if (!painted) return 0;
        double x = 0; size_t m = 0;
        for (size_t k = 0; k < K; ++k) { x += shows[a * K + k]; if (shows[a * K + k] > shows[a * K + m]) m = k; }
        return x > 0.2 * area[a] && shows[a * K + m] > 0.6 * x && shows[a * K + m] > 0.15 * used[m] ? (int)m + 1 : 0;
    };
    const double crumb = painted ? 0.012 : 0.008;
    // Rounds: 0 both sides of thin things, 1 one colour, 2 the rest. In each the cheapest pair first.
    // Where there are too many parts, those the painter did not part go together before a thing he named does.
    for (int round = painted ? 0 : 2; round < 3; ++round) for (;;) {
        int plain = -1, plainTo = -1;
        double plainBest = 1e30;
        bool bestOwn = false;
        int a = -1, b = -1, big = 0;
        std::vector<uint8_t> counted(K + 1, 0);   // small named things of one colour count as one: three spears are "the spears"
        for (int i = 0; i < P; ++i) {
            if (area[i] > crumb * whole) ++big;
            else if (round == 2 && area[i] > 0) { const int c = named(i); if (c && !counted[c]) { counted[c] = 1; ++big; } }
        }
        double best = 1e30;
        for (int i = 0; i < P; ++i) for (const auto& e : side[i]) if (e.first > i) {
            const Side& x = e.second;
            const double less = std::min(area[i], area[e.first]), small = less / whole, neck = x.len / std::sqrt(less);   // a long border joins, a short one parts
            const double back = x.back / less, same = painted ? alike(i, e.first) : 0.5, says = x.known > 0.25 * x.len ? 0.5 * (x.parted / x.known + 1 - same) : 1 - same;
            double cost;
            if (round == 0) {
                if (back < 0.5) continue;
                cost = -back;
            } else if (round == 1) {
                if (says > 0.3 || neck < 0.25) continue;
                cost = says - 0.1 * std::min(neck, 4.0);
            } else {
                const double d = std::fabs(sum[i] / area[i] - sum[e.first] / area[e.first]), c = x.len > 0 ? x.crease / x.len : 0;
                if (x.len <= 0 && back < 0.5) continue;
                double around = 0, first = 0, second = 0;   // how much of the smaller one's border lies against the other
                for (const auto& o : side[area[i] < area[e.first] ? i : e.first]) { around += o.second.len; if (o.second.len > first) { second = first; first = o.second.len; } else second = std::max(second, o.second.len); }
                const bool band = painted && small < 0.03 && around / std::sqrt(less) > 4 && first + second > 0.85 * around;   // an elbow ring, a cuff: all border, between two others
                around = around > 0 ? x.len / around : 1;
                const double unlike = painted ? 0.3 + 0.2 * d + 0.2 * std::min(2.0, c) + says : 0.25 + d + 0.6 * std::min(2.0, c);
                cost = unlike * std::pow(small, painted ? 1 : 0.35) / (0.05 + neck * (painted ? 0.5 + 0.5 * around : 1)) * (back > 0.5 ? 0.1 : 1);
                const bool own = small <= crumb && named(area[i] < area[e.first] ? i : e.first);
                if (big <= most && (small > crumb || own) && !band) continue;
                if ((small < crumb && !own) || band) cost *= 0.02;   // crumbs first: they must not count as parts
                else if (says <= 0.5 && cost < plainBest) { plainBest = cost; plain = i; plainTo = e.first; }
                if (cost < best) bestOwn = own;
            }
            if (cost < best) { best = cost; a = i; b = e.first; }
        }
        if (a < 0) break;
        if (round == 2 && bestOwn && plain >= 0) { a = plain; b = plainTo; }
        join(a, b);
        if (painted) for (size_t k = 0; k < K; ++k) { shows[a * K + k] += shows[b * K + k]; shows[b * K + k] = 0; }
    }
    std::vector<int> out(F, 0);
    for (size_t i = 0; i < F; ++i) if (patch[i] >= 0) out[i] = to[patch[i]];
    return out;
}

}  // namespace split
