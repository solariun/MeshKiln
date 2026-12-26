// MeshKiln - the main subject of a picture, cut out before the engine sees it: BiRefNet's matte, then only
// the largest thing in it and what lies right beside it. SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "birefnet.h"
#include "ggml-backend.h"
#include "stb_image.h"
#include "stb_image_resize.h"
#include "stb_image_write.h"
#include "trellis_model.h"

namespace trellis { extern std::string g_backend; }

namespace subject {

// Keeps the largest thing in a matte, and smaller ones closer to it than 3% of the picture. Returns how many went.
inline int only(std::vector<float>& a, int W, int H) {
    const int n = W * H, reach = std::max(2, (int)(0.03f * std::max(W, H)));
    std::vector<int> id(n, -1), size, todo;
    for (int s = 0; s < n; ++s) if (a[s] > 0.5f && id[s] < 0) {
        const int c = (int)size.size();
        size.push_back(0);
        id[s] = c; todo.push_back(s);
        while (!todo.empty()) {
            const int p = todo.back(), x = p % W, y = p / W;
            todo.pop_back(); ++size[c];
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                const int X = x + dx, Y = y + dy;
                if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                const int q = Y * W + X;
                if (a[q] > 0.5f && id[q] < 0) { id[q] = c; todo.push_back(q); }
            }
        }
    }
    if (size.empty()) return 0;
    const int main = (int)(std::max_element(size.begin(), size.end()) - size.begin());
    // Steps from the main thing, up to `reach`.
    std::vector<int> far(n, -1), line;
    for (int p = 0; p < n; ++p) if (id[p] == main) { far[p] = 0; line.push_back(p); }
    std::vector<char> keep(size.size(), 0);
    keep[main] = 1;
    for (size_t k = 0; k < line.size(); ++k) {
        const int p = line[k], x = p % W, y = p / W;
        if (id[p] >= 0) keep[id[p]] = 1;
        if (far[p] >= reach) continue;
        const int to[4] = {x > 0 ? p - 1 : -1, x + 1 < W ? p + 1 : -1, y > 0 ? p - W : -1, y + 1 < H ? p + W : -1};
        for (int q : to) if (q >= 0 && far[q] < 0) { far[q] = far[p] + 1; line.push_back(q); }
    }
    int gone = 0;
    for (char k : keep) gone += !k;
    // The soft edge goes with the thing it belongs to; far from all that stays, everything is empty.
    for (int p = 0; p < n; ++p) if (id[p] >= 0 ? !keep[id[p]] : far[p] < 0) a[p] = 0;
    // Soft pixels beside something that went.
    if (gone) for (int p = 0; p < n; ++p) if (id[p] < 0 && a[p] > 0) {
        const int x = p % W, y = p / W;
        for (int d = 1; d <= 4 && a[p] > 0; ++d) for (int q : {x >= d ? p - d : p, x + d < W ? p + d : p, y >= d ? p - d * W : p, y + d < H ? p + d * W : p})
            if (id[q] >= 0 && !keep[id[q]]) { a[p] = 0; break; }
    }
    return gone;
}

inline bool cut(const std::string& in, const std::string& out, const trellis::Model& net, int gpu, bool main) {
    int W = 0, H = 0, ch = 0;
    unsigned char* img = stbi_load(in.c_str(), &W, &H, &ch, 4);
    if (!img) { std::fprintf(stderr, "[subject] cannot read %s\n", in.c_str()); return false; }
    const int n = W * H, R = 1024;
    // A picture that is cut out already keeps its own edge where the network agrees with it.
    long clear = 0, solid = 0, light = 0;
    for (int i = 0; i < n; ++i) { clear += img[4 * i + 3] < 26; if (img[4 * i + 3] > 127) { ++solid; light += img[4 * i] + img[4 * i + 1] + img[4 * i + 2]; } }
    const bool had = clear * 50 >= n;
    const int back = had && solid && light / (3 * solid) > 190 ? 90 : 255;   // something to stand out against
    for (int i = 0; i < n; ++i) for (int c = 0; c < 3; ++c) img[4 * i + c] = (unsigned char)((img[4 * i + c] * img[4 * i + 3] + back * (255 - img[4 * i + 3])) / 255);
    std::vector<unsigned char> small((size_t)R * R * 4);
    stbir_resize_uint8(img, W, H, 0, small.data(), R, R, 0, 4);
    const float mean[3] = {0.485f, 0.456f, 0.406f}, dev[3] = {0.229f, 0.224f, 0.225f};
    std::vector<float> chw((size_t)3 * R * R), a((size_t)n);
    for (int c = 0; c < 3; ++c) for (int i = 0; i < R * R; ++i) chw[(size_t)c * R * R + i] = (small[(size_t)i * 4 + c] / 255.0f - mean[c]) / dev[c];
    std::vector<float> m = trellis::birefnet_matte(net, chw, gpu);
    for (float& v : m) v = 1.0f / (1.0f + std::exp(-v));
    bool good = stbir_resize_float(m.data(), R, R, 0, a.data(), W, H, 0, 1) != 0;
    if (had) {
        long same = 0;
        for (int i = 0; i < n; ++i) same += img[4 * i + 3] > 127 && a[i] > 0.5f;
        for (int i = 0; i < n; ++i) a[i] = same * 2 < solid ? img[4 * i + 3] / 255.0f : std::min(a[i], img[4 * i + 3] / 255.0f);
    }
    for (float& v : a) v = v < 0.05f ? 0 : std::min(v, 1.0f);
    const int gone = main && good ? only(a, W, H) : 0;
    long left = 0;
    for (float v : a) left += v > 0.5f;
    if (left * 200 < n) { std::fprintf(stderr, "[subject] no clear subject in %s\n", in.c_str()); good = false; }
    if (good) {
        for (int i = 0; i < n; ++i) { img[4 * i + 3] = (unsigned char)std::lround(255 * a[i]); if (!img[4 * i + 3]) img[4 * i] = img[4 * i + 1] = img[4 * i + 2] = 255; }
        good = stbi_write_png(out.c_str(), W, H, 4, img, W * 4) != 0;
        std::printf("      %s: %.0f%% of the picture, %d other things left out\n", out.c_str(), 100.0 * left / n, gone);
    }
    stbi_image_free(img);
    return good;
}

// meshkiln-finish --subject NETWORK GPU on|off IN OUT [IN OUT ...]
inline int run(int argc, char** argv) {
    if (argc < 7 || (argc - 5) % 2) { std::fprintf(stderr, "usage: %s --subject BIREFNET.gguf GPU MAIN(on|off) IN OUT.png [IN OUT.png ...]\n", argv[0]); return 2; }
    std::printf("[subject] cut out\n");
    int gpu = std::atoi(argv[3]);
    const bool main = std::string(argv[4]) != "off";
    for (;;) {
        trellis::Model net;
        try {
            if (gpu < 0) trellis::g_backend = "CPU";
            net = trellis::Model::load(argv[2], gpu);
            bool all = true;
            for (int i = 5; i + 1 < argc; i += 2) all = cut(argv[i], argv[i + 1], net, std::max(0, gpu), main) && all;
            net.free();
            return all ? 0 : 3;
        } catch (const std::exception& e) {
            net.free();
            if (gpu < 0) throw;
            std::printf("      not on the graphics card (%s); on the processor instead\n", e.what());
            gpu = -1;
        }
    }
}

}  // namespace subject
