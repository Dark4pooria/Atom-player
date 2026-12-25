// A short sentence for the user about what a key or a click has just done. The window shows it as a sign.
#pragma once
#include <string>

namespace atom {

struct Message {
    enum class Kind { Back, Forward, Start, End, Volume, Muted, Speed, Repeat, Loop, Track, Picture, Warning } kind = Kind::Warning;
    std::wstring text;          // "+30 s", "Volume 80 %"
    std::wstring detail;        // of a skip: "10:12 / 22:05"
    int ms = 1200;              // how long it stays
    unsigned serial = 0;        // another one with every message, also when the words are the same
};

}  // namespace atom
