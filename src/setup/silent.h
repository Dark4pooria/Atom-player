// Installing and removing without a window, for the player's updates and for scripts. Both return the exit code of the program.
#pragma once
#include <cstdint>
#include <span>
#include "setup/command_line.h"

namespace atom::setup {
int installSilently(const CommandLine&, std::span<const uint8_t> payload);
int removeSilently(const std::wstring& folder);
}  // namespace atom::setup
