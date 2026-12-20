// Keeps one bad file from taking all memory of the PC: Windows gives this program no more than a fixed amount.
#pragma once
#include <cstdint>

namespace atom {

uint64_t memoryCapFor(uint64_t installed);      // both in bytes

// Once, early. False: Windows refused, and the program runs without a cap.
// Programs that this one starts later are free of it: the setup of an update must not fail because of the player.
bool capMemory(uint64_t bytes);
void capMemory();                               // as much as suits this PC; writes "memory-cap mb=..." to the log, 0 = none

}  // namespace atom
