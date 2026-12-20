// One window for all files: a second start hands its files to the first one and ends.
#pragma once
#include <string>
#include <vector>

namespace atom {

// True: the running Atom Player has taken the files, so this process can end. False: this process is the one that stays.
bool handedToRunningInstance(const std::vector<std::wstring>& paths);

}  // namespace atom
