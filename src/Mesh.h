// MeshKiln - GLB and STL in, placed and sized STL / OBJ out, with measurements and a picture.
// Millimetres, Z up, front toward -Y. SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

#include "Params.h"

namespace mk {

struct Mesh {
    std::vector<float> pos;        // xyz per vertex
    std::vector<float> uv;         // uv per vertex, or empty
    std::vector<unsigned> tri;     // three indices per triangle
    size_t triangles() const { return tri.size() / 3; }
};

struct Texture { int w, h; std::vector<unsigned char> rgba; Texture() : w(0), h(0) {} };

struct Stats {
    double size[3];                // mm
    double volume;                 // cm3
    double area;                   // cm2
    size_t triangles, openEdges, badEdges;
    int pieces;
    bool watertight;
};

bool loadGlb(const std::string& path, Mesh& m, std::string& err);   // converted to Z up
bool loadStl(const std::string& path, Mesh& m, std::string& err);
// Turns, mirrors, sizes and centers on the bed, then adds the base (print.* values).
// The lean of what a model stands on, in degrees, where it has something level to stand on and leans between
// 1 and 30 degrees; 0 otherwise. `upright` turns such a model until that lies level; `print.upright` asks for it.
// `up` gets the direction that is straight up for what it stands on.
double lean(const Mesh& m, double* up = NULL);
bool upright(Mesh& m);
bool place(Mesh& m, const Values& v, std::string& err);
Stats measure(const Mesh& m);
bool writeStl(const std::string& path, const Mesh& m, bool ascii);
std::string objText(const Mesh& m);
bool loadTexture(const std::string& path, Texture& t);
bool writeThumbnail(const std::string& path, const Mesh& m, const Texture* t, int size);
// PNG or JPEG by content, with its size read from the header.
// Makes a picture opaque unless it really is cut out. The engine takes a single pixel that is slightly
// transparent, as picture models leave them, for a finished cut-out, and builds the background as a wall.
bool settleAlpha(const std::string& path);   // true when the file was changed
bool pictureInfo(const std::string& data, std::string& ext, int& w, int& h);
Json statsJson(const Stats& s);

}  // namespace mk
