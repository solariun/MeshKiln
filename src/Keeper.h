// MeshKiln - keeps the picture model in memory between pictures: sd-server of stable-diffusion.cpp as a
// child, asked over a socket file only this server knows. SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "inix/Json.h"

namespace mk {

class Keeper {
public:
    Keeper() : over_(true), halt_(false), ready_(false) {}
    ~Keeper() { stop(); }
    bool holds(const std::vector<std::string>& argv) const;   // that very program was started and has not ended
    bool up(const std::vector<std::string>& argv) const { return holds(argv) && ready_; }   // and it has answered: its model is in memory
    bool alive() const { return !over_; }
    // The fault says that the program itself fell or never answered, not that one picture went wrong.
    static bool fell(const std::string& fault) { return fault.compare(0, 18, "The picture model ") == 0; }
    // Draws one picture with it, starting it first if need be. Returns the fault in words, or empty.
    // tell(step, part): 2 reads the words, 3 loads the painter, 4 draws; part runs from 0 to 1.
    std::string draw(const std::vector<std::string>& argv, int niceness, double timeoutSeconds, const std::string& socket, const std::string& log,
                     const inix::Json& request, const std::string& out, const std::function<bool()>& halted, const std::function<void(int, double)>& tell);
    void stop();   // gives the memory back; waits for a picture being drawn

private:
    bool ask(const std::string& method, const std::string& path, const std::string& body, std::string& answer) const;
    void end();
    mutable std::mutex m_, use_;   // m_: argv_; use_: one picture or one stop at a time
    std::vector<std::string> argv_;
    std::string socket_;
    std::atomic<bool> over_, halt_, ready_;
    std::thread thread_;
};

std::string base64(const std::string& s);
bool unbase64(const std::string& s, std::string& out);

}  // namespace mk
