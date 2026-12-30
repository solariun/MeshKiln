// SPDX-License-Identifier: MIT
#include "Mesh.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdint.h>
#include <unordered_map>

#include "Stb.h"
#include "Util.h"

namespace mk {

namespace {
uint32_t u32(const char* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }   // both targets are little endian

struct View { const char* p; size_t count, stride; int comp; };

// One accessor of a GLB, checked against the binary chunk.
bool viewOf(const Json& doc, const char* bin, size_t binSize, int index, int width, View& out) {
    if (index < 0) return false;
    const Json& a = doc.get("accessors").at((size_t)index);
    const double view = a.get("bufferView").asNumber(-1);
    if (!(view >= 0 && view < 1e6)) return false;
    const Json& b = doc.get("bufferViews").at((size_t)view);
    if (!a.isObject() || !b.isObject() || b.get("buffer").asNumber() != 0) return false;
    out.comp = (int)a.get("componentType").asNumber();
    const size_t unit = out.comp == 5126 || out.comp == 5125 ? 4 : out.comp == 5123 ? 2 : out.comp == 5121 ? 1 : 0;
    const double count = a.get("count").asNumber(-1), off = b.get("byteOffset").asNumber() + a.get("byteOffset").asNumber();
    const double stride = b.get("byteStride").asNumber((double)unit * width);
    if (!unit || count < 1 || off < 0 || stride < (double)unit * width) return false;
    if (off + stride * (count - 1) + (double)unit * width > (double)binSize) return false;
    out.p = bin + (size_t)off;
    out.count = (size_t)count;
    out.stride = (size_t)stride;
    return true;
}

void bounds(const Mesh& m, float lo[3], float hi[3]) {
    for (int c = 0; c < 3; ++c) { lo[c] = 1e30f; hi[c] = -1e30f; }
    for (size_t i = 0; i < m.pos.size(); ++i) {
        lo[i % 3] = std::min(lo[i % 3], m.pos[i]);
        hi[i % 3] = std::max(hi[i % 3], m.pos[i]);
    }
}

bool sane(const Mesh& m, std::string& err) {
    if (m.tri.empty()) { err = "The model has no triangles."; return false; }
    for (size_t i = 0; i < m.pos.size(); ++i)
        if (!std::isfinite(m.pos[i])) { err = "The model has invalid coordinates."; return false; }
    return true;
}

unsigned addVertex(Mesh& m, double x, double y, double z) {
    m.pos.push_back((float)x); m.pos.push_back((float)y); m.pos.push_back((float)z);
    if (!m.uv.empty()) { m.uv.push_back(0); m.uv.push_back(0); }
    return (unsigned)(m.pos.size() / 3 - 1);
}
void addTri(Mesh& m, unsigned a, unsigned b, unsigned c) { m.tri.push_back(a); m.tri.push_back(b); m.tri.push_back(c); }

// A closed prism from z = 0 to h: an ellipse of many sides, or a rectangle.
void addBase(Mesh& m, bool round, double rx, double ry, double h) {
    std::vector<std::pair<double, double> > rim;
    if (round) for (int i = 0; i < 128; ++i) {
        const double a = 2 * M_PI * i / 128;
        rim.push_back(std::make_pair(rx * std::cos(a), ry * std::sin(a)));
    } else {
        rim.push_back(std::make_pair(-rx, -ry)); rim.push_back(std::make_pair(rx, -ry));
        rim.push_back(std::make_pair(rx, ry)); rim.push_back(std::make_pair(-rx, ry));
    }
    const unsigned n = (unsigned)rim.size(), first = (unsigned)(m.pos.size() / 3);
    for (unsigned i = 0; i < n; ++i) { addVertex(m, rim[i].first, rim[i].second, 0); addVertex(m, rim[i].first, rim[i].second, h); }
    const unsigned bottom = addVertex(m, 0, 0, 0), top = addVertex(m, 0, 0, h);
    for (unsigned i = 0; i < n; ++i) {
        const unsigned a = first + 2 * i, b = first + 2 * ((i + 1) % n);
        addTri(m, a, b, b + 1); addTri(m, a, b + 1, a + 1);
        addTri(m, bottom, b, a); addTri(m, top, a + 1, b + 1);
    }
}

struct Key {
    float x, y, z;
    bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; }
};
struct KeyHash {
    size_t operator()(const Key& k) const {
        uint32_t a[3];
        std::memcpy(a, &k, 12);
        uint64_t h = 1469598103934665603ULL;
        for (int i = 0; i < 3; ++i) { h ^= a[i]; h *= 1099511628211ULL; h ^= h >> 29; }
        return (size_t)h;
    }
};

void normalOf(const float* a, const float* b, const float* c, float n[3]) {
    const float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    n[0] = u[1] * v[2] - u[2] * v[1]; n[1] = u[2] * v[0] - u[0] * v[2]; n[2] = u[0] * v[1] - u[1] * v[0];
}
void unit(float n[3]) {
    const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l > 0) { n[0] /= l; n[1] /= l; n[2] /= l; }
}
}  // namespace

