// MeshKiln - who holds the memory of the graphics chip and of the computer now, for the page.
// SPDX-License-Identifier: MIT
#pragma once
#include <string>

#include "inix/Json.h"

namespace mk {

// {chip: {total, used, other, free, parts: [{kind, bytes}]},
//  ram:  {total, used, chip, other, kept, free, parts: [{kind, bytes, files}]}}, all in bytes.
// `parts` are the programs this server started: kind "picture" holds a picture model, "shape" makes a 3D model.
// `chip` is there for an AMD chip on Linux, `ram` on Linux; elsewhere they are left out.
// ram.chip is what the graphics chip took from the computer's memory, ram.kept files that Linux keeps ready
// and gives back when something needs the room. Answers from at most a second ago.
inix::Json memory();

// What the programs this server started hold on the graphics chip now, in bytes, counting those that were started
// with `mark` among their words: the folder of one request, to learn how much a model of its kind takes. 0: not known.
double chipHeld(const std::string& mark);
// What the graphics chip may use, in bytes, where the system says so: an AMD chip on Linux. 0: not known.
// At that limit Linux does not refuse: it moves what is idle aside, and trouble comes later, for everything.
double chipLimit();
// The computer's memory in bytes, 0 where the system does not say; and whether the graphics chip takes its memory from it,
// as a built-in AMD chip does. MESHKILN_RAM_GB and MESHKILN_CHIP_GB stand in for a machine of another size, for the tests.
double ramTotal();
bool chipShares();
// The same, with what they hold in the computer's memory of their own (not their files).
void held(const std::string& mark, double& chip, double& ram);

}  // namespace mk
