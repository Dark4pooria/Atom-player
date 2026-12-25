#include "core/test_switches.h"

#include <windows.h>

#include <algorithm>
#include <iterator>

namespace atom {

namespace {

constexpr std::string_view kWords[] = {"bare", "solid", "engine-window"};
constexpr DWORD kLongest = 64;

}  // namespace

bool testSwitch(std::string_view word) {
    if (std::ranges::find(kWords, word) == std::end(kWords)) return false;
    char value[kLongest];
    const DWORD length = GetEnvironmentVariableA("ATOM_TEST", value, kLongest);
    if (length >= kLongest) return false;
    for (std::string_view rest(value, length); !rest.empty();) {
        const size_t end = std::min(rest.find(','), rest.size());
        if (rest.substr(0, end) == word) return true;
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return false;
}

}  // namespace atom
