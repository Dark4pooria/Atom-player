// Installer payload: a file table plus LZMS-compressed chunks (Windows Compression API), each file with a SHA-256.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace atom::setup {
struct PayloadFile { std::wstring relativePath; uint64_t size = 0; };
bool writePayload(const std::wstring& sourceFolder, const std::wstring& outFile, std::string& error);   // used by packer.exe
std::vector<PayloadFile> listPayload(std::span<const uint8_t> payload);                                  // empty = not a payload
// Paths are validated: relative, no "..", no drive. Writes to <name>.new first, then replaces. progress(0..1) may return false to cancel.
bool extractPayload(std::span<const uint8_t> payload, const std::wstring& target,
                    const std::function<bool(double, const std::wstring& file)>& progress, std::wstring& error);
}  // namespace atom::setup
