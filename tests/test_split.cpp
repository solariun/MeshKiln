// The cutting program on a simple model: a ball on a neck on a larger ball. SPDX-License-Identifier: MIT
#include "Check.h"
#include <cmath>
#include <cstdlib>
#include <unistd.h>
#include "Mesh.h"
#include "Util.h"
using namespace mk;

// A closed surface of revolution as a binary STL.
static std::string lathe(const std::vector<std::pair<double, double> >& line, int n) {
    std::string s(80, ' ');
    unsigned count = 0;
    std::string body;
    const auto put = [&](size_t i, int k) { const double a = 2 * M_PI * (k % n) / n; const float p[3] = {(float)(line[i].first * std::cos(a)), (float)(line[i].first * std::sin(a)), (float)line[i].second}; body.append((const char*)p, 12); };
    const auto face = [&](size_t a, int ka, size_t b, int kb, size_t c, int kc) { body.append(12, '\0'); put(a, ka); put(b, kb); put(c, kc); body.append(2, '\0'); ++count; };
    for (size_t i = 0; i + 1 < line.size(); ++i) for (int k = 0; k < n; ++k) {
        if (line[i].first > 0) face(i, k, i, k + 1, i + 1, k);
        if (line[i + 1].first > 0) face(i, k + 1, i + 1, k + 1, i + 1, k);
    }
    return s.append((const char*)&count, 4) + body;
}

int main() {
    const std::string program = "build/splitter/meshkiln-split";
    if (access(program.c_str(), X_OK) != 0) { std::printf("test_split: skipped, `make splitter` has not run\n"); return 0; }
    char tmp[] = "/tmp/meshkiln-split-XXXXXX";
    if (!mkdtemp(tmp)) return 1;
    const std::string d = tmp;
    std::vector<std::pair<double, double> > line;
    line.push_back(std::make_pair(0.0, 0.0));
    for (int i = 1; i < 40; ++i) { const double a = M_PI * i / 46; line.push_back(std::make_pair(25 * std::sin(a), 25 - 25 * std::cos(a))); }
    for (int i = 6; i < 40; ++i) { const double a = M_PI * i / 40; line.push_back(std::make_pair(16 * std::sin(a), 64 - 16 * std::cos(a))); }
    line.push_back(std::make_pair(0.0, 80.0));
    writeFile(d + "/a.stl", lathe(line, 72));
    Mesh m;
    std::string err, s;
    CHECK(loadStl(d + "/a.stl", m, err) && measure(m).watertight);
    const double whole = measure(m).volume;
    CHECK(std::system((program + " --sheet " + d + "/a.stl " + d + "/s.png > /dev/null").c_str()) == 0 && fileSize(d + "/s.png") > 1000);
    makeDirs(d + "/out");
    CHECK(std::system((program + " " + d + "/a.stl " + d + "/out --most 2 --threads 4 --verify on > " + d + "/log.txt 2>&1").c_str()) == 0);
    Json j;
    CHECK(readFile(d + "/out/parts.json", s) && Json::parse(s, j) && j.get("parts").size() == 2);
    CHECK(j.get("parts").at(1).get("joints").at(0).get("pins").asNumber() >= 1 && !j.get("parts").at(1).get("glue").asBool());
    // The pin clicks: at rest it touches nothing, pulled a little its bulge meets the neck of the hole, on both sides.
    CHECK(j.get("pins").at(0).get("snaps").asBool() && readFile(d + "/log.txt", s) && s.find("SLIPS") == std::string::npos);
    size_t holds = 0;
    for (size_t at = 0; (at = s.find("0.000 mm3 pressed, holds when pulled", at)) != std::string::npos; ++at) ++holds;
    CHECK(holds >= 2);
    double sum = 0;
    const char* const files[] = {"01", "02", "pins", "test"};
    for (int i = 0; i < 4; ++i) {
        Mesh p;
        const bool read = loadStl(d + "/out/" + files[i] + ".stl", p, err);
        CHECK(read && measure(p).watertight);
        if (i < 2) sum += measure(p).volume;
    }
    CHECK(sum > whole * 0.93 && sum < whole);   // what is missing is the holes and the room in the joint
    writeFile(d + "/bad.stl", s = std::string(80, ' ') + std::string(4, '\0'));
    CHECK(std::system((program + " " + d + "/bad.stl " + d + "/out > /dev/null 2>&1").c_str()) != 0);
    removeTree(d);
    return finish("split");
}
