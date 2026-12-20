// What the track menus show for one track. Pure logic; the strings come from the file and are not trusted.
#pragma once
#include <string>
#include <string_view>
#include "engine/player.h"

namespace atom {

struct TrackInfo {
    int number = 0;                     // "Track 2" when the file says nothing about it
    TrackType type = TrackType::Video;
    std::string_view title, language, codec, channels, externalFile;   // UTF-8, as reported by the engine
    bool forced = false, hearingImpaired = false;
};
std::wstring trackLabel(const TrackInfo&);

std::string_view shortLanguageCode(std::string_view code);      // "ger" and "deu" become "de"; others stay as they are

// UTF-8 from a file as one line of text: no control or text-direction characters, at most 200 characters.
std::wstring displayText(std::string_view);

}  // namespace atom
