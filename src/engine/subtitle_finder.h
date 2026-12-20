// Finds the subtitle files that belong to a film by their names: "film.srt", "film.en.srt", "film (English).forced.ass",
// in the folder of the film and in "Subs" or "Subtitles" beside it.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace atom {

struct FoundSubtitle {
    std::wstring path;
    int rank = 0;           // the lowest one suits the user best
};
// The language is the one of Windows, "en-GB". Natural order, a film's own folder first. Reads the disk.
std::vector<FoundSubtitle> findSubtitles(const std::wstring& film, std::wstring_view language);

// For what stands between the name of the film and the extension, ".eng.forced". First the language of the user, then
// files that name no language, then the others; those for the hard of hearing and for foreign parts only behind the full ones.
int subtitleRank(std::wstring_view tags, std::wstring_view language);

}  // namespace atom
