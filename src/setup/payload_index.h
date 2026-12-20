// Inside of a payload, for payload.cpp and install_steps.cpp.
#pragma once
#include <array>
#include <optional>
#include "setup/files.h"
#include "setup/payload.h"

namespace atom::setup {

using Sha256 = std::array<uint8_t, 32>;

struct PayloadIndex {
    struct Entry { std::wstring path; uint64_t size = 0; Sha256 hash{}; };
    std::vector<Entry> files;                              // their contents follow each other in one stream
    uint64_t totalSize = 0;
    uint32_t chunkSize = 0;                                // unpacked; only the last chunk is shorter
    std::vector<std::span<const uint8_t>> chunks;
};
std::optional<PayloadIndex> readPayloadIndex(std::span<const uint8_t> payload);      // nullopt unless every field is sound

// Writes every file as <name>.new into the transaction and checks its hash. Nothing that was there before has changed
// when this returns; the caller places the files.
bool stagePayload(const PayloadIndex&, FileTransaction&, const std::function<bool(double, const std::wstring& file)>& progress,
                  std::wstring& error);

}  // namespace atom::setup