bool loadGlb(const std::string& path, Mesh& m, std::string& err) {
    std::string d;
    m = Mesh();
    err = "The engine's model file could not be read.";
    if (!readFile(path, d) || d.size() < 28 || u32(&d[0]) != 0x46546C67) return false;
    const size_t jl = u32(&d[12]);
    if (u32(&d[16]) != 0x4E4F534A || 20 + jl + 8 > d.size()) return false;
    const size_t bl = u32(&d[20 + jl]);
    if (28 + jl + bl > d.size()) return false;
    Json doc;
    if (!Json::parse(d.substr(20, jl), doc)) return false;
    const char* bin = d.data() + 28 + jl;
    // The engine writes one untransformed node, so nodes are not walked.
    const Json& meshes = doc.get("meshes");
    for (size_t a = 0; a < meshes.size(); ++a) {
        const Json& prims = meshes.at(a).get("primitives");
        for (size_t b = 0; b < prims.size(); ++b) {
            const Json& pr = prims.at(b);
            View p, t, ix;
            if (!viewOf(doc, bin, bl, (int)pr.get("attributes").get("POSITION").asNumber(-1), 3, p) || p.comp != 5126) return false;
            if (!viewOf(doc, bin, bl, (int)pr.get("indices").asNumber(-1), 1, ix) || ix.comp == 5126) return false;
            const bool uv = viewOf(doc, bin, bl, (int)pr.get("attributes").get("TEXCOORD_0").asNumber(-1), 2, t) &&
                            t.comp == 5126 && t.count == p.count;
            const unsigned first = (unsigned)(m.pos.size() / 3);
            for (size_t i = 0; i < p.count; ++i) {
                float v[3];
                std::memcpy(v, p.p + i * p.stride, 12);
                m.pos.push_back(v[0]); m.pos.push_back(-v[2]); m.pos.push_back(v[1]);   // Y up -> Z up
                if (uv) { std::memcpy(v, t.p + i * t.stride, 8); m.uv.push_back(v[0]); m.uv.push_back(v[1]); }
            }
            for (size_t i = 0; i + 2 < ix.count; i += 3) for (int k = 0; k < 3; ++k) {
                const char* q = ix.p + (i + (size_t)k) * ix.stride;
                unsigned v = 0;
                if (ix.comp == 5125) v = u32(q);
                else if (ix.comp == 5123) { uint16_t s; std::memcpy(&s, q, 2); v = s; }
                else v = (unsigned char)*q;
                if (v >= p.count) return false;
                m.tri.push_back(first + v);
            }
        }
    }
    if (m.uv.size() / 2 != m.pos.size() / 3) m.uv.clear();
    return sane(m, err);
}

bool loadStl(const std::string& path, Mesh& m, std::string& err) {
    std::string d;
    m = Mesh();
    err = "This is not an STL file.";
    if (!readFile(path, d)) return false;
    const size_t n = d.size() >= 84 ? u32(&d[80]) : 0;
    std::vector<float> soup;
    if (d.size() >= 84 && 84 + (uint64_t)n * 50 == d.size()) {
        soup.resize(n * 9);
        for (size_t i = 0; i < n; ++i) std::memcpy(&soup[i * 9], &d[84 + i * 50 + 12], 36);
    } else if (startsWith(d, "solid")) {
        const char* p = d.c_str();
        while ((p = std::strstr(p, "vertex")) != NULL) {
            p += 6;
            for (int k = 0; k < 3; ++k) {
                char* e;
                soup.push_back((float)std::strtod(p, &e));
                if (e == p) return false;
                p = e;
            }
        }
        if (soup.size() % 9) return false;
    } else return false;
    std::unordered_map<Key, unsigned, KeyHash> seen;
    seen.reserve(soup.size() / 9);
    for (size_t i = 0; i < soup.size(); i += 3) {
        const Key k = {soup[i] + 0.0f, soup[i + 1] + 0.0f, soup[i + 2] + 0.0f};
        const std::pair<std::unordered_map<Key, unsigned, KeyHash>::iterator, bool> r =
            seen.insert(std::make_pair(k, (unsigned)(m.pos.size() / 3)));
        if (r.second) { m.pos.push_back(k.x); m.pos.push_back(k.y); m.pos.push_back(k.z); }
        m.tri.push_back(r.first->second);
    }
    return sane(m, err);
}

