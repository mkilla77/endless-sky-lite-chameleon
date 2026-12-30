/* ZipFile.cpp (ES-lite port): no zipped plugins. Based on source/ZipFile.h of
Endless Sky v0.11.4 (GPL-3.0-or-later); this file is under the same licence. */

#include "ZipFile.h"

using namespace std;

ZipFile::ZipFile(const filesystem::path &zipPath) : basePath(zipPath) {}
ZipFile::~ZipFile() {}
vector<filesystem::path> ZipFile::ListFiles(const filesystem::path &, bool, bool) const { return {}; }
bool ZipFile::Exists(const filesystem::path &) const { return false; }
string ZipFile::ReadFile(const filesystem::path &) const { return {}; }
