// SPDX-License-Identifier: MIT
#include "Convert.h"

#include <sys/types.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Params.h"
#include "Util.h"

namespace mk {

namespace {
typedef unsigned long long u64;

// 32 bits to 16, to the nearest, a tie to the even one: as numpy does it, so the file is the same to the byte.
unsigned toHalf(unsigned x) {
    const unsigned sign = (x >> 16) & 0x8000u;
    const int exp = (int)((x >> 23) & 0xFF);
    unsigned man = x & 0x7FFFFFu;
    if (exp == 255) return sign | 0x7C00u | (man ? 0x200u | (man >> 13) : 0u);
    const int e = exp - 127 + 15;
    if (e >= 31) return sign | 0x7C00u;
    if (e <= 0) {   // too small for a whole number of 16 bits: the steps below it, or nothing
        if (e < -10) return sign;
        man |= 0x800000u;
        const int shift = 14 - e;
        unsigned h = man >> shift;
        const unsigned rest = man & ((1u << shift) - 1), middle = 1u << (shift - 1);
        if (rest > middle || (rest == middle && (h & 1))) ++h;
        return sign | h;
    }
    unsigned h = ((unsigned)e << 10) | (man >> 13);
    const unsigned rest = man & 0x1FFFu;
    if (rest > 0x1000u || (rest == 0x1000u && (h & 1))) ++h;   // a carry into the exponent is the right number too
    return sign | h;
}
unsigned fromHalf(unsigned h) {
    const unsigned sign = (h & 0x8000u) << 16;
    unsigned exp = (h >> 10) & 0x1F, man = h & 0x3FFu;
    if (exp == 31) return sign | 0x7F800000u | (man << 13);
    if (exp == 0) {
        if (!man) return sign;
        exp = 1;
        while (!(man & 0x400u)) { man <<= 1; --exp; }
        man &= 0x3FFu;
        return sign | ((exp + 112) << 23) | (man << 13);
    }
    return sign | ((exp + 112) << 23) | (man << 13);
}

void put32(std::string& s, unsigned v) { for (int i = 0; i < 4; ++i) s += (char)(v >> (8 * i)); }
void put64(std::string& s, u64 v) { for (int i = 0; i < 8; ++i) s += (char)(v >> (8 * i)); }
void putText(std::string& s, const std::string& t) { put64(s, t.size()); s += t; }
void putPair(std::string& s, const std::string& key, const std::string& value) { putText(s, key); put32(s, 8); putText(s, value); }
u64 padded(u64 n) { return (n + 31) / 32 * 32; }

struct Tensor {
    std::string name;
    std::vector<u64> shape;
    int in;       // bytes a number takes in the source: 2 or 4
    char kind;    // B bf16, H f16, F f32
    bool half;    // written at 16 bits
    u64 at, count;
};
struct Closer {
    FILE* f;
    ~Closer() { if (f) std::fclose(f); }
};
}  // namespace

bool convertWeights(const std::string& from, const std::string& config, const std::string& arch, const std::string& name,
                    const std::string& to, std::string& said, std::string& err) {
    Closer in = {std::fopen(from.c_str(), "rb")};
    if (!in.f) { err = "Cannot read " + from; return false; }
    unsigned char b[8];
    u64 n = 0;
    if (std::fread(b, 1, 8, in.f) != 8) { err = from + " is not a safetensors file."; return false; }
    for (int i = 7; i >= 0; --i) n = (n << 8) | b[i];
    const long long whole = fileSize(from);
    if (n < 2 || n > (64u << 20) || (long long)(n + 8) > whole) { err = from + " is not a safetensors file."; return false; }
    std::string head(n, '\0');
    Json j;
    if (std::fread(&head[0], 1, n, in.f) != n || !Json::parse(head, j) || !j.isObject()) { err = from + " is not a safetensors file."; return false; }
    const u64 base = 8 + n;

    std::vector<Tensor> all;
    const std::vector<Json::Member>& m = j.members();
    for (size_t i = 0; i < m.size(); ++i) {
        if (m[i].first == "__metadata__") continue;
        if (m[i].first == "rope_phases" && name == "ss_flow") continue;   // the engine works these out itself
        Tensor t;
        t.name = m[i].first;
        const std::string type = m[i].second.get("dtype").asString();
        t.kind = type == "BF16" ? 'B' : type == "F16" ? 'H' : type == "F32" ? 'F' : 0;
        if (!t.kind) { err = t.name + " holds " + type + " numbers, which this converter does not know."; return false; }
        t.in = t.kind == 'F' ? 4 : 2;
        const Json& shape = m[i].second.get("shape");
        t.count = 1;
        for (size_t k = 0; k < shape.size(); ++k) { t.shape.push_back((u64)shape.at(k).asNumber()); t.count *= t.shape.back(); }
        // The engine's tensors have four sides at most: a filter of five (out, in, and three of space) is stored with out and in as one.
        if (t.shape.size() == 5) { t.shape[1] *= t.shape[0]; t.shape.erase(t.shape.begin()); }
        if (t.shape.size() > 4 || t.name.size() > 127) { err = t.name + " does not fit the engine's format."; return false; }
        const Json& where = m[i].second.get("data_offsets");
        t.at = base + (u64)where.at(0).asNumber();
        if ((u64)where.at(1).asNumber() - (u64)where.at(0).asNumber() != t.count * (u64)t.in || (long long)(t.at + t.count * (u64)t.in) > whole) {
            err = from + " is cut short or damaged at " + t.name + "."; return false;
        }
        t.half = t.shape.size() >= 2;
        all.push_back(t);
    }
    if (all.empty()) { err = from + " holds no network."; return false; }

    std::string out("GGUF"), settings;
    const bool known = !config.empty() && readFile(config, settings, 1u << 20);
    put32(out, 3);
    put64(out, all.size());
    put64(out, known ? 3 : 2);
    putPair(out, "general.architecture", arch);
    if (known) putPair(out, "trellis.config_json", settings);
    putPair(out, "general.name", name);
    u64 at = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        const Tensor& t = all[i];
        putText(out, t.name);
        put32(out, (unsigned)t.shape.size());
        for (size_t k = t.shape.size(); k-- > 0;) put64(out, t.shape[k]);   // the engine counts the sides from the other end
        put32(out, t.half ? 1 : 0);
        put64(out, at);
        at += padded(t.count * (t.half ? 2 : 4));
    }
    out.resize((size_t)padded(out.size()), '\0');