namespace {
// The surface softened or made crisper, without changing its size: -100 to 100, 0 leaves it alone.
// Smoothing is Taubin's: a step in, a slightly larger step out, so fine relief goes and the volume stays.
// Sharpening raises and lowers each point along the surface by what a much smoother copy lacks, never
// sideways, and never far: that keeps folds from turning over.
class Surface {
public:
    explicit Surface(Mesh& m) : m_(m), at_(m.pos.size() / 3) {
        std::unordered_map<Key, unsigned, KeyHash> seen;   // color seams split vertices; they must move together
        seen.reserve(at_.size());
        for (size_t i = 0; i < at_.size(); ++i) {
            const Key k = {m.pos[3 * i] + 0.0f, m.pos[3 * i + 1] + 0.0f, m.pos[3 * i + 2] + 0.0f};
            const unsigned id = (unsigned)seen.size();
            at_[i] = seen.insert(std::make_pair(k, id)).first->second;
            if (at_[i] == id) p_.insert(p_.end(), &m.pos[3 * i], &m.pos[3 * i] + 3);
        }
        const size_t n = p_.size() / 3;
        std::vector<std::pair<unsigned, unsigned> > e;
        e.reserve(m.tri.size() * 2);
        for (size_t t = 0; t < m.tri.size(); t += 3) for (int k = 0; k < 3; ++k) {
            const unsigned a = at_[m.tri[t + k]], b = at_[m.tri[t + (k + 1) % 3]];
            if (a != b) { e.push_back(std::make_pair(a, b)); e.push_back(std::make_pair(b, a)); }
        }
        std::sort(e.begin(), e.end());
        e.erase(std::unique(e.begin(), e.end()), e.end());
        first_.assign(n + 1, 0);
        next_.reserve(e.size());
        edge_ = 0;
        for (size_t i = 0; i < e.size(); ++i) {
            ++first_[e[i].first + 1]; next_.push_back(e[i].second);
            double d = 0;
            for (int c = 0; c < 3; ++c) { const double q = p_[3 * e[i].first + c] - p_[3 * e[i].second + c]; d += q * q; }
            edge_ += std::sqrt(d) / e.size();
        }
        for (size_t i = 0; i < n; ++i) first_[i + 1] += first_[i];
    }
    void work(int level, double height) {
        // Tuned on meshes with edges of 0.3 % of the height; coarser ones need fewer passes for the same look.
        const double fine = edge_ > 0 ? std::max(0.15, std::min(3.0, std::pow(0.0032 * height / edge_, 2))) : 1;
        if (level < 0) {
            // What still passes, and how often: between these points it changes evenly, so that every step shows a little more.
            static const double at[] = {0, 10, 25, 45, 60, 75, 100}, pass[] = {0.113, 0.113, 0.113, 0.113, 0.039, 0.02, 0.01}, turn[] = {1, 4, 14, 40, 60, 150, 400};
            int k = 1;
            while (k < 6 && -level > at[k]) ++k;
            const double t = (-level - at[k - 1]) / (at[k] - at[k - 1]), band = pass[k - 1] * std::pow(pass[k] / pass[k - 1], t);
            smooth(p_, -1 / (2 - band), turns(turn[k - 1] * std::pow(turn[k] / turn[k - 1], t) * fine));
        }
        else {
            std::vector<float> plain(p_), base(p_);
            smooth(plain, -0.53, turns(6 * fine));       // the steps of the voxels are not detail
            smooth(base, -0.503, turns(150 * fine));
            std::vector<float> n(base.size(), 0), h(p_.size() / 3), was;
            for (size_t t = 0; t < m_.tri.size(); t += 3) {
                const unsigned q[3] = {at_[m_.tri[t]], at_[m_.tri[t + 1]], at_[m_.tri[t + 2]]};
                float f[3];
                normalOf(&base[3 * q[0]], &base[3 * q[1]], &base[3 * q[2]], f);
                for (int k = 0; k < 3; ++k) for (int c = 0; c < 3; ++c) n[3 * q[k] + c] += f[c];
            }
            for (size_t i = 0; i < h.size(); ++i) {
                const double l = std::max(1e-12, std::sqrt((double)n[3 * i] * n[3 * i] + (double)n[3 * i + 1] * n[3 * i + 1] + (double)n[3 * i + 2] * n[3 * i + 2]));
                double d = 0;
                for (int c = 0; c < 3; ++c) { n[3 * i + c] = (float)(n[3 * i + c] / l); d += (plain[3 * i + c] - base[3 * i + c]) * (double)n[3 * i + c]; }
                h[i] = (float)d;
            }
            for (int r = 0; r < 3; ++r) {
                was = h;
                for (size_t i = 0; i < h.size(); ++i) {
                    if (first_[i] == first_[i + 1]) continue;
                    double s = 0;
                    for (unsigned k = first_[i]; k < first_[i + 1]; ++k) s += was[next_[k]];
                    h[i] = (float)(0.5 * was[i] + 0.5 * s / (first_[i + 1] - first_[i]));
                }
            }
            const double most = 0.0035 * height, much = 0.02 * level;
            for (size_t i = 0; i < h.size(); ++i) {
                const double d = most * std::tanh(much * h[i] / most);
                for (int c = 0; c < 3; ++c) p_[3 * i + c] = (float)(plain[3 * i + c] + d * n[3 * i + c]);
            }
        }
        for (size_t i = 0; i < at_.size(); ++i) for (int c = 0; c < 3; ++c) m_.pos[3 * i + c] = p_[3 * at_[i] + c];
    }

private:
    static int turns(double n) { return std::max(1, (int)(n + 0.5)); }
    void step(std::vector<float>& p, double by) {
        old_ = p;
        for (size_t i = 0; i + 1 < first_.size(); ++i) {
            const unsigned a = first_[i], b = first_[i + 1];
            if (a == b) continue;
            double s[3] = {0, 0, 0};
            for (unsigned k = a; k < b; ++k) for (int c = 0; c < 3; ++c) s[c] += old_[3 * next_[k] + c];
            for (int c = 0; c < 3; ++c) p[3 * i + c] = (float)(old_[3 * i + c] + by * (s[c] / (b - a) - old_[3 * i + c]));
        }
    }
    void smooth(std::vector<float>& p, double back, int n) { for (int i = 0; i < n; ++i) { step(p, 0.5); step(p, back); } }
    Mesh& m_;
    std::vector<unsigned> at_, first_, next_;
    std::vector<float> p_, old_;
    double edge_;
};
}  // namespace

