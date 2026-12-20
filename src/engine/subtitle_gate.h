// Checks a subtitle file before the engine reads it. The engine lays out text without any limits: a few megabytes of
// nonsense take gigabytes of memory or stop the picture for minutes.
#pragma once
#include <cstdint>
#include <string>

namespace atom {

enum class SubtitleCheck { Fine, Unreadable, TooLarge };

struct SubtitleText { uint64_t bytes = 0; size_t lines = 0; };      // as the engine will keep it in memory

// Reads the whole file, so not on the window's thread. Files that are loaded together share the limits of a single one:
// `used` is what those before it take, and grows if this one is fine.
SubtitleCheck checkSubtitle(const std::wstring& path, SubtitleText& used);
inline SubtitleCheck checkSubtitle(const std::wstring& path) { SubtitleText none; return checkSubtitle(path, none); }

}  // namespace atom
