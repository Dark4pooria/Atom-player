#include "engine/subtitle_finder.h"

#include <windows.h>

#include <algorithm>
#include <iterator>

#include "core/format.h"
#include "core/media_types.h"
#include "engine/track_label.h"

namespace atom {

namespace {

constexpr size_t kMaxFiles = 32;

bool same(std::wstring_view a, std::wstring_view b) {
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

struct FileName { std::wstring_view stem, extension; };
FileName split(std::wstring_view name) {
    const size_t dot = std::min(name.rfind(L'.'), name.size());
    return {name.substr(0, dot), name.substr(dot)};
}

// "film" and "film.en", but not "film2": that is another film.
bool belongs(std::wstring_view stem, std::wstring_view film) {
    return stem.size() >= film.size() && same(stem.substr(0, film.size()), film) && (stem.size() == film.size() || !IsCharAlphaNumericW(stem[film.size()]));
}

std::vector<std::wstring> filesStartingWith(const std::wstring& start) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW(longPath(start + L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE) return names;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.emplace_back(found.cFileName);
    } while (FindNextFileW(search, &found));
    FindClose(search);
    std::ranges::sort(names, naturalLess);
    return names;
}

bool isSubtitle(const std::wstring& name, const std::vector<std::wstring>& all) {
    const auto [stem, extension] = split(name);
    if (!isSubtitleExtension(extension) || same(extension, L".txt")) return false;      // mostly notes about the film
    const auto isIndex = [&stem](const std::wstring& other) { return same(split(other).stem, stem) && same(split(other).extension, L".idx"); };
    return !same(extension, L".sub") || std::ranges::none_of(all, isIndex);             // the engine reads the two together
}

bool leadsElsewhere(const std::wstring& path) {
    const FileName parts = split(path);
    return isSymbolicLink(path) || (same(parts.extension, L".idx") && isSymbolicLink(std::wstring(parts.stem) + L".sub"));
}

std::wstring languageText(std::wstring_view language, LCTYPE what) {
    wchar_t text[LOCALE_NAME_MAX_LENGTH];
    return GetLocaleInfoEx(std::wstring(language).c_str(), what, text, LOCALE_NAME_MAX_LENGTH) ? text : L"";
}

}  // namespace

int subtitleRank(std::wstring_view tags, std::wstring_view language) {
    const std::wstring_view code = language.substr(0, language.find(L'-'));
    const std::wstring names[] = {std::wstring(code), languageText(code, LOCALE_SENGLISHLANGUAGENAME), languageText(code, LOCALE_SNATIVELANGUAGENAME)};
    bool own = false, other = false, forced = false, hardOfHearing = false;
    for (size_t at = 0; at < tags.size();) {
        const auto start = std::find_if(tags.begin() + at, tags.end(), [](wchar_t c) { return IsCharAlphaNumericW(c) != 0; });
        const auto end = std::find_if_not(start, tags.end(), [](wchar_t c) { return IsCharAlphaNumericW(c) != 0; });
        std::wstring tag(start, end);
        CharLowerBuffW(tag.data(), static_cast<DWORD>(tag.size()));
        at = end - tags.begin();
        if (tag.empty()) continue;
        const bool named = own || other;        // the first language counts: "pt-BR", "en.hi"
        if (tag == L"forced" || tag == L"foreign") forced = true;
        else if (tag == L"sdh" || tag == L"cc" || (tag == L"hi" && named)) hardOfHearing = true;
        else if (!named) {
            const std::string text = toUtf8(tag);
            const std::wstring wanted = fromUtf8(shortLanguageCode(text));
            own = std::ranges::any_of(names, [&wanted](const std::wstring& name) { return same(name, wanted); });
            other = !own;
        }
    }
    return (own ? 0 : other ? 7 : 2) + (forced ? 4 : 0) + (hardOfHearing ? 1 : 0);
}

std::vector<FoundSubtitle> findSubtitles(const std::wstring& film, std::wstring_view language) {
    const std::wstring name = fileTitle(film), folder = film.substr(0, film.size() - name.size()), stem(split(name).stem);
    const std::vector<std::wstring> beside = filesStartingWith(folder + stem);

    // "film 2.srt" belongs to "film 2.mkv" if there is one.
    std::vector<std::wstring_view> otherFilms;
    for (const std::wstring& file : beside)
        if (const FileName parts = split(file); isMediaExtension(parts.extension) && parts.stem.size() > stem.size()) otherFilms.push_back(parts.stem);

    std::vector<FoundSubtitle> subtitles;
    for (const wchar_t* place : {L"", L"Subs", L"Subtitles"}) {
        if (*place && isSymbolicLink(folder + place)) continue;
        const std::wstring in = *place ? folder + place + L"\\" : folder;
        const std::vector<std::wstring> files = *place ? filesStartingWith(in + stem) : beside;
        for (const std::wstring& file : files) {
            const std::wstring_view found = split(file).stem;
            if (subtitles.size() == kMaxFiles || !belongs(found, stem) || !isSubtitle(file, files) || leadsElsewhere(in + file)) continue;
            if (std::ranges::any_of(otherFilms, [&](std::wstring_view other) { return belongs(found, other); })) continue;
            subtitles.push_back({in + file, subtitleRank(found.substr(stem.size()), language)});
        }
    }
    return subtitles;
}

}  // namespace atom
