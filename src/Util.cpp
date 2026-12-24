// SPDX-License-Identifier: MIT
#include "Util.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace mk {

bool readFile(const std::string& path, std::string& out, size_t limit) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    size_t n;
    bool ok = true;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) {
        if (out.size() + n > limit) { ok = false; break; }
        out.append(buf, n);
    }
    ok = ok && !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool writeFile(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp" + randomId(4);
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fclose(f) == 0 && ok;
    ok = ok && std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

bool exists(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0; }
bool isDir(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0 && S_ISDIR(s.st_mode); }

bool makeDirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/') {
            const std::string d = path.substr(0, i);
            if (!isDir(d) && mkdir(d.c_str(), 0755) != 0 && !isDir(d)) return false;
        }
    return isDir(path);
}

bool removeTree(const std::string& path) {
    struct stat s;
    if (lstat(path.c_str(), &s) != 0) return false;
    if (S_ISDIR(s.st_mode)) {   // lstat: a symbolic link is removed, never followed
        const std::vector<std::string> names = listDir(path);
        for (size_t i = 0; i < names.size(); ++i) removeTree(path + "/" + names[i]);
        return rmdir(path.c_str()) == 0;
    }
    return unlink(path.c_str()) == 0;
}

std::vector<std::string> listDir(const std::string& path) {
    std::vector<std::string> v;
    DIR* d = opendir(path.c_str());
    if (!d) return v;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n != "." && n != "..") v.push_back(n);
    }
    closedir(d);
    std::sort(v.begin(), v.end());
    return v;
}

long long fileSize(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0 ? (long long)s.st_size : -1; }
long long fileTime(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0 ? (long long)s.st_mtime : 0; }

long long fileStamp(const std::string& p) {
    struct stat s;
    if (stat(p.c_str(), &s) != 0) return 0;
#ifdef __APPLE__
    const struct timespec t = s.st_mtimespec;
#else
    const struct timespec t = s.st_mtim;
#endif
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

long long freeBytes(const std::string& p) {
    struct statvfs s;
    return statvfs(p.c_str(), &s) == 0 ? (long long)s.f_bavail * (long long)s.f_frsize : -1;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (size_t i = 0; i < s.size(); ++i) s[i] = (char)std::tolower((unsigned char)s[i]);
    return s;
}

bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::string cleanText(const std::string& in, size_t max) {
    std::string s;
    for (size_t i = 0; i < in.size() && s.size() < max; ++i) {
        const unsigned char c = (unsigned char)in[i];
        if (c >= 0x20 && c != 0x7F) s += (char)c;
    }
    // Do not leave half of a UTF-8 character at the cut.
    if (s.size() == max) {
        size_t i = s.size();
        while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) --i;
        if (i > 0 && (unsigned char)s[i - 1] >= 0xC0) s.resize(i - 1);
    }
    return trim(s);
}

std::string slug(const std::string& in) {
    std::string s;
    for (size_t i = 0; i < in.size() && s.size() < 48; ++i) {
        const char c = in[i];
        if (std::isalnum((unsigned char)c) && (unsigned char)c < 128) s += c;
        else if (!s.empty() && s[s.size() - 1] != '-') s += '-';
    }
    while (!s.empty() && s[s.size() - 1] == '-') s.resize(s.size() - 1);
    return s.empty() ? "model" : s;
}

bool safeId(const std::string& s) {
    if (s.empty() || s.size() > 200 || s[0] == '.') return false;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '/' || s[i] == '\\' || (unsigned char)s[i] < 0x20) return false;
    return true;
}

std::string randomId(int bytes) {
    std::string raw((size_t)bytes, 0), out;
    const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    ssize_t got = fd >= 0 ? read(fd, &raw[0], raw.size()) : -1;
    if (fd >= 0) close(fd);
    if (got != (ssize_t)raw.size()) std::abort();   // ids guard other people's jobs: never guess them
    static const char* hex = "0123456789abcdef";
    for (size_t i = 0; i < raw.size(); ++i) { out += hex[((unsigned char)raw[i]) >> 4]; out += hex[raw[i] & 15]; }
    return out;
}

std::string stamp(long long t) {
    const time_t tt = (time_t)t;
    struct tm tmv;
    localtime_r(&tt, &tmv);
    char b[32];
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tmv);
    return b;
}

std::string num(double v) { char b[40]; std::snprintf(b, sizeof b, "%.10g", v); return b; }

}  // namespace mk
