#include "core/media_types.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <optional>
#include <set>

namespace atom {

namespace {

// What the engine's demuxers open. Both lists are lower case and sorted: lookups use a binary search.
constexpr const wchar_t* kMedia[] = {
    L".264",  L".265",  L".266",  L".3g2",   L".3ga",  L".3gp",  L".3gp2", L".3gpp",  L".669",  L".a52",   L".aa3",
    L".aac",  L".ac3",  L".adt",  L".adts",  L".aif",  L".aifc", L".aiff", L".amb",   L".amr",  L".amv",   L".ape",
    L".asf",  L".at3",  L".au",   L".avc",   L".avi",  L".awb",  L".bik",  L".bwf",   L".caf",  L".cavs",  L".dav",
    L".dff",  L".dif",  L".divx", L".drc",   L".dsf",  L".dts",  L".dtshd", L".dv",   L".dvr-ms", L".eac3", L".ec3",
    L".evo",  L".f4a",  L".f4b",  L".f4v",   L".flac", L".flc",  L".fli",  L".flv",   L".gsm",  L".gvi",   L".gxf",
    L".h261", L".h263", L".h264", L".h265",  L".h266", L".hevc", L".insv", L".ismv",  L".it",   L".ivf",   L".k3g",
    L".lrv",  L".m1v",  L".m2a",  L".m2p",   L".m2t",  L".m2ts", L".m2v",  L".m4a",   L".m4b",  L".m4r",   L".m4v",
    L".mj2",  L".mjpeg", L".mjpg", L".mk3d", L".mka",  L".mkv",  L".mlp",  L".mod",   L".mov",  L".mp1",   L".mp2",
    L".mp2v", L".mp3",  L".mp4",  L".mp4v",  L".mpa",  L".mpc",  L".mpe",  L".mpeg",  L".mpg",  L".mpga",  L".mptm",
    L".mpv",  L".mpv2", L".mqv",  L".mtm",   L".mts",  L".mtv",  L".mxf",  L".mxg",   L".nsv",  L".nut",   L".nuv",
    L".obu",  L".oga",  L".ogg",  L".ogm",   L".ogv",  L".ogx",  L".oma",  L".opus",  L".pva",  L".qcp",   L".qt",
    L".ra",   L".rec",  L".rka",  L".rm",    L".rmvb", L".roq",  L".rpl",  L".s3m",   L".shn",  L".smk",   L".snd",
    L".spx",  L".tak",  L".thd",  L".thp",   L".tod",  L".tp",   L".trp",  L".ts",    L".tta",  L".viv",   L".vob",
    L".voc",  L".vqf",  L".vro",  L".vvc",   L".w64",  L".wav",  L".wave", L".weba",  L".webm", L".wm",    L".wma",
    L".wmv",  L".wtv",  L".wv",   L".xm",    L".xwma", L".y4m",
};
constexpr const wchar_t* kSubtitles[] = {
    L".aqt", L".ass", L".idx",  L".jss", L".lrc", L".mks", L".mpl2", L".pgs", L".pjs", L".rt",  L".sami", L".sbv",
    L".scc", L".smi", L".srt",  L".ssa", L".stl", L".sub", L".sup",  L".txt", L".utf", L".utf8", L".vtt",
};
constexpr bool before(const wchar_t* a, const wchar_t* b) { return std::wstring_view(a) < std::wstring_view(b); }
static_assert(std::is_sorted(std::begin(kMedia), std::end(kMedia), before));
static_assert(std::is_sorted(std::begin(kSubtitles), std::end(kSubtitles), before));

bool contains(std::span<const wchar_t* const> list, std::wstring_view ext) {
    std::wstring lowered(ext);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return std::binary_search(list.begin(), list.end(), lowered.c_str(), before);
}

std::wstring_view nameOf(std::wstring_view path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == path.npos || slash + 1 == path.size() ? path : path.substr(slash + 1);
}

std::wstring_view extensionOf(std::wstring_view path) {
    const std::wstring_view name = nameOf(path);
    const size_t dot = name.rfind(L'.');
    return dot == name.npos ? std::wstring_view() : name.substr(dot);
}

bool isSymbolicLink(const WIN32_FIND_DATAW& found) {
    return (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && found.dwReserved0 == IO_REPARSE_TAG_SYMLINK;
}

class Expander {
public:
    explicit Expander(std::vector<std::wstring>& out) : out_(out) {}

    void addFolder(const std::wstring& folder, bool isLink, int depth) {
        if (depth > kMaxDepth) return;
        if (const auto id = identify(folder)) {
            if (!visited_.insert(*id).second) return;   // a link back to a folder already taken
        } else if (isLink) {
            return;
        }
        for (const Entry& entry : list(folder)) {
            std::wstring path = folder;
            if (path.back() != L'\\' && path.back() != L'/') path += L'\\';
            path += entry.name;
            if (entry.isFolder) addFolder(path, entry.isLink, depth + 1);
            else out_.push_back(std::move(path));
        }
    }

private:
    static constexpr int kMaxDepth = 64;
    using FolderId = std::array<uint64_t, 3>;   // volume, file id
    struct Entry { std::wstring name; bool isFolder = false, isLink = false; };

    static std::optional<FolderId> identify(const std::wstring& folder) {
        const HANDLE handle = CreateFileW(longPath(folder).c_str(), FILE_READ_ATTRIBUTES,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                          FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return std::nullopt;
        std::optional<FolderId> id;
        FILE_ID_INFO modern;
        BY_HANDLE_FILE_INFORMATION basic;
        if (GetFileInformationByHandleEx(handle, FileIdInfo, &modern, sizeof modern)) {
            id.emplace();
            (*id)[0] = modern.VolumeSerialNumber;
            static_assert(sizeof modern.FileId == 2 * sizeof(uint64_t));
            memcpy(id->data() + 1, &modern.FileId, sizeof modern.FileId);
        } else if (GetFileInformationByHandle(handle, &basic)) {   // FAT and some network drives
            id = FolderId{basic.dwVolumeSerialNumber, uint64_t{basic.nFileIndexHigh} << 32 | basic.nFileIndexLow, 0};
        }
        CloseHandle(handle);
        return id;
    }

    static std::vector<Entry> list(const std::wstring& folder) {
        std::vector<Entry> entries;
        WIN32_FIND_DATAW found;
        const HANDLE search = FindFirstFileExW(longPath(folder + L"\\*").c_str(), FindExInfoBasic, &found,
                                               FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (search == INVALID_HANDLE_VALUE) return entries;
        do {
            const std::wstring_view name = found.cFileName;
            if (name == L"." || name == L".." || (found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) || isSymbolicLink(found)) continue;
            const bool isFolder = found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            const bool isLink = (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(found.dwReserved0);
            // "._name" files are what macOS leaves next to the real ones on USB drives.
            if (isFolder || (isMediaExtension(extensionOf(name)) && !name.starts_with(L"._")))
                entries.push_back({std::wstring(name), isFolder, isLink});
        } while (FindNextFileW(search, &found));
        FindClose(search);
        std::stable_sort(entries.begin(), entries.end(),
                         [](const Entry& a, const Entry& b) { return StrCmpLogicalW(a.name.c_str(), b.name.c_str()) < 0; });
        return entries;
    }

    std::vector<std::wstring>& out_;
    std::set<FolderId> visited_;
};

}  // namespace

std::wstring longPath(const std::wstring& path) {
    constexpr size_t kSafeLength = 240;   // folders must stay below 248, files below 260
    if (path.size() < kSafeLength || path.starts_with(L"\\\\?\\") || path.starts_with(L"\\\\.\\")) return path;
    std::wstring full(GetFullPathNameW(path.c_str(), 0, nullptr, nullptr), L'\0');
    if (full.empty()) return path;
    full.resize(GetFullPathNameW(path.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));
    return full.starts_with(L"\\\\") ? L"\\\\?\\UNC" + full.substr(1) : L"\\\\?\\" + full;
}

bool isSymbolicLink(const std::wstring& path) {
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW(longPath(path).c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return false;
    FindClose(search);
    return isSymbolicLink(found);
}

PathKind classify(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(longPath(path).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return PathKind::Missing;
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) return PathKind::Folder;
    const std::wstring_view ext = extensionOf(path);
    if (isSubtitleExtension(ext)) return PathKind::Subtitle;
    return isMediaExtension(ext) ? PathKind::Media : PathKind::Other;
}

bool isSubtitleExtension(std::wstring_view extWithDot) { return contains(kSubtitles, extWithDot); }
bool isMediaExtension(std::wstring_view extWithDot) { return contains(kMedia, extWithDot); }
std::span<const wchar_t* const> mediaExtensions() { return kMedia; }
std::span<const wchar_t* const> subtitleExtensions() { return kSubtitles; }

bool naturalLess(std::wstring_view a, std::wstring_view b) {
    return StrCmpLogicalW(std::wstring(a).c_str(), std::wstring(b).c_str()) < 0;
}

ExpandedPaths expandPaths(const std::vector<std::wstring>& paths) {
    ExpandedPaths result;
    Expander expander(result.media);
    for (const std::wstring& path : paths) {
        if (path.empty()) continue;
        if (classify(path) == PathKind::Folder) expander.addFolder(path, false, 0);
        else if (isSubtitleExtension(extensionOf(path))) result.subtitles.push_back(path);
        else result.media.push_back(path);
    }
    return result;
}

std::wstring fileTitle(const std::wstring& path) { return std::wstring(nameOf(path)); }

}  // namespace atom
