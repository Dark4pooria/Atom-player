#include "engine/track_label.h"

#include <windows.h>

#include <algorithm>

#include "core/format.h"
#include "core/media_types.h"

namespace atom {

namespace {

constexpr size_t kMaxText = 200;

// Containers use three-letter codes (some languages have two); Windows only knows the two-letter ones.
struct Language { std::string_view three, two; };
constexpr Language kLanguages[] = {
    {"eng", "en"}, {"per", "fa"}, {"fas", "fa"}, {"spa", "es"}, {"fre", "fr"}, {"fra", "fr"}, {"ger", "de"}, {"deu", "de"},
    {"ita", "it"}, {"por", "pt"}, {"rus", "ru"}, {"jpn", "ja"}, {"chi", "zh"}, {"zho", "zh"}, {"kor", "ko"}, {"ara", "ar"},
    {"tur", "tr"}, {"hin", "hi"}, {"urd", "ur"}, {"ben", "bn"}, {"tam", "ta"}, {"tel", "te"}, {"mal", "ml"}, {"kan", "kn"},
    {"mar", "mr"}, {"pan", "pa"}, {"guj", "gu"}, {"dut", "nl"}, {"nld", "nl"}, {"swe", "sv"}, {"nor", "no"}, {"nob", "nb"},
    {"nno", "nn"}, {"dan", "da"}, {"fin", "fi"}, {"ice", "is"}, {"isl", "is"}, {"est", "et"}, {"lav", "lv"}, {"lit", "lt"},
    {"pol", "pl"}, {"cze", "cs"}, {"ces", "cs"}, {"slo", "sk"}, {"slk", "sk"}, {"slv", "sl"}, {"hrv", "hr"}, {"srp", "sr"},
    {"bos", "bs"}, {"mac", "mk"}, {"mkd", "mk"}, {"bul", "bg"}, {"rum", "ro"}, {"ron", "ro"}, {"hun", "hu"}, {"ukr", "uk"},
    {"bel", "be"}, {"gre", "el"}, {"ell", "el"}, {"alb", "sq"}, {"sqi", "sq"}, {"heb", "he"}, {"arm", "hy"}, {"hye", "hy"},
    {"geo", "ka"}, {"kat", "ka"}, {"aze", "az"}, {"kaz", "kk"}, {"uzb", "uz"}, {"kur", "ku"}, {"pus", "ps"}, {"tha", "th"},
    {"vie", "vi"}, {"ind", "id"}, {"may", "ms"}, {"msa", "ms"}, {"fil", "fil"}, {"tgl", "fil"}, {"bur", "my"}, {"mya", "my"},
    {"khm", "km"}, {"lao", "lo"}, {"mon", "mn"}, {"nep", "ne"}, {"sin", "si"}, {"tib", "bo"}, {"bod", "bo"}, {"swa", "sw"},
    {"amh", "am"}, {"afr", "af"}, {"cat", "ca"}, {"baq", "eu"}, {"eus", "eu"}, {"glg", "gl"}, {"wel", "cy"}, {"cym", "cy"},
    {"gle", "ga"},
};

std::wstring languageName(std::string_view code) {
    if (code.empty() || code == "und") return {};
    const size_t end = std::min(code.find_first_of("-_"), code.size());
    std::string tag(shortLanguageCode(code.substr(0, end)));
    tag += code.substr(end);
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (!GetLocaleInfoEx(displayText(tag).c_str(), LOCALE_SENGLISHLANGUAGENAME, name, LOCALE_NAME_MAX_LENGTH)) return {};
    const std::wstring_view found = name;
    return found.starts_with(L"Unknown") ? std::wstring() : std::wstring(found);
}

struct Codec { std::string_view id; const wchar_t* name; };
constexpr Codec kCodecs[] = {{"ac3", L"AC-3"}, {"eac3", L"E-AC-3"}, {"truehd", L"TrueHD"}, {"opus", L"Opus"}, {"vorbis", L"Vorbis"}};

std::wstring codecName(std::string_view codec) {
    if (codec.starts_with("pcm_")) return L"PCM";
    for (const Codec& known : kCodecs)
        if (codec == known.id) return known.name;
    std::wstring name = displayText(codec);
    CharUpperBuffW(name.data(), static_cast<DWORD>(name.size()));
    return name;
}

std::wstring soundFormat(const TrackInfo& track) {          // "AAC 5.1"
    const std::wstring codec = codecName(track.codec);
    const std::wstring channels = displayText(track.channels.substr(0, track.channels.find('(')));   // "5.1(side)"
    return codec.empty() || channels.empty() ? codec + channels : codec + L" " + channels;
}

}  // namespace

std::string_view shortLanguageCode(std::string_view code) {
    const auto known = std::ranges::find(kLanguages, code, &Language::three);
    return known == std::end(kLanguages) ? code : known->two;
}

std::wstring displayText(std::string_view utf8) {
    std::wstring text = fromUtf8(utf8.substr(0, kMaxText * 4));
    std::ranges::replace_if(text, [](wchar_t c) { return c == L'\n' || c == L'\t'; }, L' ');
    std::erase_if(text, [](wchar_t c) {
        return c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
    });
    if (text.size() > kMaxText) text.resize(kMaxText);
    return text;
}

std::wstring trackLabel(const TrackInfo& track) {
    if (!track.externalFile.empty()) return displayText(toUtf8(fileTitle(fromUtf8(track.externalFile))));
    const std::wstring language = languageName(track.language), title = displayText(track.title);
    if (!title.empty()) return language.empty() || title.find(language) != title.npos ? title : language + L": " + title;
    if (language.empty()) return L"Track " + std::to_wstring(track.number);

    std::wstring detail = track.type == TrackType::Audio ? soundFormat(track) : std::wstring();
    if (track.forced) detail = L"forced";
    if (track.hearingImpaired && track.type == TrackType::Subtitle) detail = L"SDH";
    return detail.empty() ? language : language + L" (" + detail + L")";
}

}  // namespace atom
