// What becomes of parts that do not touch the body. SPDX-License-Identifier: MIT
#include "../engine/solid.h"
#include "Check.h"

int trellis::g_cpu_threads = 0;   // the engine's own is not linked here

namespace {
const int64_t S = 120;
typedef std::vector<uint8_t> Grid;
int64_t at(int64_t x, int64_t y, int64_t z) { return x * S * S + y * S + z; }
void box(Grid& g, int64_t x, int64_t y, int64_t z, int64_t X, int64_t Y, int64_t Z) {
    for (int64_t a = x; a < X; ++a) for (int64_t b = y; b < Y; ++b) for (int64_t c = z; c < Z; ++c) g[(size_t)at(a, b, c)] = 0;
}
// How many pieces, by faces; and nothing but air and solid may be left.
int pieces(Grid g) {
    int n = 0;
    for (int64_t i = 0; i < S * S * S; ++i) {
        if (g[(size_t)i] > 1) return -1;
        if (g[(size_t)i]) continue;
        ++n;
        std::vector<int64_t> q(1, i);
        g[(size_t)i] = 1;
        while (!q.empty()) {
            const int64_t j = q.back(), d[6] = {S * S, -S * S, S, -S, 1, -1};
            q.pop_back();
            for (int k = 0; k < 6; ++k) if (!g[(size_t)(j + d[k])]) { g[(size_t)(j + d[k])] = 1; q.push_back(j + d[k]); }
        }
    }
    return n;
}
}

