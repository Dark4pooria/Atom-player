// Checks a subtitle file before the engine reads it. The engine lays out text without any limits: a few megabytes of
// nonsense take gigabytes of memory or stop the picture for minutes.
#pragma once
#include <string>

namespace atom {

enum class SubtitleCheck { Fine, Unreadable, TooLarge };
SubtitleCheck checkSubtitle(const std::wstring& path);      // reads the whole file, so not on the window's thread

}  // namespace atom
