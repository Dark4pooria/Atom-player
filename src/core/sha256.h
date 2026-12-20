#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace atom {

using Sha256Digest = std::array<uint8_t, 32>;

class Sha256 {                                  // feed the data in pieces, then finish() once
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void add(const void* data, size_t bytes);
    bool finish(Sha256Digest& out);             // false if Windows could not compute it
private:
    void* hash_ = nullptr;
    bool ok_ = false;
};

std::string toHex(const Sha256Digest&);         // lowercase

}  // namespace atom
