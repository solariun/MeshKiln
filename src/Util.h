// MeshKiln - files, text and time. SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

namespace mk {

bool readFile(const std::string& path, std::string& out, size_t limit = (size_t)-1);
// Writes a temporary beside the target, then renames: a reader never sees half a file.
bool writeFile(const std::string& path, const std::string& data);
bool exists(const std::string& path);
bool isDir(const std::string& path);
bool makeDirs(const std::string& path);
bool removeTree(const std::string& path);
std::vector<std::string> listDir(const std::string& path);
long long fileSize(const std::string& path);
long long fileTime(const std::string& path);
long long fileStamp(const std::string& path);   // microseconds: tells two quick edits apart
long long freeBytes(const std::string& path);

std::string trim(const std::string& s);
std::string lower(std::string s);
bool startsWith(const std::string& s, const std::string& p);
bool endsWith(const std::string& s, const std::string& p);
std::string cleanText(const std::string& s, size_t max);  // no control characters, whole UTF-8
std::string slug(const std::string& s);                   // safe as a file name
bool safeId(const std::string& s);                        // one plain file name, not hidden
std::string randomId(int bytes);
std::string stamp(long long t);                           // 20261224-183000, local time
std::string num(double v);

}  // namespace mk
