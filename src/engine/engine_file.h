// Loads <exe folder>\engine\libmpv-2.dll, and only if it is exactly the file this build was made with.
#pragma once
#include <windows.h>
#include <string>

namespace atom {
// Worker thread only (hashes 99 MB). nullptr: error holds a sentence for the user.
HMODULE loadTrustedEngine(std::wstring& error);
std::string engineVersion();                    // build id from engine\version.txt, for the About window
}  // namespace atom
