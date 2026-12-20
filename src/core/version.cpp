#include "core/version.h"

#include <charconv>
#include <format>

namespace atom {

std::optional<Version> parseVersion(std::string_view text) {
    if (text.starts_with('v')) text.remove_prefix(1);
    Version version;
    int* const parts[] = {&version.major, &version.minor, &version.patch};
    const char* at = text.data();
    const char* const end = at + text.size();
    for (int* part : parts) {
        if (part != parts[0] && (at == end || *at++ != '.')) return std::nullopt;
        if (at == end || *at < '0' || *at > '9') return std::nullopt;   // from_chars would take a minus sign
        const auto [next, error] = std::from_chars(at, end, *part);
        if (error != std::errc{} || (*at == '0' && next != at + 1)) return std::nullopt;
        at = next;
    }
    return at == end ? std::optional(version) : std::nullopt;
}

std::string toString(Version v) { return std::format("{}.{}.{}", v.major, v.minor, v.patch); }

Version appVersion() {
    static const Version version = parseVersion(ATOM_VERSION).value_or(Version{});
    return version;
}

}  // namespace atom
