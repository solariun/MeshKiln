// MeshKiln - the AI model's files: which there are, what each does, where to get them.
// SPDX-License-Identifier: MIT
#pragma once
#include "Params.h"

namespace mk {

// {source, model, folder, installed, types: [{id, label, says, gigabytes, page, command}],
//  files: [{name, does, need, have, sizes: {q4, q8, f16}, links: {...}}]}
Json weights(const Values& settings);

}  // namespace mk
