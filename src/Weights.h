// MeshKiln - the AI model's files: which there are, what each does, where to get them.
// SPDX-License-Identifier: MIT
#pragma once
#include "Params.h"

namespace mk {

// {source, model, folder, installed, types: [{id, label, says, bytes, folder, page, command, ready, used, have}],
//  files: [{name, does, need, have, sizes: {q4, q8, f16}, links: {...}}]}
Json weights(const Values& settings);
// For the panel every page shows: {online, id, label, types: [{id, label}]}, the types that are
// complete on this server. Cheap: it only looks at file sizes.
Json online(const Values& settings, bool works);
// Where a type (q4, q8, f16) is on this server, ready to use; empty if it is not.
std::string weightsFolder(const Values& settings, const std::string& type);

}  // namespace mk