namespace {
// The plane a model stands on: the lowest point in each cell of a grid under it, and the plane through the
// cells that agree. Look-alike builds a model as the camera of its picture saw it, so a statue drawn from a
// little above comes out leaning by as much: 13 and 14 degrees measured, where the other models stand level (E76).
// False where nothing level enough to stand on is found, or the lean is too small or too large to be one.
bool restPlane(const Mesh& m, double& a, double& b) {
    const int G = 48;
    float lo[3], hi[3];
    bounds(m, lo, hi);
    const double ex = hi[0] - lo[0], ey = hi[1] - lo[1], H = hi[2] - lo[2];
    if (m.tri.empty() || !(ex > 0) || !(ey > 0) || !(H > 0)) return false;
    std::vector<double> low(G * G, 1e300), px(G * G, 0), py(G * G, 0);   // the lowest point of each cell, and where it is
    for (size_t t = 0; t + 2 < m.tri.size(); t += 3) {
        const float* p = &m.pos[3 * (size_t)m.tri[t]], *q = &m.pos[3 * (size_t)m.tri[t + 1]], *r = &m.pos[3 * (size_t)m.tri[t + 2]];
        // A triangle wider than a cell is sampled as finely as the grid, so a model of few triangles counts too.
        const double wx = (std::max(p[0], std::max(q[0], r[0])) - std::min(p[0], std::min(q[0], r[0]))) / ex * G,
                     wy = (std::max(p[1], std::max(q[1], r[1])) - std::min(p[1], std::min(q[1], r[1]))) / ey * G;
        const int n = std::max(1, std::min(64, (int)std::ceil(std::max(wx, wy))));
        for (int i = 0; i <= n; ++i) for (int j = 0; i + j <= n; ++j) {
            const double u = (double)i / n, w = (double)j / n, s = 1 - u - w;
            const double x = s * p[0] + u * q[0] + w * r[0], y = s * p[1] + u * q[1] + w * r[1], z = s * p[2] + u * q[2] + w * r[2];
            const int ci = std::min(G - 1, std::max(0, (int)((x - lo[0]) / ex * G))), cj = std::min(G - 1, std::max(0, (int)((y - lo[1]) / ey * G)));
            if (z < low[ci * G + cj]) { low[ci * G + cj] = z; px[ci * G + cj] = x - lo[0] - ex / 2; py[ci * G + cj] = y - lo[1] - ey / 2; }
        }
    }
    std::vector<char> in(G * G, 0);
    size_t filled = 0;
    for (int c = 0; c < G * G; ++c) if (low[c] < 1e299) { ++filled; in[c] = low[c] < lo[2] + 0.15 * H; }
    double c0 = 0, rms = 0;
    size_t count = 0;
    int x0 = G, x1 = -1, y0 = G, y1 = -1;
    for (int round = 0; round < 8; ++round) {
        double sxx = 0, sxy = 0, sx = 0, syy = 0, sy = 0, sxz = 0, syz = 0, sz = 0, n = 0;
        for (int c = 0; c < G * G; ++c) if (in[c]) {
            const double x = px[c], y = py[c], z = low[c];
            sxx += x * x; sxy += x * y; sx += x; syy += y * y; sy += y; sxz += x * z; syz += y * z; sz += z; n += 1;
        }
        const double det = sxx * (syy * n - sy * sy) - sxy * (sxy * n - sy * sx) + sx * (sxy * sy - syy * sx);
        if (n < 3 || std::fabs(det) < 1e-12 * (std::fabs(sxx * syy * n) + 1e-300)) return false;
        a = (sxz * (syy * n - sy * sy) - sxy * (syz * n - sy * sz) + sx * (syz * sy - syy * sz)) / det;
        b = (sxx * (syz * n - sy * sz) - sxz * (sxy * n - sy * sx) + sx * (sxy * sz - syz * sx)) / det;
        c0 = (sxx * (syy * sz - sy * syz) - sxy * (sxy * sz - syz * sx) + sxz * (sxy * sy - syy * sx)) / det;
        bool same = true;
        count = 0; rms = 0; x0 = y0 = G; x1 = y1 = -1;
        for (int c = 0; c < G * G; ++c) {
            const double d = low[c] - (a * px[c] + b * py[c] + c0);
            const char now = low[c] < 1e299 && std::fabs(d) < 0.015 * H;
            if (now != in[c]) same = false;
            in[c] = now;
            if (now) { ++count; rms += d * d; x0 = std::min(x0, c / G); x1 = std::max(x1, c / G); y0 = std::min(y0, c % G); y1 = std::max(y1, c % G); }
        }
        if (same) break;
    }
    if (count < 12 || count * 30 < filled) return false;                                   // a tip or an edge is not a foot
    if ((double)(x1 - x0 + 1) * (y1 - y0 + 1) < 0.09 * G * G) return false;                   // under a third of the footprint each way
    if (std::sqrt(rms / count) > 0.006 * H) return false;                                  // not level in itself
    const double lean = std::atan(std::sqrt(a * a + b * b)) * 180 / M_PI;
    return lean >= 1 && lean <= 30;
}
}  // namespace

