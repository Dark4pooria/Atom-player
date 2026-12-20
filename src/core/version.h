#pragma once
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace atom {
struct Version { int major = 0, minor = 0, patch = 0; auto operator<=>(const Version&) const = default; };
std::optional<Version> parseVersion(std::string_view);   // "1.2.3" or "v1.2.3", nothing else
std::string toString(Version);
Version appVersion();                                    // from the VERSION file, compiled in as ATOM_VERSION
}  // namespace atom
