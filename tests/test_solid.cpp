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
    return finish("solid");
}