double lean(const Mesh& m, double* up) {
    double a = 0, b = 0;
    if (!restPlane(m, a, b)) return 0;
    const double l = std::sqrt(a * a + b * b + 1);
    if (up) { up[0] = -a / l; up[1] = -b / l; up[2] = 1 / l; }
    return std::atan(std::sqrt(a * a + b * b)) * 180 / M_PI;
}

// Turned until what it stands on lies level.
bool upright(Mesh& m) {
    double a = 0, b = 0;
    if (!restPlane(m, a, b)) return false;
    const double l = std::sqrt(a * a + b * b + 1), nx = -a / l, ny = -b / l, nz = 1 / l;   // the plane's own "up"
    const double s = std::sqrt(nx * nx + ny * ny), kx = ny / s, ky = -nx / s;             // the axis it is turned about
    for (size_t i = 0; i + 2 < m.pos.size(); i += 3) {
        const double x = m.pos[i], y = m.pos[i + 1], z = m.pos[i + 2], along = (kx * x + ky * y) * (1 - nz);
        m.pos[i] = (float)(x * nz + ky * z * s + kx * along);
        m.pos[i + 1] = (float)(y * nz - kx * z * s + ky * along);
        m.pos[i + 2] = (float)(z * nz + (kx * y - ky * x) * s);
    }
    return true;
}

bool place(Mesh& m, const Values& v, std::string& err) {
    if (!sane(m, err)) return false;
    if (on(v, "print.upright")) upright(m);   // before the turns asked for, which then start from a standing model
    const double rx = real(v, "print.rotate_x") * M_PI / 180, ry = real(v, "print.rotate_y") * M_PI / 180,
                 rz = real(v, "print.rotate_z") * M_PI / 180;
    const double cx = std::cos(rx), sx = std::sin(rx), cy = std::cos(ry), sy = std::sin(ry), cz = std::cos(rz), sz = std::sin(rz);
    const bool mirror = on(v, "print.mirror");
    for (size_t i = 0; i < m.pos.size(); i += 3) {
        double x = m.pos[i], y = m.pos[i + 1], z = m.pos[i + 2], t;
        if (mirror) x = -x;
        t = y * cx - z * sx; z = y * sx + z * cx; y = t;
        t = x * cy + z * sy; z = -x * sy + z * cy; x = t;
        t = x * cz - y * sz; y = x * sz + y * cz; x = t;
        m.pos[i] = (float)x; m.pos[i + 1] = (float)y; m.pos[i + 2] = (float)z;
    }
    if (mirror) for (size_t i = 0; i < m.tri.size(); i += 3) std::swap(m.tri[i + 1], m.tri[i + 2]);
    float lo[3], hi[3];
    const int sharp = integer(v, "print.sharp");
    if (sharp) {   // before the size is set, so the size stays the one asked for
        bounds(m, lo, hi);
        Surface(m).work(std::max(-100, std::min(100, sharp)), std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2])));
    }
    bounds(m, lo, hi);
    const double d[3] = {hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]};
    const std::string axis = text(v, "print.axis");
    const double side = axis == "width" ? d[0] : axis == "depth" ? d[1] : axis == "longest" ? std::max(d[0], std::max(d[1], d[2])) : d[2];
    if (side <= 0) { err = "The model is flat along the side to be sized."; return false; }
    const double k = real(v, "print.size") / side;
    const std::string base = text(v, "print.base");
    const double bh = base == "none" ? 0 : real(v, "print.base_height");
    // Sunk a little, so the two solids overlap and do not merely touch.
    const double lift = bh > 0 ? bh - std::min(bh * 0.5, 0.6) : 0;
    for (size_t i = 0; i < m.pos.size(); i += 3) {
        m.pos[i] = (float)((m.pos[i] - (lo[0] + hi[0]) / 2.0) * k);
        m.pos[i + 1] = (float)((m.pos[i + 1] - (lo[1] + hi[1]) / 2.0) * k);
        m.pos[i + 2] = (float)((m.pos[i + 2] - lo[2]) * k + lift);
    }
    if (bh > 0) {
        const double margin = real(v, "print.base_margin");
        // An ellipse through the corners of the footprint is sqrt(2) times its half sides.
        const double f = base == "round" ? std::sqrt(2.0) : 1.0;
        addBase(m, base == "round", d[0] * k / 2 * f + margin, d[1] * k / 2 * f + margin, bh);
    }
    return true;
}