int main() {
    const Grid air((size_t)(S * S * S), 1);
    {   // a wheel beside the body, nearest to a bumper but with the body behind it: an axle through its middle
        Grid g = air;
        box(g, 40, 20, 20, 80, 100, 70);
        box(g, 24, 92, 40, 40, 96, 44);     // the bumper, two cells behind the wheel
        box(g, 24, 70, 20, 32, 90, 40);     // the wheel, 8 thick, 8 away from the body
        const Grid was = g;
        mk::joinLoose(g, S, S, S, 0.02, 6, 2);
        CHECK(pieces(was) == 2 && pieces(g) == 1);
        CHECK(g[(size_t)at(36, 80, 30)] == 0 && g[(size_t)at(28, 91, 30)] == 1);   // the axle, and nothing to the bumper
        size_t lost = 0;
        for (size_t i = 0; i < g.size(); ++i) lost += !was[i] && g[i];
        CHECK(lost == 0);
    }
    {   // a crumb goes, a part too far away stays by itself, and the body is as it was
        Grid g = air;
        box(g, 10, 10, 10, 50, 50, 50);
        Grid body = g;
        box(g, 60, 10, 10, 62, 12, 12);
        mk::joinLoose(g, S, S, S, 0.02, 6, 2);
        CHECK(g == body);
        box(g, 90, 20, 20, 105, 40, 40);
        body = g;
        mk::joinLoose(g, S, S, S, 0.02, 6, 2);
        CHECK(g == body && pieces(g) == 2);
    }
    {   // nothing is dropped at 0; a part that meets the body only through another one is joined as well
        Grid g = air;
        box(g, 10, 10, 10, 50, 50, 50);
        box(g, 100, 100, 100, 102, 102, 102);
        mk::joinLoose(g, S, S, S, 0, 6, 2);
        CHECK(pieces(g) == 2);
        box(g, 54, 20, 20, 64, 40, 40);
        box(g, 68, 22, 22, 78, 36, 36);
        mk::joinLoose(g, S, S, S, 0.02, 6, 2);
        CHECK(pieces(g) == 1);
    }
    {   // a skin that is kept as it came: long parts stay, crumbs go
        std::vector<float> v;
        std::vector<int32_t> f;
        auto strip = [&](float x, float size, int n) { for (int i = 0; i < n; ++i) { const int32_t b = (int32_t)(v.size() / 3); const float s = size / (float)n;
            const float p[9] = {x, s * (float)i, 0, x, s * (float)(i + 1), 0, x + 0.01f, s * (float)i, 0}; v.insert(v.end(), p, p + 9);
            f.push_back(b); f.push_back(b + 1); f.push_back(b + 2); if (i) { f.push_back(b); f.push_back(b - 3); f.push_back(b + 1); } } };
        strip(0, 1, 2000); strip(0.5f, 0.2f, 20); strip(0.8f, 0.01f, 20);
        CHECK(mk::dropCrumbs(v, f, 0.02) == 1 && f.size() / 3 == 3999 + 39);
    }
    {   // a box without its underside: only its wall is left, unless the bed closes it; a closed box is the same either way
        std::vector<float> v;
        std::vector<int32_t> f;
        auto quad = [&](const float* a, const float* b, const float* c, const float* d) {   // split fine, as the engine's skins are
            const int n = 24; const int32_t base = (int32_t)(v.size() / 3);
            for (int i = 0; i <= n; ++i) for (int j = 0; j <= n; ++j) for (int k = 0; k < 3; ++k) {
                const float s = (float)i / n, t = (float)j / n;
                v.push_back((1 - s) * (1 - t) * a[k] + s * (1 - t) * b[k] + s * t * c[k] + (1 - s) * t * d[k]);
            }
            for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) {
                const int32_t p = base + i * (n + 1) + j, q = p + n + 1;
                const int32_t t[6] = {p, q, p + 1, p + 1, q, q + 1}; f.insert(f.end(), t, t + 6);
            }
        };
        const float c[8][3] = {{0, 0, 0}, {.6f, 0, 0}, {.6f, 0, .5f}, {0, 0, .5f}, {0, 1, 0}, {.6f, 1, 0}, {.6f, 1, .5f}, {0, 1, .5f}};   // 0.6 x 1 x 0.5, standing along Y
        quad(c[4], c[5], c[6], c[7]); quad(c[0], c[1], c[5], c[4]); quad(c[3], c[2], c[6], c[7]); quad(c[0], c[3], c[7], c[4]); quad(c[1], c[2], c[6], c[5]);
        auto volume = [](const std::vector<float>& p, const std::vector<int32_t>& t) {
            double sum = 0;
            for (size_t i = 0; i + 2 < t.size(); i += 3) {
                const float *a = &p[3 * (size_t)t[i]], *b = &p[3 * (size_t)t[i + 1]], *d = &p[3 * (size_t)t[i + 2]];
                sum += (double)a[0] * ((double)b[1] * d[2] - (double)b[2] * d[1]) - (double)a[1] * ((double)b[0] * d[2] - (double)b[2] * d[0]) + (double)a[2] * ((double)b[0] * d[1] - (double)b[1] * d[0]);
            }
            return std::fabs(sum) / 6;
        };
        std::vector<float> ov; std::vector<int32_t> of;
        auto filled = [&](int up) { return mk::solidify(v, f, 128, 7, 0.02, ov, of, up) && volume(ov, of) > 0.28 && volume(ov, of) < 0.33; };
        CHECK(filled(-1) && filled(0));                                                        // inside by count: open underneath, yet no shell
        CHECK(filled(1));
        float low = 1e9f; for (size_t i = 1; i < ov.size(); i += 3) low = std::min(low, ov[i]);
        CHECK(low > -0.02f && low < 0.04f);                                                    // flat where it stood
        {
            std::vector<float> sv; std::vector<int32_t> sf;
            std::swap(v, sv); std::swap(f, sf);
            // open at a side instead, as an arm cut off at the edge of the picture is
            quad(c[4], c[5], c[6], c[7]); quad(c[0], c[1], c[2], c[3]); quad(c[0], c[1], c[5], c[4]); quad(c[3], c[2], c[6], c[7]); quad(c[0], c[3], c[7], c[4]);   // no side at x = 0.6
            CHECK(filled(-1) && filled(1));
            // a cup with walls of its own stays a cup: 0.6 x 1 x 0.5 with a hollow of 0.4 x 0.9 x 0.3 open at the top
            v.clear(); f.clear();
            const float d[8][3] = {{.1f, .1f, .1f}, {.5f, .1f, .1f}, {.5f, .1f, .4f}, {.1f, .1f, .4f}, {.1f, 1, .1f}, {.5f, 1, .1f}, {.5f, 1, .4f}, {.1f, 1, .4f}};
            quad(c[0], c[1], c[2], c[3]); quad(c[0], c[1], c[5], c[4]); quad(c[3], c[2], c[6], c[7]); quad(c[0], c[3], c[7], c[4]); quad(c[1], c[2], c[6], c[5]);
            quad(d[0], d[1], d[2], d[3]); quad(d[0], d[1], d[5], d[4]); quad(d[3], d[2], d[6], d[7]); quad(d[0], d[3], d[7], d[4]); quad(d[1], d[2], d[6], d[5]);
            quad(c[4], c[5], d[5], d[4]); quad(c[5], c[6], d[6], d[5]); quad(c[6], c[7], d[7], d[6]); quad(c[7], c[4], d[4], d[7]);   // the rim
            CHECK(mk::solidify(v, f, 128, 7, 0.02, ov, of, 1) && volume(ov, of) > 0.18 && volume(ov, of) < 0.22);   // 0.192 of wall
            CHECK(mk::solidify(v, f, 128, 7, 0.02, ov, of) && volume(ov, of) > 0.18 && volume(ov, of) < 0.22);
            // one bent sheet with nothing behind it, half a pipe lying down, is no body: the wall alone
            v.clear(); f.clear();
            const int n = 40, m = 20;
            for (int i = 0; i <= n; ++i) for (int j = 0; j <= m; ++j) { const float a = 3.14159265f * (float)i / n; v.push_back((float)j / m); v.push_back(0.3f * std::sin(a)); v.push_back(0.3f * std::cos(a)); }
            for (int i = 0; i < n; ++i) for (int j = 0; j < m; ++j) { const int32_t p = i * (m + 1) + j, q = p + m + 1; const int32_t t[6] = {p, q, p + 1, p + 1, q, q + 1}; f.insert(f.end(), t, t + 6); }
            CHECK(mk::solidify(v, f, 128, 7, 0.02, ov, of) && volume(ov, of) < 0.05);
            std::swap(v, sv); std::swap(f, sf);
        }
        quad(c[0], c[1], c[2], c[3]);                                                          // closed: the same with and without the bed
        std::vector<float> pv; std::vector<int32_t> pf;
        CHECK(mk::solidify(v, f, 128, 7, 0.02, ov, of) && mk::solidify(v, f, 128, 7, 0.02, pv, pf, 1) && ov == pv && of == pf && volume(ov, of) > 0.29);
    }
    return finish("solid");
}
