// MeshKiln - every parameter, once. The INI file, the checks on what arrives over HTTP, the
// Create panel and the Settings screens all come from this schema (external/INIx).
// SPDX-License-Identifier: MIT
#pragma once
#include <string>

#include "inix/Config.h"

namespace mk {

typedef inix::Json Json;
typedef inix::Values Values;     // section.name -> checked text
typedef inix::Config Settings;

const inix::Schema& schema();

// Values of one request or one moment, with the schema's default for what is missing.
double real(const Values& v, const std::string& key);
int integer(const Values& v, const std::string& key);
bool on(const Values& v, const std::string& key);
std::string text(const Values& v, const std::string& key);

}  // namespace mk
