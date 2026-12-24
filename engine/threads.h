// The number of processor threads to use: --threads if given, else all of them. For our own code
// and for the files that speed.patch changes; the engine alone keeps to --threads only in part.
// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <thread>

namespace trellis {
extern int g_cpu_threads;   // the engine's, in trellis_model.cpp
inline int cores() { return g_cpu_threads > 0 ? g_cpu_threads : std::max(1, (int)std::thread::hardware_concurrency()); }
}
