// --log=<file>. One line per event: "<ms since process start> <tag> key=value ...". Free when off. Any thread.
#pragma once
#include <string>
#include <string_view>

namespace atom::log {
void open(const std::wstring& file);
bool enabled();
void write(std::string_view tag, std::string_view fields = {});   // fields already formatted, e.g. "delta=10 target=42.500"
double nowMs();                                                   // ms since process start, also the app's clock for SeekController
}  // namespace atom::log
