// The Windows folders in the sidebar.
#pragma once
#include <string>

namespace atom {
enum class UserFolder { Videos, Music, Downloads };
std::wstring userFolderPath(UserFolder);              // empty when Windows does not know it
void setUserFoldersRoot(const std::wstring& folder);  // previews and tests: <folder>\Videos, \Music, \Downloads instead
}  // namespace atom