Stats measure(const Mesh& m) {
    Stats s;
    float lo[3], hi[3];
    bounds(m, lo, hi);
    for (int c = 0; c < 3; ++c) s.size[c] = m.pos.empty() ? 0 : hi[c] - lo[c];
    s.triangles = m.triangles();
    // Same position, same vertex: color seams split vertices without opening the surface.
    std::unordered_map<Key, unsigned, KeyHash> seen;
    seen.reserve(m.pos.size() / 3);
    std::vector<unsigned> id(m.pos.size() / 3);
    for (size_t i = 0; i < id.size(); ++i) {
        const Key k = {m.pos[3 * i] + 0.0f, m.pos[3 * i + 1] + 0.0f, m.pos[3 * i + 2] + 0.0f};
        id[i] = seen.insert(std::make_pair(k, (unsigned)seen.size())).first->second;
    }
    std::vector<unsigned> root(seen.size());
    for (size_t i = 0; i < root.size(); ++i) root[i] = (unsigned)i;
    struct Find {
        static unsigned of(std::vector<unsigned>& r, unsigned a) {
            while (r[a] != a) { r[a] = r[r[a]]; a = r[a]; }
            return a;
        }
    };
    // Per undirected edge: uses in one direction minus the other, and uses in all.
    struct Edge { int dir, uses; Edge() : dir(0), uses(0) {} };
    std::unordered_map<uint64_t, Edge> edges;
    edges.reserve(m.tri.size() / 2 + 1);
    double vol = 0, area = 0;
    for (size_t i = 0; i < m.tri.size(); i += 3) {
        const float *a = &m.pos[3 * m.tri[i]], *b = &m.pos[3 * m.tri[i + 1]], *c = &m.pos[3 * m.tri[i + 2]];
        float n[3];
        normalOf(a, b, c, n);
        area += 0.5 * std::sqrt((double)n[0] * n[0] + (double)n[1] * n[1] + (double)n[2] * n[2]);
        vol += ((double)a[0] * n[0] + (double)a[1] * n[1] + (double)a[2] * n[2]) / 6;
        const unsigned q[3] = {id[m.tri[i]], id[m.tri[i + 1]], id[m.tri[i + 2]]};
        if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) continue;
        for (int k = 0; k < 3; ++k) {
            const unsigned u = q[k], w = q[(k + 1) % 3];
            Edge& e = edges[((uint64_t)std::min(u, w) << 32) | std::max(u, w)];
            e.dir += u < w ? 1 : -1;
            ++e.uses;
            root[Find::of(root, u)] = Find::of(root, w);
        }
    }
    s.openEdges = s.badEdges = 0;
    for (std::unordered_map<uint64_t, Edge>::const_iterator i = edges.begin(); i != edges.end(); ++i) {
        if (i->second.uses % 2) ++s.openEdges;
        else if (i->second.dir != 0) ++s.badEdges;
    }
    std::vector<char> used(root.size(), 0);
    for (size_t i = 0; i < m.tri.size(); i += 3) {   // a triangle without area is no shell
        const unsigned a = id[m.tri[i]], b = id[m.tri[i + 1]], c = id[m.tri[i + 2]];
        if (a != b && b != c && a != c) used[Find::of(root, a)] = 1;
    }
    s.pieces = (int)std::count(used.begin(), used.end(), 1);
    s.watertight = s.triangles > 0 && s.openEdges == 0 && s.badEdges == 0;
    s.volume = std::fabs(vol) / 1000;
    s.area = area / 100;
    return s;
}

Json statsJson(const Stats& s) {
    Json j = Json::object();
    Json d = Json::array();
    for (int i = 0; i < 3; ++i) d.push(std::floor(s.size[i] * 100 + 0.5) / 100);
    j.set("size", d).set("volume", s.volume).set("area", s.area).set("triangles", s.triangles);
    j.set("open_edges", s.openEdges).set("bad_edges", s.badEdges).set("pieces", s.pieces).set("watertight", s.watertight);
    return j;
}

