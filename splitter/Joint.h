// MeshKiln - the pins that hold two pieces, and the holes they snap into. SPDX-License-Identifier: MIT
//
// A pin is a chamfered square bar, split into two springy prongs at each end. Each prong carries a bulge:
// it slides in over a gentle slope, the prongs close, and past the neck of the hole they open again into
// a chamber, where the bulge's steep side holds the piece. The prongs are as thin as they must be to close
// that far without breaking. Every piece keeps a flat joint, so it prints without support, and the pins
// print lying down, which is the strong way.
// Where one of the two pieces is too thin for a hole, the pin is part of it: a stud with the same prongs
// at its one end, which clicks into the thicker piece.
#pragma once
#include <manifold/manifold.h>

#include "Plan.h"

namespace split {

using manifold::Manifold;
using manifold::vec3;

struct Pin {
    double half, deep;   // half its width, and how far it goes into each piece
    double bulge;        // how far each prong stands out past the neck; 0 for a plain peg
    double strain = 0.025;   // how far a prong may bend
    double slot() const { return deep - 0.3 - 0.8; }        // how deep the split is
    double at() const { return (deep - 0.3) * 0.62; }       // the bulge's crest
    double prong() const { const double l = slot(); return std::min(half - bulge - 0.1, std::max(0.8, strain * l * l / (1.5 * std::max(0.01, bulge)))); }   // 2.5 % bend
};
inline std::vector<Pin> pinSizes() {
    std::vector<Pin> p;
    const double snap[][3] = {{4.0, 11.5, 0.5}, {4.0, 9.0, 0.45}, {3.2, 9.5, 0.45}, {3.2, 7.5, 0.4}, {2.5, 8.0, 0.4}, {2.5, 6.0, 0.35}, {2.0, 6.5, 0.35}, {2.0, 5.0, 0.3}, {1.6, 5.2, 0.28}, {1.6, 4.2, 0.22}, {1.35, 3.8, 0.18}};
    for (const auto& s : snap) p.push_back({s[0], s[1], s[2]});
    for (double s : {3.2, 2.5, 2.0, 1.6, 1.25}) p.push_back({s, std::max(1.9, s * 0.9), 0});   // shallow: thin pieces
    p.push_back({1.25, 3.4, 0}); p.push_back({1.0, 2.6, 0});
    return p;
}

// Studs often stand up when printed, so their prongs bend less.
inline std::vector<Pin> studSizes() {
    std::vector<Pin> p;
    const double snap[][3] = {{3.2, 7.5, 0.36}, {2.5, 7.0, 0.34}, {2.5, 5.6, 0.3}, {2.0, 5.6, 0.3}, {2.0, 4.6, 0.26}, {1.6, 4.8, 0.25}, {1.6, 4.0, 0.22}, {1.3, 5.0, 0.23}, {1.3, 4.0, 0.21}, {1.3, 3.4, 0.2}, {1.05, 4.6, 0.21}, {1.05, 3.4, 0.2}};
    for (const auto& s : snap) p.push_back({s[0], s[1], s[2], 0.02});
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

constexpr double kRoot = 1.2;   // how far a stud reaches into its own piece
inline Manifold studBody(const Pin& k) {   // along z: the root below 0, the prongs above
    const double L = k.deep - 0.3, s = k.half, tip = std::min(0.5 * s, 0.3 * L);
    std::vector<vec3> p, q;
    ring(p, s, s, -kRoot); ring(p, s, s, L - tip); ring(p, s * 0.78, s * 0.86, L);
    ring(q, s + 0.2, s + 0.2, -0.2); ring(q, s + 0.2, s + 0.2, 0); ring(q, s, s, 0.45);   // a wider foot, where it would break
    const double w = s - k.prong();
    return Manifold::Hull(p) + Manifold::Hull(q) + bulge(s, s * 0.8, k.bulge, k.at(), 1, 0) - bar(w, 4 * s, L - k.slot(), L + 1);
}
inline Manifold studHole(const Pin& k, double fit) {
    const double s = k.half + fit;
    std::vector<vec3> q;
    ring(q, s + 0.35, s + 0.35, -kRoot - fit); ring(q, s + 0.35, s + 0.35, 0.12); ring(q, s, s, 0.7);
    return bar(s, s, -kRoot, k.deep) + bulge(s, s, k.bulge, k.at(), 1, 0.08) + Manifold::Hull(q);
}

struct Frame { Vec o, u, w, d; };   // where a pin sits: d is its length
inline Frame frame(Vec o, Vec d) { const Vec u = unit(cross(std::fabs(d.z) < 0.9 ? Vec{0, 0, 1} : Vec{1, 0, 0}, d)); return {o, u, cross(d, u), d}; }
inline Manifold put(const Manifold& m, const Frame& f) {
    return m.Transform(manifold::mat3x4(vec3(f.u.x, f.u.y, f.u.z), vec3(f.w.x, f.w.y, f.w.z), vec3(f.d.x, f.d.y, f.d.z), vec3(f.o.x, f.o.y, f.o.z)));
}

struct Joint {
    int part, to; Frame at; int size;   // at: from the joint toward the way out
    int stud;                           // 0 a loose pin, 1 grown on `part`, -1 grown on `to`
    Pin pin() const { return stud ? studSizes()[size] : pinSizes()[size]; }
    Frame snap() const { return frame(at.o, stud > 0 ? at.d * -1 : at.d); }   // a stud's own way: toward its prongs
};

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
        // The bulges push against the neck on two sides: there must be something there.
        if (k.bulge > 0) for (double t = 0.35 * k.at(); t <= k.at() + 0.3; t += 0.3) for (int i = -1; i <= 1; i += 2) for (int j = -1; j <= 1; ++j)
            if (!mine(g.find(f.o + f.d * (e * t) + f.u * (i * (k.half + fit + 0.35)) + f.w * (0.6 * k.half * j)))) return false;
    }
    return true;
}

