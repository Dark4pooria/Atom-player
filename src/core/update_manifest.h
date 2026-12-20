// The signed ".update" file that says which setup is genuine. Format: design, "Updates".
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include "core/version.h"

namespace atom {

using PublicKey = std::array<uint8_t, 64>;      // ECDSA P-256, X then Y, big-endian
struct UpdateManifest { Version version; std::string file; uint64_t size = 0; std::string sha256; };

inline constexpr size_t kMaxManifestBytes = 4096;
inline constexpr uint64_t kMaxSetupBytes = 200 * 1024 * 1024;
std::string setupFileName(Version);             // "AtomPlayer-Setup-1.2.3.exe"
std::string manifestFileName(Version);          // "AtomPlayer-1.2.3.update"

// Checks the signature over the raw bytes first and reads the fields only if one of the keys made it.
// Strict: exact field order, no extra lines, file must be "AtomPlayer-Setup-<version>.exe".
std::optional<UpdateManifest> verifyManifest(std::string_view bytes, std::span<const PublicKey> keys);

}  // namespace atom
