// MeshKiln - runs one program, line by line, and can stop it. SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace mk {

struct ProcessResult { bool started, stopped, timedOut; int code, signal; };

// Runs argv (no shell), calling onLine for each line of its output and errors together.
// `stop` turning true ends the program and everything it started.
ProcessResult runProcess(const std::vector<std::string>& argv, int niceness, double timeoutSeconds,
                         const std::atomic<bool>& stop, const std::function<void(const std::string&)>& onLine);

}  // namespace mk