bool writeStl(const std::string& path, const Mesh& m, bool ascii) {
    std::string d;
    if (ascii) d = "solid meshkiln\n";
    else {
        d.reserve(84 + m.triangles() * 50);
        d.assign(80, 0);
        const char head[] = "MeshKiln binary STL, millimetres";   // must not begin with "solid"
        std::memcpy(&d[0], head, sizeof head - 1);
        const uint32_t n = (uint32_t)m.triangles();
        d.append((const char*)&n, 4);
    }
    for (size_t i = 0; i < m.tri.size(); i += 3) {
        float f[12];
        for (int k = 0; k < 3; ++k) std::memcpy(f + 3 + 3 * k, &m.pos[3 * m.tri[i + (size_t)k]], 12);
        normalOf(f + 3, f + 6, f + 9, f);
        unit(f);
        if (ascii) {
            char b[400];
            const int n = std::snprintf(b, sizeof b,
                "facet normal %.6g %.6g %.6g\nouter loop\nvertex %.9g %.9g %.9g\nvertex %.9g %.9g %.9g\nvertex %.9g %.9g %.9g\nendloop\nendfacet\n",
                f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11]);
            d.append(b, (size_t)n);
        } else {
            d.append((const char*)f, 48);
            d.append(2, 0);
        }
    }
    if (ascii) d += "endsolid meshkiln\n";
    return writeFile(path, d);
}

std::string objText(const Mesh& m) {
    std::string d = "# MeshKiln, millimetres, Z up\n";
    char b[120];
    for (size_t i = 0; i < m.pos.size(); i += 3)
        d.append(b, (size_t)std::snprintf(b, sizeof b, "v %.7g %.7g %.7g\n", m.pos[i], m.pos[i + 1], m.pos[i + 2]));
    for (size_t i = 0; i < m.tri.size(); i += 3)
        d.append(b, (size_t)std::snprintf(b, sizeof b, "f %u %u %u\n", m.tri[i] + 1, m.tri[i + 1] + 1, m.tri[i + 2] + 1));
    return d;
}

bool loadTexture(const std::string& path, Texture& t) {
    unsigned char* p = pictureLoad(path.c_str(), t.w, t.h);
    if (!p) return false;
    t.rgba.assign(p, p + (size_t)t.w * (size_t)t.h * 4);
    pictureFree(p);
    return true;
}

bool settleAlpha(const std::string& path) {
    int w = 0, h = 0;
    unsigned char* p = pictureLoad(path.c_str(), w, h);
    if (!p) return false;
    const size_t n = (size_t)w * h;
    size_t some = 0, clear = 0;
    for (size_t i = 0; i < n; ++i) { some += p[4 * i + 3] < 255; clear += p[4 * i + 3] < 26; }
    const bool change = some > 0 && clear * 50 < n;   // a cut-out leaves far more than 2% empty
    if (change) for (size_t i = 0; i < n; ++i) {
        const int a = p[4 * i + 3];
        for (int c = 0; c < 3; ++c) p[4 * i + c] = (unsigned char)((p[4 * i + c] * a + 255 * (255 - a) + 127) / 255);
        p[4 * i + 3] = 255;
    }
    const bool good = change && pictureWritePng((path + ".new").c_str(), w, h, p) && std::rename((path + ".new").c_str(), path.c_str()) == 0;
    pictureFree(p);
    return good;
}

bool pictureInfo(const std::string& d, std::string& ext, int& w, int& h) {
    if (d.size() > 8 && std::memcmp(d.data(), "\x89PNG\r\n\x1a\n", 8) == 0) ext = "png";
    else if (d.size() > 3 && (unsigned char)d[0] == 0xFF && (unsigned char)d[1] == 0xD8) ext = "jpg";
    else return false;
    return d.size() < 0x7FFFFFFF && pictureSize((const unsigned char*)d.data(), (int)d.size(), w, h);
}

