// How the engine is set up: protection first, then playback, look and cost. tests/player_tests.cpp checks every entry.
#pragma once
#include <windows.h>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "engine/drawing.h"

namespace atom {

struct EngineOption { const char* name; const char* value; };

// Without these two a local file can make the engine contact a server. If one is refused, the engine must not start.
std::span<const EngineOption> requiredOptions();
std::span<const EngineOption> engineOptions();

// What the two ways of drawing need besides, to be set after the others. Size: what the engine draws in Composition.
struct EngineChoice { const char* name; std::string value; };
std::vector<EngineChoice> drawingOptions(Drawing, HWND host, SIZE size);
std::string pictureSizeOption(SIZE);        // "1920x1080", for "d3d11-composition-size"

// Final "demuxer-lavf-o": local files only, and only formats that keep to their own file. formats = the engine's
// "demuxer-lavf-list".
std::string strictFormats(std::string_view formats);

}  // namespace atom