enum Way { kAlone, kShared, kThin };   // held by one piece; by several together; and through a neck too thin for a hole
// Room for a stud: its prongs must stay inside the thicker piece like a pin's, its foot must stand on its own one,
// and no piece that arrives in between may run into it. kThin: near the joint there may be no wall at all, and the
// stud then takes the place of that bit, such as the grip of a sword between its guard and the fist.
inline bool roomStud(const Grid& g, Vec o, Vec d, const Pin& k, double fit, int p, int q, int stud, Way way, const std::vector<uint8_t>& gone, const std::vector<Step>& later) {
    const Frame f = frame(o, stud > 0 ? d * -1 : d);
    const double wall = std::min(0.85, 0.4 * k.half + 0.2), r = (k.half + fit + k.bulge) * 1.22, step = std::max(0.3, g.h * 0.7);
    const auto into = [&](int l) { return stud > 0 ? l >= 0 && !gone[l] : l == p; };
    const int own = stud > 0 ? p : q;
    int held = 0, all = 0;
    for (double t = 0; t <= k.deep + 0.8; t += step) for (int ringNo = -1; ringNo < 2; ++ringNo) for (int i = 0; i < (ringNo < 0 ? 1 : 12); ++i) {
        if (ringNo == 1 && t > k.deep) continue;
        const double a = i * M_PI / 6, rr = ringNo < 0 ? 0 : r + ringNo * wall;
        const int l = g.find(f.o + f.d * t + f.u * (rr * std::cos(a)) + f.w * (rr * std::sin(a)));
        const bool early = t < 0.35 * k.deep;
        if (!into(l) && !(early && (l == own || (way == kThin && l == -1 && ringNo >= 0)))) return false;
        if (ringNo == 0 && t <= k.deep && !(way == kThin && early)) { ++all; held += into(l); }
    }
    if (held < 0.75 * all) return false;
    // The bulges push against the neck on two sides: there must be something there.
    for (double t = way == kThin ? 0.6 * k.at() : 0.35 * k.at(); t <= k.at() + 0.3; t += 0.3) for (int i = -1; i <= 1; i += 2) for (int j = -1; j <= 1; ++j) {
        const int l = g.find(f.o + f.d * t + f.u * (i * (k.half + fit + 0.35)) + f.w * (0.6 * k.half * j));
        if (way == kAlone ? l != (stud > 0 ? q : p) : !into(l)) return false;
    }
    // On its way out it must not run into what stays.
    if (stud > 0) for (double t = kRoot + 0.3; t < 80; t += g.h) for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j)
        if (into(g.find(f.o - f.d * t + f.u * ((k.half + k.bulge) * i) + f.w * (k.half * j)))) return false;

    int stands = 0, feet = 0;
    for (double t = 0.3; t <= 1.0; t += 0.35) for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j) { ++feet; stands += g.find(f.o - f.d * t + f.u * (0.8 * k.half * i) + f.w * (0.8 * k.half * j)) == own; }
    if (stands < 0.7 * feet) return false;
    if (stud < 0) for (double t = 0.5; t <= k.deep; t += step) for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j) {
        const Vec v = f.o + f.d * t + f.u * (r * i) + f.w * (r * j);
        for (const Step& s : later) for (double far = g.h; far < 60; far += g.h) {
            const int l = s.part == q ? g.find(v + s.away * far) : g.find(v - s.away * far);
            if (s.part == q ? l >= 0 && !gone[l] && l != q : l == s.part) return false;
        }
    }
    return true;
}

