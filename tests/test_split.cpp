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
    CHECK(j.get("links").size() == j.get("parts").at(1).get("joints").at(0).get("pins").asNumber());   // the loose pins are shown in place
    // A plate too thin for a hole gets pins of its own, which click into the ball above it.
    line.clear();
    for (int r = 0; r <= 52; ++r) line.push_back(std::make_pair(r * 0.5, 0.0));
    for (int r = 52; r > 22; --r) line.push_back(std::make_pair(r * 0.5, 2.6));
    for (int i = 9; i < 40; ++i) { const double a = M_PI * i / 40; line.push_back(std::make_pair(17 * std::sin(a), 15.5 - 17 * std::cos(a))); }
    line.push_back(std::make_pair(0.0, 32.5));
    writeFile(d + "/plate.stl", lathe(line, 72));
    makeDirs(d + "/thin");
    {   // painted: the plate red, the ball blue, the same from all four sides
        const int w = 1024, cell = w / 2, edge = (int)(cell / 2 + (16.25 - 2.6) * 0.92 * cell / 52);
        std::string map = "P6 1024 1024 255\n";
        for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) map += y % cell > edge ? std::string("\xff\0\0", 3) : std::string("\0\0\xff", 3);
        writeFile(d + "/map.ppm", map);
    }
    CHECK(std::system((program + " " + d + "/plate.stl " + d + "/thin --map " + d + "/map.ppm --most 2 --threads 4 --verify on > " + d + "/log.txt 2>&1").c_str()) == 0);
    CHECK(readFile(d + "/thin/parts.json", s) && Json::parse(s, j) && j.get("parts").size() == 2);
    const Json pin = j.get("parts").at(1).get("joints").at(0);
    CHECK(pin.get("grown").asNumber() == 2 && pin.get("snaps").asBool() && !j.get("parts").at(1).get("glue").asBool() && j.get("links").size() == 0);
    CHECK(readFile(d + "/log.txt", s) && s.find("stud") != std::string::npos && s.find("SLIPS") == std::string::npos);
    Mesh plate;
    CHECK(loadStl(d + "/thin/02.stl", plate, err) && measure(plate).watertight && measure(plate).size[2] > 4);   // it lies flat, the pins up
    // A thin horn on the ball, painted in a colour of its own, is a piece of its own although it is under 1% of the surface.
    line.pop_back();
    line.push_back(std::make_pair(1.1, 32.6));
    line.push_back(std::make_pair(0.9, 44.0));
    line.push_back(std::make_pair(0.0, 45.0));
    writeFile(d + "/horn.stl", lathe(line, 72));
    makeDirs(d + "/horn");
    {
        const int w = 1024, cell = w / 2;
        const auto row = [&](double h) { return (int)(cell / 2 + (22.5 - h) * 0.92 * cell / 52); };
        std::string map = "P6 1024 1024 255\n";
        for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) map += y % cell > row(2.6) ? std::string("\xff\0\0", 3) : y % cell > row(32.8) ? std::string("\0\0\xff", 3) : std::string("\0\xff\0", 3);
        writeFile(d + "/horn.ppm", map);
    }
    CHECK(std::system((program + " " + d + "/horn.stl " + d + "/horn --map " + d + "/horn.ppm --most 3 --threads 4 > " + d + "/log.txt 2>&1").c_str()) == 0);
    CHECK(readFile(d + "/horn/parts.json", s) && Json::parse(s, j) && j.get("parts").size() == 3);
    {
        double least = 1e30;
        for (size_t i = 0; i < j.get("parts").size(); ++i) least = std::min(least, j.get("parts").at(i).get("volume").asNumber());
        CHECK(least > 0.01 && least < 0.06);   // cm3: the horn alone
    }
    // The painter shades one colour: the ball light blue above and dark blue below is one ball when the cutter knows
    // which colours were asked for, and two parts when it does not.
    {
        const int w = 1024, cell = w / 2;
        const auto row = [&](double h) { return (int)(cell / 2 + (16.25 - h) * 0.92 * cell / 52); };
        std::string map = "P6 1024 1024 255\n";
        for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) map += y % cell > row(2.6) ? std::string("\xe8\0\x03", 3) : y % cell > row(17) ? std::string("\x01\x27\xa8", 3) : std::string("\0\x56\xfb", 3);
        writeFile(d + "/shade.ppm", map);
    }
    makeDirs(d + "/shade"); makeDirs(d + "/named");
    CHECK(std::system((program + " " + d + "/plate.stl " + d + "/shade --map " + d + "/shade.ppm --most 3 --threads 4 > " + d + "/log.txt 2>&1").c_str()) == 0);
    const auto largest = [&]() { double most = 0; for (size_t i = 0; i < j.get("parts").size(); ++i) most = std::max(most, j.get("parts").at(i).get("volume").asNumber()); return most; };
    CHECK(readFile(d + "/shade/parts.json", s) && Json::parse(s, j) && j.get("parts").size() == 3 && largest() < 12);   // cm3: the ball is in two
    CHECK(std::system((program + " " + d + "/plate.stl " + d + "/named --map " + d + "/shade.ppm --paints ff0000,0060ff,00c000 --most 3 --threads 4 > " + d + "/log.txt 2>&1").c_str()) == 0);
    CHECK(readFile(d + "/named/parts.json", s) && Json::parse(s, j) && largest() > 16);   // the ball whole
    CHECK(readFile(d + "/log.txt", s) && s.find("colour 2: 0060ff") != std::string::npos && s.find("colour 3") == std::string::npos);   // green was asked for and is not there
    // A rod through a bead, the rod in one colour on both sides: one rod that slides out, and a bead with a hole.
    line.clear();
    line.push_back(std::make_pair(0.0, 0.0));
    line.push_back(std::make_pair(1.1, 0.0));
    for (int i = 4; i < 37; ++i) { const double a = M_PI * i / 40; line.push_back(std::make_pair(std::max(1.1, 4 * std::sin(a)), 41 - 4 * std::cos(a))); }
    line.push_back(std::make_pair(1.1, 82.0));
    line.push_back(std::make_pair(0.0, 82.0));
    writeFile(d + "/rod.stl", lathe(line, 72));
    makeDirs(d + "/rod");
    {
        const int w = 1024, cell = w / 2;
        const auto row = [&](double h) { return (int)(cell / 2 + (41 - h) * 0.92 * cell / 82); };
        std::string map = "P6 1024 1024 255\n";
        for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) map += y % cell > row(37.2) || y % cell < row(44.8) ? std::string("\0\xc0\0", 3) : std::string("\0\x60\xff", 3);
        writeFile(d + "/rod.ppm", map);
    }
    CHECK(std::system((program + " " + d + "/rod.stl " + d + "/rod --map " + d + "/rod.ppm --paints 0060ff,00c000 --most 6 --threads 4 > " + d + "/log.txt 2>&1").c_str()) == 0);
    CHECK(readFile(d + "/rod/parts.json", s) && Json::parse(s, j) && j.get("parts").size() == 2);
    {
        double longest = 0;
        for (size_t i = 0; i < j.get("parts").size(); ++i) for (int k = 0; k < 3; ++k) longest = std::max(longest, j.get("parts").at(i).get("size").at(k).asNumber());
        CHECK(longest > 78);   // mm: the rod in one, from end to end
        CHECK(readFile(d + "/log.txt", s) && s.find("one long thing of two") != std::string::npos && s.find("cannot") == std::string::npos);
    }
    if (std::getenv("KEEP")) { std::printf("%s\n", d.c_str()); return 0; }
    writeFile(d + "/bad.stl", s = std::string(80, ' ') + std::string(4, '\0'));
    CHECK(std::system((program + " " + d + "/bad.stl " + d + "/out > /dev/null 2>&1").c_str()) != 0);
    removeTree(d);
    return finish("split");
}
