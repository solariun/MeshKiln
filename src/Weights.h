// MeshKiln - the AI model's files: which there are, what each does, where to get them.
// SPDX-License-Identifier: MIT
#pragma once
#include "Params.h"

namespace mk {

// {source, model, folder, installed, types: [{id, label, says, bytes, folder, page, command, ready, used, have}],
//  files: [{name, does, need, have, sizes: {q4, q8, f16}, links: {...}}],
//  extras: [{id, label, says, bytes, page, command, ready, files: [{name, does, bytes, have, link}]}]}
Json weights(const Values& settings);
// For the panel every page shows: {online, id, label, types: [{id, label}]}, the types that are
// complete on this server. Cheap: it only looks at file sizes.
Json online(const Values& settings, bool works);
// The other AI models (shape.model) that a request may name. Empty if its files are here, else
// a sentence saying what is missing or cannot be combined.
// `sides`: Look-alike may take several pictures (lookSides); the files for that are then asked for too.
std::string modelFault(const std::string& folder, const std::string& model, const std::string& detail, bool color, size_t pictures, bool sides = false);
// Whether the engine in use takes several pictures for Look-alike: it was built with engine/views.patch, which
// leaves the folder meshkiln-views beside it.
bool lookSides(const Values& settings);
// Where a type (q4, q8, f16) is on this server, ready to use; empty if it is not.
std::string weightsFolder(const Values& settings, const std::string& type);

}  // namespace mk
