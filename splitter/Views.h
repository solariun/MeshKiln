// MeshKiln - the same four pictures of a model, drawn for the picture model and read back from it.
// Front, right, back and left in one sheet of 2 x 2, at one scale. SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace split {

struct Vec { double x, y, z; };
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, double k) { return {a.x * k, a.y * k, a.z * k}; }
inline double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(Vec a) { return std::sqrt(dot(a, a)); }
inline Vec unit(Vec a) { const double l = length(a); return l > 0 ? a * (1 / l) : a; }

struct Surface {   // millimetres, Z up, front toward -Y
    std::vector<Vec> v;
    std::vector<uint32_t> f;   // three per face
    size_t faces() const { return f.size() / 3; }
    Vec at(size_t face, int k) const { return v[f[face * 3 + k]]; }
    Vec center(size_t i) const { return (at(i, 0) + at(i, 1) + at(i, 2)) * (1.0 / 3); }
    Vec across(size_t i) const { return cross(at(i, 1) - at(i, 0), at(i, 2) - at(i, 0)); }   // twice the area long
};

struct Views {
    static const int kViews = 4;
    int cell;                 // pixels of one view
    double scale;             // pixels per mm
    Vec mid;
    std::vector<float> depth; // kViews * cell * cell, larger is nearer; -1e30 is background
    std::vector<uint32_t> face;

    static Vec toward(int k) { const Vec d[] = {{0, -1, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}}; return d[k]; }   // to the eye
    static Vec right(int k) { const Vec d[] = {{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}}; return d[k]; }

    Vec project(int k, Vec p) const {   // x, y in pixels of the view, z toward the eye
        const Vec q = p - mid;
        return {cell / 2.0 + dot(q, right(k)) * scale, cell / 2.0 - q.z * scale, dot(q, toward(k))};
    }

    Views(const Surface& s, int cell_) : cell(cell_), depth((size_t)kViews * cell_ * cell_, -1e30f), face(depth.size(), ~0u) {
        Vec lo = {1e30, 1e30, 1e30}, hi = {-1e30, -1e30, -1e30};
        for (const Vec& p : s.v) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        mid = (lo + hi) * 0.5;
        scale = cell * 0.92 / std::max(hi.z - lo.z, std::max(hi.x - lo.x, hi.y - lo.y));
        for (int k = 0; k < kViews; ++k)
            for (size_t i = 0; i < s.faces(); ++i) {
                const Vec a = project(k, s.at(i, 0)), b = project(k, s.at(i, 1)), c = project(k, s.at(i, 2));
                const double area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
                if (std::fabs(area) < 1e-12) continue;
                const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, c.x}))), x1 = std::min(cell - 1, (int)std::ceil(std::max({a.x, b.x, c.x})));
                const int y0 = std::max(0, (int)std::floor(std::min({a.y, b.y, c.y}))), y1 = std::min(cell - 1, (int)std::ceil(std::max({a.y, b.y, c.y})));
                for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                    const double px = x + 0.5, py = y + 0.5;
                    const double u = ((b.x - px) * (c.y - py) - (c.x - px) * (b.y - py)) / area;
                    const double w = ((c.x - px) * (a.y - py) - (a.x - px) * (c.y - py)) / area;
                    if (u < 0 || w < 0 || u + w > 1) continue;
                    const float z = (float)(u * a.z + w * b.z + (1 - u - w) * c.z);
                    const size_t at = ((size_t)k * cell + y) * cell + x;
                    if (z > depth[at]) { depth[at] = z; face[at] = (uint32_t)i; }
                }
            }
    }

    // A grey figure on white, RGB, 2 * cell on a side.
    std::vector<unsigned char> sheet(const Surface& s) const {
        std::vector<unsigned char> out((size_t)cell * cell * 12, 255);
        for (int k = 0; k < kViews; ++k) for (int y = 0; y < cell; ++y) for (int x = 0; x < cell; ++x) {
            const uint32_t i = face[((size_t)k * cell + y) * cell + x];
            if (i == ~0u) continue;
            const Vec n = unit(s.across(i));
            const Vec light = unit(toward(k) + right(k) * -0.5 + Vec{0, 0, 0.7});
            const double shade = 50 + 60 * std::max(0.0, dot(n, toward(k))) + 105 * std::max(0.0, dot(n, light));
            unsigned char* p = &out[pixel(k, x, y) * 3];
            p[0] = p[1] = p[2] = (unsigned char)std::min(225.0, shade);
        }
        return out;
    }
    size_t pixel(int k, int x, int y) const { return (size_t)(y + k / 2 * cell) * 2 * cell + x + k % 2 * cell; }
};

}  // namespace split
