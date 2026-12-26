// MeshKiln - meshkiln-finish: raw engine geometry -> clean printable surface.
// SPDX-License-Identifier: MIT
//
// The engine's --no-texture output is the raw decoded surface: millions of faces, hairline
// cracks, open edges. Its watertight remesh and simplifier run only on the textured path.
// This program runs those same engine steps on geometry alone, so an STL needs no texture
// (which would cost two more networks and several minutes).
//
//   meshkiln-finish IN.ply OUT.glb --res N [--faces N] [--band N] [--remesh on|off]
//                   [--solid on|off] [--smooth N] [--drop F] [--threads N]
//
//   meshkiln-finish --subject ...   cuts the main subject out of pictures, see subject.h
//
// C++17 because the engine's headers are; the server itself is strict C++11.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <vector>

#include "dual_grid.h"
#include "mesh_glb.h"
#include "mesh_io.h"
#include "remesh_dc.h"
#include "solid.h"
#include "subject.h"
#include "tri_bvh.h"
#include "uv_bake.h"

// True when every edge is shared by faces that run it in opposite directions: no hole anywhere.
// Direct3D-V3 hands over such a surface; remeshing or welding it would only roughen or tear it.
static bool isClosed(const std::vector<int32_t>& f) {
    std::vector<uint64_t> to, back;
    to.reserve(f.size()); back.reserve(f.size());
    for (size_t i = 0; i + 2 < f.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const uint64_t a = (uint32_t)f[i + k], b = (uint32_t)f[i + (k + 1) % 3];
            to.push_back(a << 32 | b); back.push_back(b << 32 | a);
        }
    std::sort(to.begin(), to.end());
    std::sort(back.begin(), back.end());
    return !to.empty() && to == back;
}

static int run(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--subject") return subject::run(argc, argv);
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s IN.ply OUT.glb --res N [--faces N] [--band N] "
                             "[--remesh on|off] [--solid on|off] [--smooth N] [--drop F] [--threads N]\n", argv[0]);
        return 2;
    }
    const std::string in = argv[1], out = argv[2];
    int res = 512, faces = 0, band = 0, smooth = 0;
    bool remesh = true, solid = true;
    float drop = 0.02f;
    for (int i = 3; i < argc; i += 2) {
        const std::string a = argv[i];
        if (i + 1 >= argc) { std::fprintf(stderr, "[finish] %s needs a value\n", a.c_str()); return 2; }
        const char* v = argv[i + 1];
        if (a == "--res") res = std::atoi(v);
        else if (a == "--faces") faces = std::atoi(v);
        else if (a == "--band") band = std::atoi(v);
        else if (a == "--smooth") smooth = std::atoi(v);
        else if (a == "--threads") trellis::g_cpu_threads = std::atoi(v);
        else if (a == "--drop") drop = (float)std::atof(v);
        else if (a == "--solid") solid = std::string(v) != "off";
        else if (a == "--remesh") remesh = std::string(v) != "off";
        else { std::fprintf(stderr, "[finish] unknown option %s\n", a.c_str()); return 2; }
    }
    if (res < 64 || res > 4096) { std::fprintf(stderr, "[finish] bad --res\n"); return 2; }

    trellis::Mesh m;
    std::string err;
    if (!trellis::load_mesh(in, m, err)) { std::fprintf(stderr, "[finish] %s\n", err.c_str()); return 1; }
    if (in.size() > 4 && in.compare(in.size() - 4, 4, ".glb") == 0)   // the textured path: back to the engine's axes
        for (size_t i = 0; i < m.verts.size(); i += 3) { const float y = m.verts[i + 1]; m.verts[i + 1] = -m.verts[i + 2]; m.verts[i + 2] = y; }
    std::printf("[finish 1/4] weld and fill: V=%d F=%d\n", m.V(), m.F());
    const float step = 1.0f / ((float)res * 8.0f);
    bool closed = isClosed(m.faces);
    if (closed) {
        std::printf("      already closed; kept as it is\n");
        remesh = false;
    } else {
        trellis::weld_vertices(m.verts, m.faces, nullptr, step);
        trellis::fill_small_holes(m.faces);
    }

    std::printf("[finish 2/4] watertight remesh %s\n", !remesh ? "off" : solid ? "solid" : "shell");
    if (remesh && solid) {
        // 6% of the model is the widest leak worth closing; 1024 cells is what 16 GB takes with ease.
        const int cells = std::min(res, 1024);
        std::vector<float> v;
        std::vector<int32_t> f;
        closed = mk::solidify(m.verts, m.faces, cells, cells * 6 / 100, v, f);
        if (closed) { m.verts.swap(v); m.faces.swap(f); }
        else std::printf("      nothing solid found; keeping the skin\n");
    } else if (remesh) {
        trellis::TriBvh bvh = trellis::TriBvh::build(m.verts.data(), m.V(), m.faces.data(), m.F());
        trellis::Mesh r = trellis::remesh_narrow_band_dc(m.verts.data(), m.V(), m.faces.data(), m.F(),
                                                         bvh, res, band > 0 ? band : std::max(1, res / 512));
        if (r.F() > 0) {
            trellis::clean_mesh(r.V(), r.faces);
            m = std::move(r);
        } else {
            std::printf("      remesh came back empty; keeping the welded surface\n");
        }
    }
    if (drop > 0) {
        const int n = trellis::drop_small_components(m.verts, m.faces, drop);
        std::printf("      dropped %d loose pieces\n", n);
    }
    if (smooth > 0) trellis::taubin_smooth(m.verts, m.faces, smooth);

    std::printf("[finish 3/4] simplify: F=%d -> %d\n", m.F(), faces);
    if (faces > 0 && faces < m.F()) {
        std::vector<float> v;
        std::vector<int32_t> f;
        trellis::decimate_qem(m.verts, m.V(), m.faces, m.F(), faces, v, f);
        if (!f.empty()) {
            m.verts.swap(v);
            m.faces.swap(f);
            if (!closed) {   // a solid is closed already, and welding could only pinch it
                trellis::weld_vertices(m.verts, m.faces, nullptr, step);
                trellis::fill_small_holes(m.faces);
            }
            if (drop > 0) trellis::drop_small_components(m.verts, m.faces, std::max(drop, 0.03f));
        }
    }
    if (m.F() == 0) { std::fprintf(stderr, "[finish] nothing left of the mesh\n"); return 1; }
    std::printf("[finish 4/4] write %s V=%d F=%d\n", out.c_str(), m.V(), m.F());
    if (!trellis::write_glb(out.c_str(), m.verts.data(), m.V(), m.faces.data(), m.F())) {
        std::fprintf(stderr, "[finish] cannot write %s\n", out.c_str());
        return 1;
    }
    return 0;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try { return run(argc, argv); }
    catch (const std::exception& e) { std::fprintf(stderr, "[finish] failed: %s\n", e.what()); return 1; }
}
