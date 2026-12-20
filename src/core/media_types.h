// File classification and folder expansion.
#pragma once
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace atom {

enum class PathKind { Media, Subtitle, Folder, Other, Missing };

PathKind classify(const std::wstring& path);                // touches the disk only to tell folders and missing files
bool isSubtitleExtension(std::wstring_view extWithDot);     // case-insensitive
bool isMediaExtension(std::wstring_view extWithDot);
std::span<const wchar_t* const> mediaExtensions();          // ".mp4", ... (used by the open dialog and the installer)
std::span<const wchar_t* const> subtitleExtensions();

// "file2" < "file10", case-insensitive, the same order Explorer shows.
bool naturalLess(std::wstring_view a, std::wstring_view b);

struct ExpandedPaths {
    std::vector<std::wstring> media;        // folders expanded recursively, each folder in natural order
    std::vector<std::wstring> subtitles;
};
// Files the user picked explicitly are kept as media even with an unknown extension;
// inside folders only known media extensions count. Hidden/system files and unreadable folders are skipped.
ExpandedPaths expandPaths(const std::vector<std::wstring>& paths);

std::wstring fileTitle(const std::wstring& path);           // name with extension

// The \\?\ form when a path is too long for plain Win32 calls, else the path unchanged.
std::wstring longPath(const std::wstring& path);

// Such a link can lead to another PC, and Windows would log in there with the user's account. So only those that the user
// has named are followed, not those that lie in a folder.
bool isSymbolicLink(const std::wstring& path);

}  // namespace atom
