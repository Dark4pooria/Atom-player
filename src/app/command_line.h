// AtomPlayer.exe [files or folders...] [--new-window] [--log=<file>] [--update-feed=<url>] [--data-dir=<folder>]
#pragma once
#include <string>
#include <vector>

namespace atom {

struct CommandLine {
    std::vector<std::wstring> paths;        // full paths, only such that may be opened
    bool newWindow = false;                 // does not join a running Atom Player
    std::wstring logFile, dataDir;
    std::wstring updateFeed;                // tests; empty unless it is a http://127.0.0.1 address
};
CommandLine parseCommandLine(const wchar_t* commandLine);      // anything it does not know is ignored

}  // namespace atom
