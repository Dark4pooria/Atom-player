// Reads GitHub's "latest release" JSON. Pure logic, no network. The result is only a hint where to look:
// trust comes from update_manifest.h alone.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "core/version.h"

namespace atom {

struct ReleaseFiles { Version version; std::string setupName, setupUrl, manifestUrl; uint64_t setupSize = 0; };

// nullopt: nothing newer, or not a usable release. Malformed JSON never throws.
std::optional<ReleaseFiles> pickRelease(std::string_view latestJson, Version current, bool allowLocalhost = false);
// https on api.github.com, github.com or *.githubusercontent.com; allowLocalhost adds http://127.0.0.1 (tests only).
bool allowedUrl(std::string_view url, bool allowLocalhost);

}  // namespace atom
