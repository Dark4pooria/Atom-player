#pragma once
#include <string>
#include <string_view>

namespace atom {
// 96.4 -> "01:36", 3723 -> "1:02:03", unknown (<0, nan) -> "--:--". Rounds down.
std::wstring formatTime(double seconds);
std::wstring formatRemaining(double position, double duration);   // "-02:18" with U+2212, "--:--" if unknown
std::string toUtf8(std::wstring_view);
std::wstring fromUtf8(std::string_view);                          // invalid bytes become U+FFFD
// Names from files as they may be shown: in one line, without the invisible characters that put letters into another order.
std::wstring displayName(std::wstring);
}  // namespace atom
