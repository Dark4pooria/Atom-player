#include "core/release_feed.h"

#include <algorithm>

#include "core/json.h"
#include "core/update_manifest.h"

namespace atom {

namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

bool startsWithNoCase(std::string_view text, std::string_view lowerPrefix) {
    return text.size() >= lowerPrefix.size() &&
           std::equal(lowerPrefix.begin(), lowerPrefix.end(), text.begin(), [](char p, char c) { return p == lower(c); });
}

const json::Value* findAsset(const json::Value& release, std::string_view name) {
    const auto& assets = release.array("assets");
    const auto asset = std::find_if(assets.begin(), assets.end(), [&](const json::Value& a) { return a.text("name") == name; });
    return asset == assets.end() ? nullptr : &*asset;
}

std::optional<uint64_t> setupBytes(const json::Value& asset) {
    const json::Value* size = asset.find("size");
    if (!size || !(size->number >= 1 && size->number <= static_cast<double>(kMaxSetupBytes))) return std::nullopt;
    return static_cast<uint64_t>(size->number);
}

}  // namespace

std::optional<ReleaseFiles> pickRelease(std::string_view latestJson, Version current, bool allowLocalhost) {
    const auto release = json::parse(latestJson);
    if (!release || release->isTrue("draft") || release->isTrue("prerelease")) return std::nullopt;
    const std::string_view tag = release->text("tag_name");
    const auto version = tag.starts_with('v') ? parseVersion(tag) : std::nullopt;
    if (!version || *version <= current) return std::nullopt;

    ReleaseFiles files{.version = *version, .setupName = setupFileName(*version)};
    const json::Value* const setup = findAsset(*release, files.setupName);
    const json::Value* const manifest = findAsset(*release, manifestFileName(*version));
    if (!setup || !manifest) return std::nullopt;
    files.setupUrl = setup->text("browser_download_url");
    files.manifestUrl = manifest->text("browser_download_url");
    const auto size = setupBytes(*setup);
    if (!size || !allowedUrl(files.setupUrl, allowLocalhost) || !allowedUrl(files.manifestUrl, allowLocalhost)) return std::nullopt;
    files.setupSize = *size;
    return files;
}

bool allowedUrl(std::string_view url, bool allowLocalhost) {
    // Only plain printable characters: nothing a URL parser further down could read differently.
    if (!std::all_of(url.begin(), url.end(), [](char c) { return c > ' ' && c < 0x7F && c != '\\'; })) return false;
    constexpr std::string_view kHttps = "https://", kHttp = "http://";
    const bool https = startsWithNoCase(url, kHttps);
    if (!https && !startsWithNoCase(url, kHttp)) return false;
    url.remove_prefix(https ? kHttps.size() : kHttp.size());

    std::string host(url.substr(0, url.find_first_of("/?#")));
    std::transform(host.begin(), host.end(), host.begin(), lower);
    if (!https) {
        constexpr std::string_view kLocal = "127.0.0.1";
        if (!allowLocalhost || !host.starts_with(kLocal)) return false;
        const std::string_view port = std::string_view(host).substr(kLocal.size());
        return port.empty() || (port.size() > 1 && port[0] == ':' && port.find_first_not_of("0123456789", 1) == port.npos);
    }
    if (host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != host.npos) return false;   // no user name, no port
    constexpr std::string_view kAssets = ".githubusercontent.com";
    return host == "api.github.com" || host == "github.com" || (host.size() > kAssets.size() && host.ends_with(kAssets));
}

}  // namespace atom
