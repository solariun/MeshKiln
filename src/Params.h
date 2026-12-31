// MeshKiln - every parameter, once. The INI file, the checks on what arrives over HTTP, the
// Create panel and the Settings screens all come from this schema (external/INIx).
// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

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

// The pieces a model is cut into, as the picture model is told them: "RED: the head; BLUE: the body".
struct Piece { std::string color, words; };
extern const char* const kPaints[7][2];   // the colours a list may use, and how the page shows each
std::string usualPieces(bool small);      // the list of a model kit (spec.md, D26); small: the arms apart too
bool piecesOf(const std::string& list, std::vector<Piece>& out, std::string& err);   // two to seven, each colour once
std::string paintsOf(const std::string& list);   // its colours for the cutter, "ff0000,0060ff"; "" for a list that is none

}  // namespace mk
