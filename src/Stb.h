// MeshKiln - the few stb functions used, behind our own names. The engine's copy of stb has other
// parameters than the original; stb.cpp sees both, so the compiler checks every call.
// SPDX-License-Identifier: MIT
#pragma once

namespace mk {

unsigned char* pictureLoad(const char* path, int& w, int& h);   // RGBA; pictureFree() it
void pictureFree(unsigned char* p);
bool pictureSize(const unsigned char* data, int size, int& w, int& h);
bool pictureWritePng(const char* path, int w, int h, const unsigned char* rgba);

}  // namespace mk
