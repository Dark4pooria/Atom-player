// Decides which paths the engine may open: files on this PC and on shared folders, nothing else.
#pragma once
#include <optional>
#include <string>

namespace atom {
// Full path in a form that the engine can only read as a file name, never as an option, a URL, stdin or "~".
// nullopt: URLs, device paths, pipes (also over the network) and web folders ("\\server@80\...").
std::optional<std::wstring> localMediaPath(const std::wstring& path);
}  // namespace atom
