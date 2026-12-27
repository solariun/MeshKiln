// SPDX-License-Identifier: MIT
#include "Keeper.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "Process.h"
#include "Util.h"

namespace mk {

using inix::Json;

namespace {
const char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
void rest(int ms) { usleep((useconds_t)ms * 1000); }
}  // namespace

std::string base64(const std::string& s) {
    std::string o;
    o.reserve(s.size() / 3 * 4 + 4);
    for (size_t i = 0; i < s.size(); i += 3) {
        const size_t left = s.size() - i;
        const unsigned v = (unsigned)(unsigned char)s[i] << 16 | (left > 1 ? (unsigned)(unsigned char)s[i + 1] << 8 : 0) | (left > 2 ? (unsigned)(unsigned char)s[i + 2] : 0);
        o += kDigits[v >> 18]; o += kDigits[v >> 12 & 63];
        o += left > 1 ? kDigits[v >> 6 & 63] : '=';
        o += left > 2 ? kDigits[v & 63] : '=';
    }
    return o;
}

bool unbase64(const std::string& s, std::string& out) {
    signed char at[256];
    std::memset(at, -1, sizeof at);
    for (int i = 0; i < 64; ++i) at[(unsigned char)kDigits[i]] = (signed char)i;
    unsigned v = 0;
    int bits = 0;
    out.clear();
    for (size_t i = 0; i < s.size() && s[i] != '='; ++i) {
        if (at[(unsigned char)s[i]] < 0) return false;
        v = (v << 6 | (unsigned)at[(unsigned char)s[i]]) & 0xFFFFFF;
        if ((bits += 6) >= 8) { bits -= 8; out += (char)(v >> bits & 255); }
    }
    return true;
}

bool Keeper::holds(const std::vector<std::string>& argv) const {
    std::lock_guard<std::mutex> lock(m_);
    return !over_ && argv_ == argv;
}

bool Keeper::ask(const std::string& method, const std::string& path, const std::string& body, std::string& answer) const {
    struct sockaddr_un a;
    std::memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    if (socket_.size() >= sizeof a.sun_path) return false;
    std::strcpy(a.sun_path, socket_.c_str());
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    struct timeval t = {30, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
    bool good = connect(fd, (struct sockaddr*)&a, sizeof a) == 0;
    const std::string all = method + " " + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: " + num((double)body.size()) + "\r\n\r\n" + body;
#ifdef MSG_NOSIGNAL
    const int flags = MSG_NOSIGNAL;
#else
    const int flags = 0;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    for (size_t k = 0; good && k < all.size();) { const ssize_t n = send(fd, all.data() + k, all.size() - k, flags); if (n > 0) k += (size_t)n; else good = false; }
    std::string got;
    char buf[65536];
    for (ssize_t n; good && got.size() < (64u << 20) && (n = recv(fd, buf, sizeof buf, 0)) > 0;) got.append(buf, (size_t)n);
    close(fd);
    const size_t at = got.find("\r\n\r\n");
    if (!good || at == std::string::npos) return false;
    answer = got.substr(at + 4);
    return got.compare(0, 9, "HTTP/1.1 ") == 0 && got[9] == '2';
}

void Keeper::end() {
    halt_ = true;
    if (thread_.joinable()) thread_.join();
    halt_ = false;
    ready_ = false;
    if (!socket_.empty()) std::remove(socket_.c_str());
}

void Keeper::stop() { std::lock_guard<std::mutex> one(use_); end(); }

std::string Keeper::draw(const std::vector<std::string>& argv, int niceness, double timeout, const std::string& socket, const std::string& log,
                         const Json& request, const std::string& out, const std::function<bool()>& halted, const std::function<void(int, double)>& tell) {
    std::lock_guard<std::mutex> one(use_);
    const double t0 = (double)std::time(NULL);
    if (socket.size() > 100) return "The path of the work folder is too long to keep the picture model in memory.";
    std::string s;
    tell(2, 0);
    if (!holds(argv)) {
        end();
        std::remove(socket.c_str());
        { std::lock_guard<std::mutex> lock(m_); argv_ = argv; socket_ = socket; over_ = false; }
        thread_ = std::thread([this, argv, niceness, log]() {
            FILE* f = std::fopen(log.c_str(), "wb");
            // It lives for days, so its log keeps the beginning, where the faults are, and is never large.
            size_t lines = 0;
            runProcess(argv, niceness, 1e12, halt_, [&](const std::string& l) { if (f && ++lines < 5000) { std::fprintf(f, "%s\n", l.c_str()); std::fflush(f); } });
            if (f) std::fclose(f);
            over_ = true;
        });
        while (!ask("GET", "/sdcpp/v1/models/status", "", s)) {
            if (halted()) { end(); return "Stopped."; }
            if (over_) return "The picture model could not be kept in memory.";
            if (std::time(NULL) - t0 > 120) { end(); return "The picture model did not answer."; }
            rest(100);
        }
        ready_ = true;
    }
    Json j;
    if (!ask("POST", "/sdcpp/v1/img_gen", request.dump(), s) || !Json::parse(s, j) || !safeId(j.get("id").asString())) { end(); return "The picture model did not take the request."; }
    const std::string id = j.get("id").asString();
    int step = 2, lost = 0;
    for (;;) {
        rest(250);
        // Its own way to cancel waits for the end of a step, up to 20 seconds; the memory is quickly filled again.
        if (halted()) { end(); return "Stopped."; }
        if (over_) return "The picture model stopped by itself. Not enough memory is the usual cause.";
        if (std::time(NULL) - t0 > timeout) { end(); return "Stopped after " + num(timeout / 60) + " minutes, the limit in Settings."; }
        if (!ask("GET", "/sdcpp/v1/jobs/" + id, "", s) || !Json::parse(s, j)) { if (++lost > 20) { end(); return "The picture model does not answer any more."; } continue; }
        lost = 0;
        const std::string state = j.get("status").asString();
        if (state == "completed") {
            std::string png;
            const std::string b = j.get("result").get("images").at(0).get("b64_json").asString();
            if (b.empty() || !unbase64(b, png) || !writeFile(out, png)) return "The picture could not be saved.";
            return "";
        }
        if (state == "failed" || state == "cancelled") {
            const std::string why = cleanText(j.get("error").get("message").asString(), 300);
            end();   // whatever is wrong with it, the next picture starts afresh
            return why.empty() ? "The program that draws failed." : why;
        }
        const Json p = j.get("progress");
        const std::string at = p.get("stage").asString();
        const double all = p.get("total").asNumber(), part = all > 0 ? std::min(1.0, p.get("completed").asNumber() / all) : 0;
        if (at == "conditioning" || at == "vae_encode") step = 3;
        if (at == "sampling") { step = 4; tell(4, part); }
        else if (at == "vae_decode" || at == "encoding") tell(4, 1);
        else if (step < 4) tell(step, part);
    }
}

}  // namespace mk