// Every piece gets the first that fits: a loose pin that clicks, a stud that clicks, a plain peg.
inline std::vector<Joint> pins(Grid& g, const std::vector<Step>& steps, double fit) {
    std::vector<Joint> out;
    const std::vector<Pin> sizes = pinSizes(), studs = studSizes();
    const size_t clicks = std::find_if(sizes.begin(), sizes.end(), [](const Pin& k) { return k.bulge <= 0; }) - sizes.begin();
    std::vector<uint8_t> gone(32768, 0);   // taken off already, this piece included
    struct Spot { int to; std::vector<Vec> at; };
    std::vector<std::vector<Spot>> spots(steps.size());
    for (size_t s = 0; s < steps.size(); ++s) {
        gone[steps[s].part] = 1;
        std::map<int, std::vector<Vec>> by;
        for (size_t i = 0; i < g.part.size(); ++i) if (g.part[i] == steps[s].part)
            g.around(i, [&](size_t j) { const int q = g.part[j]; if (q >= 0 && !gone[q]) by[q].push_back((g.center(i) + g.center(j)) * 0.5); });
        for (auto& t : by) {
            Vec mid = {0, 0, 0};
            for (const Vec& v : t.second) mid = mid + v * (1.0 / t.second.size());
            std::sort(t.second.begin(), t.second.end(), [&](const Vec& a, const Vec& b) { return length(a - mid) < length(b - mid); });
            spots[s].push_back({t.first, t.second});
        }
        std::sort(spots[s].begin(), spots[s].end(), [](const Spot& a, const Spot& b) { return a.at.size() > b.at.size(); });
    }
    for (size_t s = steps.size(); s-- > 0; gone[steps[s].part] = 0) {   // the body gets its pins first
        const int p = steps[s].part;
        const Vec d = steps[s].away;
        const std::vector<Step> later(steps.begin() + s + 1, steps.end());
        // Tries the sizes from..to on one joint; ok says whether a place may be used.
        const auto seek = [&](const Spot& c, int side, Way way, size_t from, size_t to, const std::function<bool(Vec)>& ok) {
            const size_t hop = std::max<size_t>(1, c.at.size() / 1500);
            const double contact = c.at.size() * g.h * g.h;
            const bool stud = side != 0;
            for (size_t k = from; k < to; ++k) {
                const Pin& pin = stud ? studs[k] : sizes[k];
                if (pin.half * pin.half * 4 > (stud ? 0.9 : 0.6) * contact) continue;
                for (size_t i = 0; i < c.at.size(); i += hop) {
                    if (!ok(c.at[i])) continue;
                    const Frame f = frame(c.at[i], d);
                    if (stud ? !roomStud(g, c.at[i], d, pin, fit, p, c.to, side, way, gone, later) : !room(g, f, pin, fit, p, gone)) continue;
                    out.push_back({p, c.to, f, (int)k, side});
                    const double r = pin.half * 1.42 + 0.9;   // no other pin may come through here
                    for (size_t n = 0; n < g.part.size(); ++n) if (g.part[n] >= 0) {
                        const Vec v = g.center(n) - f.o;
                        if (std::fabs(dot(v, f.d)) < pin.deep + 0.9 && std::fabs(dot(v, f.u)) < r && std::fabs(dot(v, f.w)) < r) g.part[n] = -2;
                    }
                    return true;
                }
            }
            return false;
        };
        const auto any = [](Vec) { return true; };
        std::map<int, size_t> cells;
        for (int16_t l : g.part) if (l >= 0) ++cells[l];
        // A long joint gets a second one, far from the first, so that it cannot swing.
        const auto twice = [&](const Spot& c, int side, Way way, size_t from, size_t to, size_t end) {
            if (!seek(c, side, way, from, to, any)) return false;
            const Joint one = out.back();
            const double apart = 7 * one.pin().half;
            seek(c, side, way, one.size, std::min(end, (size_t)one.size + 5), [&](Vec v) { return length(v - one.at.o) > apart; });
            return true;
        };
        const auto loose = [&](size_t from, size_t to) { for (const Spot& c : spots[s]) if (twice(c, 0, kShared, from, to, to)) return true; return false; };
        // The largest stud first; on the smaller piece it may be a little smaller, since that one is easier to
        // lay down with the stud up.
        const auto grown = [&](Way way) {
            const size_t bonus = 5;
            for (size_t k = 0; k < studs.size() + bonus; ++k) for (const Spot& c : spots[s]) {
                const int small = cells[p] <= cells[c.to] ? 1 : -1;
                if (k < studs.size() && twice(c, small, way, k, k + 1, studs.size())) return true;
                if (k >= bonus && twice(c, -small, way, k - bonus, k - bonus + 1, studs.size())) return true;
            }
            return false;
        };
        loose(0, clicks) || grown(kAlone) || grown(kShared) || grown(kThin) || loose(clicks, sizes.size());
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
