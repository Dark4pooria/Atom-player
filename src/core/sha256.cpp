#include "core/sha256.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <limits>

namespace atom {

Sha256::Sha256() { ok_ = BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash_, nullptr, 0, nullptr, 0, 0) >= 0; }

Sha256::~Sha256() {
    if (hash_) BCryptDestroyHash(hash_);
}

void Sha256::add(const void* data, size_t bytes) {
    auto at = static_cast<const UCHAR*>(data);
    while (ok_ && bytes) {
        const auto part = static_cast<ULONG>(std::min<size_t>(bytes, std::numeric_limits<ULONG>::max()));
        ok_ = BCryptHashData(hash_, const_cast<PUCHAR>(at), part, 0) >= 0;
        at += part;
        bytes -= part;
    }
}

bool Sha256::finish(Sha256Digest& out) {
    ok_ = ok_ && BCryptFinishHash(hash_, out.data(), static_cast<ULONG>(out.size()), 0) >= 0;
    const bool done = ok_;
    ok_ = false;
    return done;
}

std::string toHex(const Sha256Digest& digest) {
    constexpr char kDigits[] = "0123456789abcdef";
    std::string text;
    text.reserve(digest.size() * 2);
    for (const uint8_t byte : digest) text.append(1, kDigits[byte >> 4]).append(1, kDigits[byte & 15]);
    return text;
}

}  // namespace atom
