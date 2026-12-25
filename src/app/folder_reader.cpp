#include "app/folder_reader.h"

#include <shlwapi.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <optional>

#include "core/media_types.h"

namespace atom {
namespace {

constexpr UINT kDone = WM_APP;

struct FolderId {
    ULONGLONG volume = 0;
    FILE_ID_128 file{};
    bool operator==(const FolderId& o) const { return volume == o.volume && !memcmp(&file, &o.file, sizeof file); }
};

std::optional<FolderId> identify(const std::wstring& folder) {
    const HANDLE handle = CreateFileW(longPath(folder).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return std::nullopt;
    FILE_ID_INFO info{};
    const bool known = GetFileInformationByHandleEx(handle, FileIdInfo, &info, sizeof info);
    CloseHandle(handle);
    return known ? std::optional(FolderId{info.VolumeSerialNumber, info.FileId}) : std::nullopt;
}

bool leadsBack(const std::wstring& link, const std::vector<std::wstring>& trail) {
    const std::optional<FolderId> target = identify(link);
    return !target || std::ranges::any_of(trail, [&](const std::wstring& folder) { return identify(folder) == target; });
}

std::wstring describe(DWORD error) {
    switch (error) {
    case ERROR_ACCESS_DENIED: return L"You do not have permission to open it.";
    case ERROR_PATH_NOT_FOUND: case ERROR_DIRECTORY: return L"It was moved, renamed or deleted.";
    default: return L"Its drive or network place does not answer.";
    }
}

}  // namespace

bool isSound(const std::wstring& extension) {
    PERCEIVED type = PERCEIVED_TYPE_UNKNOWN;
    PERCEIVEDFLAG source = 0;
    return SUCCEEDED(AssocGetPerceivedType(extension.c_str(), &type, &source, nullptr)) && type == PERCEIVED_TYPE_AUDIO;
}

struct FolderReader::Job {
    std::vector<std::wstring> trail;
    HWND inbox = nullptr;
    std::atomic<bool> cancelled = false, done = false;
    FolderListing listing;
    std::map<std::wstring, bool> sounds;             // per extension: asking Windows for every file takes longer than reading

    void read();
    void take(const WIN32_FIND_DATAW&);
};

void FolderReader::Job::take(const WIN32_FIND_DATAW& found) {
    const std::wstring_view name = found.cFileName;
    if (name == L"." || name == L".." || (found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) return;
    // A symbolic link may lead to any computer, and just asking for its target signs the user in there.
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && found.dwReserved0 == IO_REPARSE_TAG_SYMLINK) return;
    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        const bool link = (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(found.dwReserved0);
        if (!link || !leadsBack(listing.path + L'\\' + found.cFileName, trail)) listing.entries.push_back({FolderEntry::Kind::Folder, std::wstring(name)});
        return;
    }
    const wchar_t* extension = PathFindExtensionW(found.cFileName);
    if (!isMediaExtension(extension) || name.starts_with(L"._")) return;   // "._name" is what macOS leaves on USB drives
    const auto [kind, isNew] = sounds.try_emplace(extension);
    if (isNew) kind->second = isSound(extension);
    listing.entries.push_back({kind->second ? FolderEntry::Kind::Sound : FolderEntry::Kind::Video, std::wstring(name),
                               uint64_t{found.nFileSizeHigh} << 32 | found.nFileSizeLow});
}

void FolderReader::Job::read() {
    listing.path = trail.back();
    while (listing.path.ends_with(L'\\')) listing.path.pop_back();
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileExW(longPath(listing.path + L"\\*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
                                           FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE) {
        if (const DWORD error = GetLastError(); error != ERROR_FILE_NOT_FOUND) listing.problem = describe(error);   // an empty drive has no "."
        return;
    }
    do take(found); while (!cancelled && FindNextFileW(search, &found));
    FindClose(search);
    if (cancelled) return;
    std::ranges::sort(listing.entries, [](const FolderEntry& a, const FolderEntry& b) {
        const bool folder = a.kind == FolderEntry::Kind::Folder;
        return folder != (b.kind == FolderEntry::Kind::Folder) ? folder : StrCmpLogicalW(a.name.c_str(), b.name.c_str()) < 0;
    });
}

void FolderReader::run(const std::shared_ptr<Job>& job) {
    job->read();
    job->done = true;
    if (!job->cancelled) PostMessageW(job->inbox, kDone, 0, 0);
}

LRESULT CALLBACK FolderReader::onMessage(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<FolderReader*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg != kDone || !self || !self->job_ || !self->job_->done) return DefWindowProcW(hwnd, msg, w, l);   // not done: from a dropped read
    const std::shared_ptr<Job> job = std::exchange(self->job_, nullptr);
    self->worker_.join();
    self->onRead_(std::move(job->listing));
    return 0;
}

FolderReader::FolderReader(std::function<void(FolderListing)> onRead) : onRead_(std::move(onRead)) {
    const wchar_t name[] = L"AtomPlayer.FolderReader";
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = &FolderReader::onMessage;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = name;
    RegisterClassExW(&wc);                           // fails harmlessly the second time
    inbox_ = CreateWindowExW(0, name, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    SetWindowLongPtrW(inbox_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

FolderReader::~FolderReader() {
    cancel();
    DestroyWindow(inbox_);
}

void FolderReader::read(std::vector<std::wstring> trail) {
    cancel();
    job_ = std::make_shared<Job>();
    job_->trail = std::move(trail);
    job_->inbox = inbox_;
    worker_ = std::thread([job = job_] { run(job); });
}

void FolderReader::cancel() {
    if (!job_) return;
    job_->cancelled = true;
    job_.reset();
    CancelSynchronousIo(worker_.native_handle());    // a dead network place may hold it for a minute
    worker_.detach();                                // it only touches its own job
}

}  // namespace atom
