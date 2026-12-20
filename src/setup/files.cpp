#include "setup/files.h"
#include <bcrypt.h>
#include <winternl.h>
#include <algorithm>
#include <array>
#include <cstring>
#include "setup/protection.h"

// Not in the SDK headers. Unlike the Win32 function it can rename a file inside its own folder without naming the folder.
extern "C" NTSTATUS NTAPI NtSetInformationFile(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, FILE_INFORMATION_CLASS);

namespace atom::setup {
namespace {

constexpr wchar_t kNewSuffix[] = L".new", kOldSuffix[] = L".atom-old";
constexpr size_t kMaxRelativeLength = 160;
constexpr uint64_t kMaxFileBytes = 2ull << 30;
constexpr ULONG kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr auto kRenameInformation = static_cast<FILE_INFORMATION_CLASS>(10);

bool isDeviceName(std::wstring_view part) {
    std::wstring_view stem = part.substr(0, part.find(L'.'));
    while (stem.ends_with(L' ')) stem.remove_suffix(1);        // "NUL .txt" is a device too
    static constexpr std::array<std::wstring_view, 6> names{L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"};
    if (std::any_of(names.begin(), names.end(), [&](std::wstring_view n) { return samePath(stem, n); })) return true;
    return stem.size() == 4 && (samePath(stem.substr(0, 3), L"COM") || samePath(stem.substr(0, 3), L"LPT"));
}

// A virus scanner often holds a fresh file for a moment, so a refused change gets a few more chances.
template <class Change> DWORD patiently(Change change) {
    for (int attempt = 0;; ++attempt) {
        const DWORD error = change();
        if ((error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED) || attempt == 20) return error;
        Sleep(50);
    }
}

std::vector<BYTE> renameInfo(const std::wstring& name, bool replace) {
    const size_t bytes = name.size() * sizeof(wchar_t);
    std::vector<BYTE> buffer(sizeof(FILE_RENAME_INFO) + bytes);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->ReplaceIfExists = replace;
    info->FileNameLength = static_cast<DWORD>(bytes);
    std::memcpy(info->FileName, name.data(), bytes);
    return buffer;
}

DWORD renameOpened(HANDLE file, const std::wstring& newName) {
    std::vector<BYTE> info = renameInfo(newName, true);
    IO_STATUS_BLOCK status;
    const NTSTATUS result = NtSetInformationFile(file, &status, info.data(), static_cast<ULONG>(info.size()), kRenameInformation);
    return result >= 0 ? ERROR_SUCCESS : RtlNtStatusToDosError(result);
}

bool deleteOpened(HANDLE file) {                               // a folder only when it is empty
    FILE_DISPOSITION_INFO_EX now{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
    if (SetFileInformationByHandle(file, FileDispositionInfoEx, &now, sizeof now)) return true;
    FILE_BASIC_INFO plain{};                                   // exFAT and FAT32 only know the old way
    plain.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    SetFileInformationByHandle(file, FileBasicInfo, &plain, sizeof plain);
    FILE_DISPOSITION_INFO whenClosed{TRUE};
    return SetFileInformationByHandle(file, FileDispositionInfo, &whenClosed, sizeof whenClosed);
}

bool moveToTemp(HANDLE file) {                                 // works on one drive only
    wchar_t temp[MAX_PATH + 1];
    if (!GetTempPathW(ARRAYSIZE(temp), temp)) return false;
    std::vector<BYTE> info = renameInfo(joinPath(temp, L"atom-" + randomName() + L".tmp"), false);
    return SetFileInformationByHandle(file, FileRenameInfo, info.data(), static_cast<DWORD>(info.size()));
}

std::vector<std::wstring> namesIn(HANDLE folder) {
    std::vector<std::wstring> names;
    alignas(FILE_FULL_DIR_INFO) BYTE buffer[16'384];
    while (GetFileInformationByHandleEx(folder, FileFullDirectoryInfo, buffer, sizeof buffer)) {
        for (const BYTE* at = buffer;;) {
            const auto* entry = reinterpret_cast<const FILE_FULL_DIR_INFO*>(at);
            std::wstring name(entry->FileName, entry->FileNameLength / sizeof(wchar_t));
            if (name != L"." && name != L"..") names.push_back(std::move(name));
            if (!entry->NextEntryOffset) break;
            at += entry->NextEntryOffset;
        }
    }
    return names;
}

std::optional<std::vector<uint8_t>> readOpened(HANDLE file, uint64_t limit) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || static_cast<uint64_t>(size.QuadPart) > limit) return std::nullopt;
    std::vector<uint8_t> bytes(static_cast<size_t>(size.QuadPart));
    for (size_t done = 0; done < bytes.size();) {
        DWORD read = 0;
        const DWORD want = static_cast<DWORD>(std::min<size_t>(bytes.size() - done, 64u << 20));
        if (!ReadFile(file, bytes.data() + done, want, &read, nullptr) || read == 0) return std::nullopt;
        done += read;
    }
    return bytes;
}

std::wstring cannotWrite(const std::wstring& path, DWORD error) {
    if (error == ERROR_REPARSE_POINT_ENCOUNTERED) return path + L" is a link to another folder. Delete this link and try again.";
    return L"Atom Player cannot write to " + path + L". " + systemMessage(error);
}

std::wstring cannotReplace(const std::wstring& path, DWORD error) {
    if (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED || error == ERROR_LOCK_VIOLATION)
        return path + L" is in use by another program. Close it and try again.";
    return cannotWrite(path, error);
}

std::wstring cannotCreate(const std::wstring& folder, DWORD error) {
    if (error == ERROR_REPARSE_POINT_ENCOUNTERED) return cannotWrite(folder, error);
    if (error == ERROR_INVALID_OWNER) return L"The folder " + folder + L" belongs to another user of this PC. Choose another folder.";
    return L"The folder " + folder + L" cannot be created. " + systemMessage(error);
}

}  // namespace

// --- Paths and single files ---

bool isSafeRelativePath(std::wstring_view path) {
    if (path.empty() || path.size() > kMaxRelativeLength) return false;
    if (path.find_first_of(L"/:*?\"<>|") != path.npos) return false;
    if (std::any_of(path.begin(), path.end(), [](wchar_t c) { return c < 32; })) return false;
    for (size_t start = 0; start <= path.size();) {
        const size_t end = std::min(path.find(L'\\', start), path.size());
        const std::wstring_view part = path.substr(start, end - start);
        if (part.empty() || part.back() == L'.' || part.back() == L' ' || isDeviceName(part)) return false;
        start = end + 1;
    }
    return true;
}

std::wstring joinPath(const std::wstring& folder, std::wstring_view name) {
    std::wstring path = folder;
    if (!path.empty() && path.back() != L'\\') path += L'\\';
    return path.append(name);
}

std::wstring parentFolder(const std::wstring& path) {
    const size_t slash = path.find_last_of(L'\\');
    if (slash == path.npos || slash + 1 == path.size()) return {};
    const bool belowDrive = slash == 2 && path[1] == L':';
    return path.substr(0, belowDrive ? 3 : slash);             // keeps the backslash of "C:\"
}

std::wstring lastName(const std::wstring& path) { return path.substr(path.find_last_of(L'\\') + 1); }

std::wstring randomName() {
    std::array<uint8_t, 16> bytes{};
    BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    std::wstring name;
    for (const uint8_t b : bytes) name.append({L"0123456789abcdef"[b >> 4], L"0123456789abcdef"[b & 15]});
    return name;
}

bool samePath(std::wstring_view a, std::wstring_view b) {
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

bool fileExists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool folderExists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::optional<std::vector<uint8_t>> readFile(const std::wstring& path) {
    const Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    return file ? readOpened(file.get(), kMaxFileBytes) : std::nullopt;
}

bool writeFile(const std::wstring& path, const void* data, size_t size) {
    const Handle file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    DWORD written = 0;
    return file && WriteFile(file.get(), data, static_cast<DWORD>(size), &written, nullptr) && written == size &&
           FlushFileBuffers(file.get());
}

std::wstring systemMessage(DWORD error) {
    wchar_t text[512];
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK,
                                        nullptr, error, 0, text, ARRAYSIZE(text), nullptr);
    std::wstring message(text, length);
    while (!message.empty() && message.back() == L' ') message.pop_back();
    return message.empty() ? L"Windows error " + std::to_wstring(error) + L"." : message;
}

bool discardFile(const std::wstring& path) {
    const Folder folder(parentFolder(path));
    return !folder || folder.discard(lastName(path));
}

// --- Folder ---

Folder::Folder(const std::wstring& path)
    : folder_(CreateFileW(path.c_str(), FILE_LIST_DIRECTORY | FILE_TRAVERSE | READ_CONTROL | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr)) {
    FILE_STANDARD_INFO info{};
    if (folder_ && !(GetFileInformationByHandleEx(folder_.get(), FileStandardInfo, &info, sizeof info) && info.Directory)) folder_ = Handle();
}

DWORD Folder::open(Handle& out, const std::wstring& name, ACCESS_MASK access, ULONG share, ULONG disposition, ULONG options) const {
    if (!folder_) return ERROR_PATH_NOT_FOUND;
    UNICODE_STRING text;
    RtlInitUnicodeString(&text, name.c_str());
    OBJECT_ATTRIBUTES object;
    InitializeObjectAttributes(&object, &text, OBJ_CASE_INSENSITIVE | OBJ_DONT_REPARSE, folder_.get(), nullptr);
    IO_STATUS_BLOCK status;
    HANDLE opened = nullptr;
    const NTSTATUS result = NtCreateFile(&opened, access | SYNCHRONIZE, &object, &status, nullptr, FILE_ATTRIBUTE_NORMAL, share, disposition,
                                         options | FILE_SYNCHRONOUS_IO_NONALERT, nullptr, 0);
    out = Handle(opened);
    return result >= 0 ? ERROR_SUCCESS : RtlNtStatusToDosError(result);
}

DWORD Folder::reopen(Handle& out, ACCESS_MASK access) const {
    return open(out, L"", access, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_DIRECTORY_FILE);
}

bool Folder::isAt(const std::wstring& path) const {
    const Folder other(path);
    BY_HANDLE_FILE_INFORMATION a{}, b{};
    return folder_ && other && GetFileInformationByHandle(folder_.get(), &a) && GetFileInformationByHandle(other.handle(), &b) &&
           a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}

bool Folder::isEmpty() const { return folder_ && namesIn(folder_.get()).empty(); }

bool Folder::has(const std::wstring& file) const {
    Handle found;
    return !open(found, file, FILE_READ_ATTRIBUTES, kShareAll, FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
}

std::optional<std::vector<uint8_t>> Folder::read(const std::wstring& file, uint64_t limit) const {
    Handle opened;
    if (open(opened, file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_OPEN, FILE_NON_DIRECTORY_FILE)) return std::nullopt;
    return readOpened(opened.get(), limit);
}

DWORD Folder::createFile(const std::wstring& file, Handle& out) const {
    return open(out, file, GENERIC_WRITE | DELETE, 0, FILE_CREATE, FILE_NON_DIRECTORY_FILE);
}

DWORD Folder::createFolder(const std::wstring& name, bool& created) const {
    Handle folder;
    created = !open(folder, name, FILE_READ_ATTRIBUTES, kShareAll, FILE_CREATE, FILE_DIRECTORY_FILE);
    if (created) return ERROR_SUCCESS;
    const DWORD error = open(folder, name, READ_CONTROL | FILE_READ_ATTRIBUTES, kShareAll, FILE_OPEN, FILE_DIRECTORY_FILE);
    return error ? error : ownedByOthers(folder.get()) ? ERROR_INVALID_OWNER : ERROR_SUCCESS;
}

DWORD Folder::rename(const std::wstring& file, const std::wstring& newName) const {
    return patiently([&] {
        Handle opened;
        const DWORD error = open(opened, file, DELETE, kShareAll, FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT | FILE_WRITE_THROUGH);
        return error ? error : renameOpened(opened.get(), newName);
    });
}

bool Folder::discard(const std::wstring& file) const {
    Handle opened;
    switch (open(opened, file, DELETE | FILE_WRITE_ATTRIBUTES, kShareAll, FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT)) {
        case ERROR_SUCCESS: return deleteOpened(opened.get()) || moveToTemp(opened.get());
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_REPARSE_POINT_ENCOUNTERED: return true;
        default: return false;
    }
}

void Folder::removeIfEmpty(const std::wstring& name) const {
    Handle folder;
    if (!open(folder, name, DELETE, kShareAll, FILE_OPEN, FILE_DIRECTORY_FILE)) deleteOpened(folder.get());
}

void Folder::removeTree(const std::wstring& name) const {
    Handle opened;
    if (!open(opened, name, DELETE | FILE_LIST_DIRECTORY, kShareAll, FILE_OPEN, FILE_DIRECTORY_FILE)) {
        for (const std::wstring& child : namesIn(opened.get())) removeTree(joinPath(name, child));
        deleteOpened(opened.get());
    } else if (!open(opened, name, DELETE, kShareAll, FILE_OPEN, FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT)) {
        deleteOpened(opened.get());                            // a link to a folder
    } else {
        discard(name);
    }
}

// --- FileTransaction ---

bool FileTransaction::createAbove(const std::wstring& path, std::wstring& error) {
    if (folderExists(path)) return true;
    const std::wstring parent = parentFolder(path);
    if (!parent.empty() && !createAbove(parent, error)) return false;
    if (const DWORD code = privately_ ? createPrivateFolder(path) : CreateDirectoryW(path.c_str(), nullptr) ? ERROR_SUCCESS : GetLastError()) {
        if (code == ERROR_ALREADY_EXISTS && folderExists(path)) return true;
        error = cannotCreate(path, code);
        return false;
    }
    created_.push_back(path);
    return true;
}

bool FileTransaction::createBelow(const std::wstring& relative, std::wstring& error) {
    if (relative.empty()) return true;
    if (!createBelow(parentFolder(relative), error)) return false;
    bool created = false;
    if (const DWORD code = folder_.createFolder(relative, created)) { error = cannotCreate(joinPath(path_, relative), code); return false; }
    if (created) changes_.push_back({Kind::Folder, relative, Handle()});
    return true;
}

bool FileTransaction::open(std::wstring& error) {
    if (folder_) return true;
    if (!createAbove(path_, error)) return false;
    folder_ = Folder(path_);
    if (!folder_) error = cannotWrite(path_, GetLastError());
    return static_cast<bool>(folder_);
}

HANDLE FileTransaction::stage(const std::wstring& relative, std::wstring& error) {
    if (!open(error) || !createBelow(parentFolder(relative), error)) return nullptr;
    folder_.discard(relative + kNewSuffix);
    Handle file;
    if (const DWORD code = folder_.createFile(relative + kNewSuffix, file)) { error = cannotWrite(joinPath(path_, relative), code); return nullptr; }
    changes_.push_back({Kind::Staged, relative, std::move(file)});
    return changes_.back().staged.get();
}

bool FileTransaction::placeStaged(std::wstring& error, const std::wstring& last) {
    std::stable_partition(changes_.begin(), changes_.end(), [&](const Change& change) { return !samePath(change.path, last); });
    for (Change& change : changes_) {
        if (change.kind != Kind::Staged) continue;
        const std::wstring name = lastName(change.path), old = change.path + kOldSuffix;
        const bool replaces = folder_.has(change.path);
        if (replaces) {
            if (const DWORD code = folder_.rename(change.path, name + kOldSuffix)) { error = cannotReplace(joinPath(path_, change.path), code); return false; }
        }
        if (const DWORD code = patiently([&] { return renameOpened(change.staged.get(), name); })) {
            if (replaces) folder_.rename(old, name);
            error = cannotWrite(joinPath(path_, change.path), code);
            return false;
        }
        change.staged = Handle();
        change.kind = replaces ? Kind::Replaced : Kind::Placed;
    }
    return true;
}

bool FileTransaction::retire(const std::wstring& relative, std::wstring& error) {
    if (!folder_.has(relative)) return true;
    if (const DWORD code = folder_.rename(relative, lastName(relative) + kOldSuffix)) { error = cannotReplace(joinPath(path_, relative), code); return false; }
    changes_.push_back({Kind::Retired, relative, Handle()});
    return true;
}

void FileTransaction::commit() {
    committed_ = true;
    for (const Change& change : changes_)
        if (change.kind == Kind::Replaced || change.kind == Kind::Retired) folder_.discard(change.path + kOldSuffix);
}

void FileTransaction::rollback() {
    for (auto change = changes_.rbegin(); change != changes_.rend(); ++change) {
        const std::wstring& path = change->path;
        switch (change->kind) {
            case Kind::Folder: folder_.removeIfEmpty(path); break;             // stays if something else is in it
            case Kind::Staged: deleteOpened(change->staged.get()); change->staged = Handle(); break;
            case Kind::Placed: folder_.discard(path); break;
            case Kind::Replaced: folder_.discard(path); [[fallthrough]];
            case Kind::Retired: folder_.rename(path + kOldSuffix, lastName(path)); break;
        }
    }
    folder_ = Folder();
    for (auto path = created_.rbegin(); path != created_.rend(); ++path) RemoveDirectoryW(path->c_str());
}

void recoverLeftovers(const Folder& folder, const std::vector<std::wstring>& relativePaths) {
    for (const std::wstring& path : relativePaths) {
        const std::wstring old = path + kOldSuffix;
        if (folder.has(old)) {
            if (folder.has(path)) folder.discard(old);
            else folder.rename(old, lastName(path));
        }
        folder.discard(path + kNewSuffix);
    }
}

FileUndo::~FileUndo() {
    for (const auto& [path, content] : files_) {
        discardFile(path);                                     // first, or a link put there would lead the content elsewhere
        if (content) writeFile(path, content->data(), content->size());
    }
}

}  // namespace atom::setup
