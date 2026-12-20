#include "core/update_manifest.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <charconv>

#include "core/sha256.h"

namespace atom {

namespace {

constexpr size_t kSignatureBytes = 64, kSignatureText = 88;      // base64 of 64 bytes, with its two "="
using Signature = std::array<uint8_t, kSignatureBytes>;

int base64Digit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

// One signature has one spelling: no white space, full padding, unused bits zero.
std::optional<Signature> decodeSignature(std::string_view text) {
    if (text.size() != kSignatureText || !text.ends_with("==")) return std::nullopt;
    text.remove_suffix(2);
    Signature out{};
    size_t written = 0;
    uint32_t bits = 0;
    int count = 0;
    for (const char c : text) {
        const int digit = base64Digit(c);
        if (digit < 0) return std::nullopt;
        bits = bits << 6 | static_cast<uint32_t>(digit);
        count += 6;
        if (count >= 8) {
            count -= 8;
            out[written++] = static_cast<uint8_t>(bits >> count);
            bits &= (1u << count) - 1;
        }
    }
    return bits == 0 ? std::optional(out) : std::nullopt;
}

bool signedBy(const PublicKey& key, const Sha256Digest& digest, const Signature& signature) {
    struct { BCRYPT_ECCKEY_BLOB header; PublicKey point; } blob{{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32}, key};
    static_assert(sizeof blob == sizeof(BCRYPT_ECCKEY_BLOB) + sizeof(PublicKey));
    BCRYPT_KEY_HANDLE handle = nullptr;
    if (BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle,
                            reinterpret_cast<PUCHAR>(&blob), sizeof blob, 0) < 0)
        return false;
    const NTSTATUS status = BCryptVerifySignature(handle, nullptr, const_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()),
                                                  const_cast<PUCHAR>(signature.data()), static_cast<ULONG>(signature.size()), 0);
    BCryptDestroyKey(handle);
    return status == 0;
}

// Takes "<prefix><value>\n" off the front of text.
std::optional<std::string_view> takeLine(std::string_view& text, std::string_view prefix) {
    const size_t end = text.find('\n');
    if (end == text.npos || !text.starts_with(prefix)) return std::nullopt;
    const std::string_view value = text.substr(prefix.size(), end - prefix.size());
    text.remove_prefix(end + 1);
    return value;
}

std::optional<UpdateManifest> parseFields(std::string_view text) {
    const auto title = takeLine(text, "atom-player-update 1");
    const auto version = takeLine(text, "version=");
    const auto file = takeLine(text, "file=");
    const auto size = takeLine(text, "size=");
    const auto sha256 = takeLine(text, "sha256=");
    if (!title || !title->empty() || !version || !file || !size || !sha256 || !text.empty()) return std::nullopt;

    const auto number = parseVersion(*version);
    if (!number || toString(*number) != *version || *file != setupFileName(*number)) return std::nullopt;

    UpdateManifest manifest{.version = *number, .file = std::string(*file), .sha256 = std::string(*sha256)};
    std::from_chars(size->data(), size->data() + size->size(), manifest.size);
    if (std::to_string(manifest.size) != *size || manifest.size == 0 || manifest.size > kMaxSetupBytes) return std::nullopt;

    const bool hex = std::all_of(sha256->begin(), sha256->end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    return hex && sha256->size() == 64 ? std::optional(std::move(manifest)) : std::nullopt;
}

}  // namespace

std::string setupFileName(Version version) { return "AtomPlayer-Setup-" + toString(version) + ".exe"; }
std::string manifestFileName(Version version) { return "AtomPlayer-" + toString(version) + ".update"; }

std::optional<UpdateManifest> verifyManifest(std::string_view bytes, std::span<const PublicKey> keys) {
    constexpr std::string_view kMark = "\nsignature=";
    if (bytes.size() > kMaxManifestBytes || !bytes.ends_with('\n')) return std::nullopt;
    const size_t mark = bytes.rfind(kMark);
    if (mark == bytes.npos) return std::nullopt;
    const std::string_view signedText = bytes.substr(0, mark + 1);
    std::string_view signatureText = bytes.substr(mark + kMark.size());
    signatureText.remove_suffix(1);

    const auto signature = decodeSignature(signatureText);
    Sha256 hash;
    Sha256Digest digest;
    hash.add(signedText.data(), signedText.size());
    if (!signature || !hash.finish(digest)) return std::nullopt;
    if (std::none_of(keys.begin(), keys.end(), [&](const PublicKey& key) { return signedBy(key, digest, *signature); })) return std::nullopt;
    return parseFields(signedText);
}

}  // namespace atom
