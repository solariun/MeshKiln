// MeshKiln - a network as its makers published it (safetensors), written as the engine reads it (GGUF).
// SPDX-License-Identifier: MIT
#pragma once
#include <string>

namespace mk {

// What the engine's own converter does for the networks that shape a model, without Python: every name kept,
// tables of numbers (two sides and more) at 16 bits, single rows at 32, the makers' settings (`config`, a JSON
// file, may be missing) kept inside as trellis.config_json. `arch` and `name` are the engine's words for the
// network: pixal3d-ss-flow and ss_flow, pixal3d-slat-flow and shape_flow_512. Written beside `to` and renamed,
// so a broken run leaves no half file. `said` gets one line about what was written.
bool convertWeights(const std::string& from, const std::string& config, const std::string& arch, const std::string& name,
                    const std::string& to, std::string& said, std::string& err);

}  // namespace mk