// A small software renderer: three-quarter view, smooth shading, 2x2 samples.
bool writeThumbnail(const std::string& path, const Mesh& m, const Texture* tex, int size) {
    if (m.tri.empty()) return false;
    const int S = size * 2;
    const double yaw = -28 * M_PI / 180, pitch = 14 * M_PI / 180;
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const size_t nv = m.pos.size() / 3;
    std::vector<float> p(nv * 3), nrm(nv * 3, 0.0f);
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t i = 0; i < nv; ++i) {   // screen x right, y up, z toward the viewer (who is at -Y)
        const double x = m.pos[3 * i], y = m.pos[3 * i + 1], z = m.pos[3 * i + 2];
        const double x1 = x * cy - y * sy, y1 = x * sy + y * cy;
        const float q[3] = {(float)x1, (float)(z * cp + y1 * sp), (float)(-y1 * cp + z * sp)};
        for (int c = 0; c < 3; ++c) { p[3 * i + (size_t)c] = q[c]; lo[c] = std::min(lo[c], q[c]); hi[c] = std::max(hi[c], q[c]); }
    }
    const double k = S * 0.88 / std::max(1e-6f, std::max(hi[0] - lo[0], hi[1] - lo[1]));
    for (size_t i = 0; i < nv; ++i) {
        p[3 * i] = (float)((p[3 * i] - (lo[0] + hi[0]) / 2) * k + S / 2.0);
        p[3 * i + 1] = (float)(S / 2.0 - (p[3 * i + 1] - (lo[1] + hi[1]) / 2) * k);
        p[3 * i + 2] = (float)(p[3 * i + 2] * k);
    }
    // Normals gathered by position, so color seams do not show as creases.
    std::unordered_map<Key, unsigned, KeyHash> seen;
    seen.reserve(nv);
    std::vector<unsigned> id(nv);
    for (size_t i = 0; i < nv; ++i) {
        const Key q = {m.pos[3 * i], m.pos[3 * i + 1], m.pos[3 * i + 2]};
        id[i] = seen.insert(std::make_pair(q, (unsigned)i)).first->second;
    }
    for (size_t i = 0; i < m.tri.size(); i += 3) {
        float n[3];
        normalOf(&p[3 * m.tri[i]], &p[3 * m.tri[i + 1]], &p[3 * m.tri[i + 2]], n);
        for (int a = 0; a < 3; ++a) for (int c = 0; c < 3; ++c) nrm[3 * id[m.tri[i + (size_t)a]] + (size_t)c] += n[c];
    }
    std::vector<float> depth((size_t)S * (size_t)S, -1e30f), col((size_t)S * (size_t)S * 4, 0.0f);
    const float key[3] = {-0.45f, -0.65f, 0.61f}, fill[3] = {0.8f, 0.1f, 0.55f};   // y is down on screen
    for (size_t i = 0; i < m.tri.size(); i += 3) {
        const unsigned t[3] = {m.tri[i], m.tri[i + 1], m.tri[i + 2]};
        const float *a = &p[3 * t[0]], *b = &p[3 * t[1]], *c = &p[3 * t[2]];
        const float det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        if (std::fabs(det) < 1e-9f) continue;
        const int x0 = std::max(0, (int)std::floor(std::min(a[0], std::min(b[0], c[0])))), x1 = std::min(S - 1, (int)std::ceil(std::max(a[0], std::max(b[0], c[0]))));
        const int y0 = std::max(0, (int)std::floor(std::min(a[1], std::min(b[1], c[1])))), y1 = std::min(S - 1, (int)std::ceil(std::max(a[1], std::max(b[1], c[1]))));
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
            const float px = x + 0.5f - a[0], py = y + 0.5f - a[1];
            const float w1 = (px * (c[1] - a[1]) - py * (c[0] - a[0])) / det, w2 = (py * (b[0] - a[0]) - px * (b[1] - a[1])) / det, w0 = 1 - w1 - w2;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            const float z = w0 * a[2] + w1 * b[2] + w2 * c[2];
            const size_t at = (size_t)y * (size_t)S + (size_t)x;
            if (z <= depth[at]) continue;
            depth[at] = z;
            float n[3];
            for (size_t q = 0; q < 3; ++q) n[q] = w0 * nrm[3 * id[t[0]] + q] + w1 * nrm[3 * id[t[1]] + q] + w2 * nrm[3 * id[t[2]] + q];
            unit(n);
            // The screen's y axis is flipped, which turns every normal around.
            const float s = n[2] > 0 ? 1.0f : -1.0f;
            const float l1 = std::max(0.0f, s * (n[0] * key[0] + n[1] * key[1] + n[2] * key[2]));
            const float l2 = std::max(0.0f, s * (n[0] * fill[0] + n[1] * fill[1] + n[2] * fill[2]));
            const float light = 0.22f + 0.72f * l1 + 0.20f * l2;
            float rgb[3] = {0.80f, 0.78f, 0.75f};
            if (tex && !m.uv.empty() && tex->w > 0) {
                const float u = w0 * m.uv[2 * t[0]] + w1 * m.uv[2 * t[1]] + w2 * m.uv[2 * t[2]];
                const float v = w0 * m.uv[2 * t[0] + 1] + w1 * m.uv[2 * t[1] + 1] + w2 * m.uv[2 * t[2] + 1];
                const int tx = std::min(tex->w - 1, std::max(0, (int)(u * (float)tex->w))), ty = std::min(tex->h - 1, std::max(0, (int)(v * (float)tex->h)));
                for (int q = 0; q < 3; ++q) rgb[q] = 1.12f * (float)tex->rgba[((size_t)ty * (size_t)tex->w + (size_t)tx) * 4 + (size_t)q] / 255.0f;
            }
            for (size_t q = 0; q < 3; ++q) col[at * 4 + q] = std::min(1.0f, rgb[q] * light);
            col[at * 4 + 3] = 1;
        }
    }
    std::vector<unsigned char> out((size_t)size * (size_t)size * 4);
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        float s[4] = {0, 0, 0, 0};
        for (int k2 = 0; k2 < 4; ++k2) {
            const size_t at = (size_t)(2 * y + k2 / 2) * (size_t)S + (size_t)(2 * x + k2 % 2);
            for (size_t c = 0; c < 4; ++c) s[c] += col[at * 4 + c];
        }
        unsigned char* o = &out[((size_t)y * (size_t)size + (size_t)x) * 4];
        for (int c = 0; c < 3; ++c) o[c] = (unsigned char)(s[3] > 0 ? 255 * s[c] / s[3] + 0.5f : 0);
        o[3] = (unsigned char)(255 * s[3] / 4 + 0.5f);
    }
    return pictureWritePng(path.c_str(), size, size, &out[0]);
}

}  // namespace mk
