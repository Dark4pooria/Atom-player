// Throwaway update keys for tests. The user's real key is never involved.
#pragma once
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "core/sha256.h"
#include "core/update_manifest.h"

namespace atom::test {

inline std::string toBase64(const std::vector<uint8_t>& bytes) {
    constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const size_t count = std::min<size_t>(3, bytes.size() - i);
        uint32_t bits = 0;
        for (size_t n = 0; n < 3; ++n) bits = bits << 8 | (n < count ? bytes[i + n] : 0u);
        for (size_t n = 0; n < 4; ++n) out += n <= count ? kDigits[bits >> (18 - 6 * n) & 63] : '=';
    }
    return out;
}

class SigningKey {
public:
    SigningKey() {
        BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &key_, 256, 0);
        BCryptFinalizeKeyPair(key_, 0);
        uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + sizeof(PublicKey)];
        ULONG size = 0;
        BCryptExportKey(key_, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob, sizeof blob, &size, 0);
        std::copy(blob + sizeof(BCRYPT_ECCKEY_BLOB), blob + sizeof blob, publicKey.begin());
    }
    ~SigningKey() { BCryptDestroyKey(key_); }
    SigningKey(const SigningKey&) = delete;
    SigningKey& operator=(const SigningKey&) = delete;

    std::string sign(std::string_view text) const {              // base64 of r||s over the text
        Sha256 hash;
        Sha256Digest digest{};
        hash.add(text.data(), text.size());
        hash.finish(digest);
        std::vector<uint8_t> signature(64);
        ULONG size = 0;
        BCryptSignHash(key_, nullptr, digest.data(), static_cast<ULONG>(digest.size()), signature.data(), 64, &size, 0);
        return toBase64(signature);
    }
    std::string signManifest(const std::string& text) const { return text + "signature=" + sign(text) + "\n"; }

    PublicKey publicKey{};
private:
    BCRYPT_KEY_HANDLE key_ = nullptr;
};

inline std::string manifestText(const std::string& version, uint64_t size, const std::string& sha256) {
    return "atom-player-update 1\nversion=" + version + "\nfile=AtomPlayer-Setup-" + version + ".exe\nsize=" + std::to_string(size) +
           "\nsha256=" + sha256 + "\n";
}

}  // namespace atom::test
