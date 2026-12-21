// How the engine is set up: protection first, then playback, look and cost. tests/player_tests.cpp checks every entry.
#pragma once
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace atom {

struct EngineOption { const char* name; const char* value; };

// Without these two a local file can make the engine contact a server. If one is refused, the engine must not start.
std::span<const EngineOption> requiredOptions();
std::span<const EngineOption> engineOptions();

// How large messages on the picture are, in its pixels: they grow with a large picture and stay readable on a small one.
// monitorScale: 1.5 at 150 %.
double messageSize(int pictureHeight, double monitorScale);
std::vector<std::pair<const char*, std::string>> messageStyle(double size);     // the engine's options for that

// Final "demuxer-lavf-o": local files only, and only formats that keep to their own file. formats = the engine's
// "demuxer-lavf-list".
std::string strictFormats(std::string_view formats);

}  // namespace atom