    const std::string part = to + ".part";
    Closer o = {std::fopen(part.c_str(), "wb")};
    if (!o.f) { err = "Cannot write " + part; return false; }
    bool ok = std::fwrite(out.data(), 1, out.size(), o.f) == out.size();
    const size_t step = 1u << 20;   // numbers at a time
    std::vector<unsigned char> src(step * 4), dst(step * 4);
    u64 total = out.size();
    for (size_t i = 0; i < all.size() && ok; ++i) {
        const Tensor& t = all[i];
        ok = fseeko(in.f, (off_t)t.at, SEEK_SET) == 0;
        const size_t wide = t.half ? 2 : 4;
        for (u64 done = 0; done < t.count && ok; ) {
            const size_t now = (size_t)std::min<u64>(step, t.count - done);
            if (std::fread(src.data(), (size_t)t.in, now, in.f) != now) { err = from + " could not be read to its end."; ok = false; break; }
            for (size_t k = 0; k < now; ++k) {
                unsigned v;   // the number at 32 bits
                if (t.kind == 'F') v = (unsigned)src[4 * k] | (unsigned)src[4 * k + 1] << 8 | (unsigned)src[4 * k + 2] << 16 | (unsigned)src[4 * k + 3] << 24;
                else {
                    const unsigned s = (unsigned)src[2 * k] | (unsigned)src[2 * k + 1] << 8;
                    v = t.kind == 'B' ? s << 16 : fromHalf(s);   // bf16 is the upper half of 32 bits
                }
                if (t.half) { const unsigned h = toHalf(v); dst[2 * k] = (unsigned char)h; dst[2 * k + 1] = (unsigned char)(h >> 8); }
                else for (int q = 0; q < 4; ++q) dst[4 * k + q] = (unsigned char)(v >> (8 * q));
            }
            ok = std::fwrite(dst.data(), wide, now, o.f) == now;
            done += now;
        }
        const u64 bytes = t.count * wide, fill = padded(bytes) - bytes;
        static const char zero[32] = {0};
        if (ok && fill) ok = std::fwrite(zero, 1, (size_t)fill, o.f) == fill;
        total += bytes + fill;
    }
    if (ok) ok = std::fflush(o.f) == 0;
    std::fclose(o.f); o.f = NULL;
    if (!ok || std::rename(part.c_str(), to.c_str()) != 0) {
        if (err.empty()) err = "Cannot write " + to + ". Is the disk full?";
        std::remove(part.c_str());
        return false;
    }
    char line[160];
    std::snprintf(line, sizeof line, "%s: %lu tables of numbers, %.2f GB", name.c_str(), (unsigned long)all.size(), (double)total / 1e9);
    said = line;
    return true;
}

}  // namespace mk
