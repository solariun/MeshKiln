// MeshKiln - the pins that hold two pieces, and the holes they snap into. SPDX-License-Identifier: MIT
//
// A pin is a chamfered square bar, split into two springy prongs at each end. Each prong carries a bulge:
// it slides in over a gentle slope, the prongs close, and past the neck of the hole they open again into
// a chamber, where the bulge's steep side holds the piece. The prongs are as thin as they must be to close
// that far without breaking. Every piece keeps a flat joint, so it prints without support, and the pins
// print lying down, which is the strong way.
#pragma once
#include <manifold/manifold.h>

#include "Plan.h"

namespace split {

using manifold::Manifold;
using manifold::vec3;

struct Pin {
    double half, deep;   // half its width, and how far it goes into each piece
    double bulge;        // how far each prong stands out past the neck; 0 for a plain peg
    double slot() const { return deep - 0.3 - 0.8; }        // how deep the split is
    double at() const { return (deep - 0.3) * 0.62; }       // the bulge's crest
    double prong() const { const double l = slot(); return std::min(half - bulge - 0.1, std::max(0.8, 0.025 * l * l / (1.5 * std::max(0.01, bulge)))); }   // 2.5 % bend
};
inline std::vector<Pin> pinSizes() {
    std::vector<Pin> p;
    const double snap[][3] = {{4.0, 11.5, 0.5}, {4.0, 9.0, 0.45}, {3.2, 9.5, 0.45}, {3.2, 7.5, 0.4}, {2.5, 8.0, 0.4}, {2.5, 6.0, 0.35}, {2.0, 6.5, 0.35}, {2.0, 5.0, 0.3}, {1.6, 5.2, 0.28}, {1.6, 4.2, 0.22}, {1.35, 3.8, 0.18}};
    for (const auto& s : snap) p.push_back({s[0], s[1], s[2]});
    for (double s : {3.2, 2.5, 2.0, 1.6, 1.25}) p.push_back({s, std::max(1.9, s * 0.9), 0});   // shallow: thin pieces
    p.push_back({1.25, 3.4, 0}); p.push_back({1.0, 2.6, 0});
    return p;
}

// A bar across z from a to b, its half width x by y, corners cut.
inline void ring(std::vector<vec3>& p, double x, double y, double z) {
    const double c = 0.3 * std::min(x, y);
    for (int i = -1; i <= 1; i += 2) for (int j = -1; j <= 1; j += 2) { p.push_back({i * x, j * (y - c), z}); p.push_back({i * (x - c), j * y, z}); }
}
inline Manifold bar(double x, double y, double a, double b) { std::vector<vec3> p; ring(p, x, y, a); ring(p, x, y, b); return Manifold::Hull(p); }

// The bulge along z, seen from the middle of the pin: a steep side that holds, a crest, a long slope to the tip.
inline Manifold bulge(double x, double y, double out, double at, int e, double more) {
    std::vector<vec3> q;
    ring(q, x, y, e * (at - 0.8 * out - 0.15 - more)); ring(q, x + out, y, e * (at - 0.15 - more)); ring(q, x + out, y, e * (at + 0.15 + more)); ring(q, x, y, e * (at + 0.15 + 2.2 * out + more));
    return Manifold::Hull(q);
}
inline Manifold pinBody(const Pin& k) {   // along z, the middle at 0
    const double L = k.deep - 0.3, s = k.half, tip = std::min(0.5 * s, 0.3 * L);
    std::vector<vec3> p;
    ring(p, s * 0.78, s * 0.86, -L); ring(p, s, s, -L + tip); ring(p, s, s, L - tip); ring(p, s * 0.78, s * 0.86, L);
    Manifold m = Manifold::Hull(p);
    if (k.bulge <= 0) return m;
    for (int e = -1; e <= 1; e += 2) {
        m += bulge(s, s * 0.8, k.bulge, k.at(), e, 0);
        const double w = s - k.prong(), l = k.slot() + 1;
        m -= bar(w, 4 * s, e > 0 ? L - k.slot() : -L - 1, e > 0 ? L - k.slot() + l : -L + k.slot());
    }
    return m;
}
inline Manifold pinHole(const Pin& k, double fit) {
    const double s = k.half + fit, L = k.deep;
    Manifold m = bar(s, s, -L, L);
    if (k.bulge > 0) for (int e = -1; e <= 1; e += 2) m += bulge(s, s, k.bulge, k.at(), e, 0.08);
    std::vector<vec3> q;   // a lead-in, which also takes the first layer's bulge
    ring(q, s, s, -0.7); ring(q, s + 0.35, s + 0.35, -0.12); ring(q, s + 0.35, s + 0.35, 0.12); ring(q, s, s, 0.7);
    return m + Manifold::Hull(q);
}

struct Frame { Vec o, u, w, d; };   // where a pin sits: d is its length
inline Frame frame(Vec o, Vec d) { const Vec u = unit(cross(std::fabs(d.z) < 0.9 ? Vec{0, 0, 1} : Vec{1, 0, 0}, d)); return {o, u, cross(d, u), d}; }
inline Manifold put(const Manifold& m, const Frame& f) {
    return m.Transform(manifold::mat3x4(vec3(f.u.x, f.u.y, f.u.z), vec3(f.w.x, f.w.y, f.w.z), vec3(f.d.x, f.d.y, f.d.z), vec3(f.o.x, f.o.y, f.o.z)));
}

struct Joint { int part, to; Frame at; int size; };

// Room for a pin of this size here? Its hole must stay inside the two pieces, with a wall around it,
// and most of each half must be held by the piece it goes into.
inline bool room(const Grid& g, const Frame& f, const Pin& k, double fit, int p, const std::vector<uint8_t>& gone) {
    const double wall = std::min(0.85, 0.4 * k.half + 0.2), r = (k.half + fit + k.bulge) * 1.22, step = std::max(0.3, g.h * 0.7);
    for (int e = -1; e <= 1; e += 2) {
        // The far half may cross several pieces: they are all in place before this one arrives.
        const auto under = [&](int l) { return l >= 0 && !gone[l]; };
        const auto mine = [&](int l) { return e > 0 ? l == p : under(l); };
        const auto other = [&](int l) { return e > 0 ? under(l) : l == p; };
        int held = 0, all = 0;
        for (double t = 0; t <= k.deep + 0.8; t += step) {
            const Vec c = f.o + f.d * (e * t);
            const int m = g.find(c);
            if (!mine(m) && !(other(m) && t < 0.35 * k.deep)) return false;
            for (int ringNo = 0; ringNo < 2; ++ringNo) for (int i = 0; i < 12; ++i) {
                if (ringNo == 1 && t > k.deep) continue;
                const double a = i * M_PI / 6, rr = r + ringNo * wall;
                const int l = g.find(c + f.u * (rr * std::cos(a)) + f.w * (rr * std::sin(a)));
                if (!mine(l) && !other(l)) return false;
                if (ringNo == 0 && t <= k.deep) { ++all; held += mine(l); }
            }
        }
        if (held < 0.68 * all) return false;
    }
    return true;
}

inline std::vector<Joint> pins(Grid& g, const std::vector<Step>& steps, double fit) {
    std::vector<Joint> out;
    const std::vector<Pin> sizes = pinSizes();
    std::vector<uint8_t> gone(32768, 0);   // taken off already, this piece included
    std::vector<std::vector<std::pair<int, std::vector<Vec>>>> spots(steps.size());
    for (size_t s = 0; s < steps.size(); ++s) {
        gone[steps[s].part] = 1;
        std::vector<std::vector<Vec>> by(32768);
        for (size_t i = 0; i < g.part.size(); ++i) if (g.part[i] == steps[s].part)
            g.around(i, [&](size_t j) { const int q = g.part[j]; if (q >= 0 && !gone[q]) by[q].push_back((g.center(i) + g.center(j)) * 0.5); });
        for (int q = 0; q < (int)by.size(); ++q) if (!by[q].empty()) spots[s].push_back({q, by[q]});
        std::sort(spots[s].begin(), spots[s].end(), [](const std::pair<int, std::vector<Vec>>& a, const std::pair<int, std::vector<Vec>>& b) { return a.second.size() > b.second.size(); });
    }
    for (size_t s = steps.size(); s-- > 0; gone[steps[s].part] = 0) for (const auto& c : spots[s]) {   // the body gets its pins first
        const int p = steps[s].part, q = c.first;
        const Vec d = steps[s].away;
        Vec mid = {0, 0, 0};
        for (const Vec& v : c.second) mid = mid + v * (1.0 / c.second.size());
        std::vector<Vec> first = c.second;
        std::sort(first.begin(), first.end(), [&](const Vec& a, const Vec& b) { return length(a - mid) < length(b - mid); });
        const size_t hop = std::max<size_t>(1, first.size() / 1500);
        const double contact = c.second.size() * g.h * g.h;
        const auto seek = [&](size_t from, size_t to, const std::function<bool(Vec, const Pin&)>& ok) {
            for (size_t k = from; k < to; ++k) {
                if (sizes[k].half * sizes[k].half * 4 > 0.6 * contact) continue;
                for (size_t i = 0; i < first.size(); i += hop) if (ok(first[i], sizes[k]) && room(g, frame(first[i], d), sizes[k], fit, p, gone)) { out.push_back({p, q, frame(first[i], d), (int)k}); return true; }
            }
            return false;
        };
        const auto mark = [&]() {   // no other pin may come through here
            const Joint& j = out.back();
            const Pin& k = sizes[j.size];
            const double r = k.half * 1.42 + 0.9;
            for (size_t i = 0; i < g.part.size(); ++i) if (g.part[i] >= 0) {
                const Vec v = g.center(i) - j.at.o;
                if (std::fabs(dot(v, j.at.d)) < k.deep + 0.9 && std::fabs(dot(v, j.at.u)) < r && std::fabs(dot(v, j.at.w)) < r) g.part[i] = -2;
            }
        };
        if (!seek(0, sizes.size(), [](Vec, const Pin&) { return true; })) continue;
        const Joint one = out.back();
        mark();
        // A long joint gets a second pin, far from the first, so that it cannot swing.
        const double apart = 7 * sizes[one.size].half;
        if (seek(one.size, std::min(sizes.size(), (size_t)one.size + 5), [&](Vec v, const Pin& k) { (void)k; return length(v - one.at.o) > apart; })) mark();
        break;
    }
    return out;
}

// A small block with one hole for each of five gaps, marked with one to five dots, and two pins: printed
// first, it says which gap holds on this printer.
inline const std::vector<double>& testFits() { static const std::vector<double> f = {0.05, 0.10, 0.15, 0.20, 0.28}; return f; }
inline Manifold testBlock(const Pin& k) {
    const double step = 2 * k.half + 5, high = k.deep + 2, wide = 2 * k.half + 8;
    Manifold m = Manifold::Cube({step * testFits().size() + 1, wide, high});
    for (size_t i = 0; i < testFits().size(); ++i) {
        const double x = 0.5 + step * (i + 0.5);
        m -= pinHole(k, testFits()[i]).Translate({x, wide / 2 + 0.8, high});
        for (size_t d = 0; d <= i; ++d) m -= Manifold::Cube({0.9, 0.9, 1.2}).Translate({x - 0.45 + (d - i / 2.0) * 1.5, 0.9, high - 0.6});
    }
    return m;
}

}  // namespace split
