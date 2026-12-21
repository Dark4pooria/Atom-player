// File names that come from outside: the command line, a second start of the program, dropped files. Untrusted text.
#pragma once
#include <windows.h>
#include <shellapi.h>
#include <span>
#include <string>
#include <vector>

namespace atom {

// Full paths of the files and folders that Atom Player may open; addresses, devices and pipes are left out. Never touches a disk.
std::vector<std::wstring> openablePaths(std::vector<std::wstring> paths);

std::wstring packPaths(const std::vector<std::wstring>& paths);              // for another Atom Player: each ends with \0
std::vector<std::wstring> unpackPaths(std::span<const std::byte> data);      // empty if anything about the data is wrong

// The names as they were dropped, at most as many as openablePaths() takes. App::openPaths() checks them and answers
// when none may be opened.
std::vector<std::wstring> droppedPaths(HDROP);

}  // namespace atom
