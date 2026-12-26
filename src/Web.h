// MeshKiln - the HTTP side: page, queue, library, settings. docs/API.md lists it all.
// SPDX-License-Identifier: MIT
#pragma once
#include "Draw.h"
#include "inix/Editor.h"

namespace mk {

class Web {
public:
    Web(Settings& s, Queue& q, Library& l, Draw& d);
    inix::Response answer(const inix::Request& r);
    static size_t bodyLimit(Settings& s, const inix::Request& r);

private:
    bool admin(const inix::Request& r) const;    // no password set, or the right one sent
    inix::Response jobs(const inix::Request& r);
    inix::Response models(const inix::Request& r);
    inix::Response pictures(const inix::Request& r);
    inix::Response info(const inix::Request& r) const;
    Settings& settings_;
    Queue& queue_;
    Library& library_;
    Draw& draw_;
    inix::Editor editor_;
};

// What stops the engine from running, as sentences; empty when all is well.
std::vector<std::string> engineFaults(const Values& v);

}  // namespace mk
