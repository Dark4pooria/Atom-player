#include "core/format.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace atom {

namespace {
constexpr const wchar_t* kUnknown = L"--:--";
constexpr double kLongest = 1e9;   // seconds; anything longer is a broken time stamp
bool known(double seconds) { return seconds >= 0 && seconds < kLongest; }   // false for NaN too
}  // namespace

std::wstring formatTime(double seconds) {
    if (!known(seconds)) return kUnknown;
    const auto total = static_cast<long long>(seconds);
    const long long h = total / 3600, m = total / 60 % 60, s = total % 60;
    return h ? std::format(L"{}:{:02}:{:02}", h, m, s) : std::format(L"{:02}:{:02}", m, s);
}

std::wstring formatRemaining(double position, double duration) {
    if (!known(duration) || std::isnan(position)) return kUnknown;
    return L"\u2212" + formatTime(std::clamp(duration - position, 0.0, duration));
}

std::string toUtf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    std::string out(WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}

std::wstring fromUtf8(std::string_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    std::wstring out(MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), length, out.data(), static_cast<int>(out.size()));
    return out;
}

}  // namespace atom
