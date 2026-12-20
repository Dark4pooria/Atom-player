#include "engine/update_store.h"

#include <algorithm>
#include <cstring>

#include "core/format.h"
#include "core/settings.h"

namespace atom::update {

namespace {

constexpr size_t kReadBytes = 1 << 20;

enum class Kind { File, Folder };

// Looks at the opened object itself, so a link put in its place is noticed.
bool isPlain(HANDLE handle, Kind kind) {
    FILE_ATTRIBUTE_TAG_INFO info{};
    return GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &info, sizeof info) &&
           (info.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == (kind == Kind::Folder ? FILE_ATTRIBUTE_DIRECTORY : 0u);
}

// Others may read the file meanwhile, but not write, rename or delete it.
Handle openToVerify(const std::wstring& path) {
    Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    return file && isPlain(file.get(), Kind::File) ? std::move(file) : Handle();
}

// Always a new file: one planted under this name, maybe a link to something else, is not written to.
Handle createNew(const std::wstring& path) {
    DeleteFileW(path.c_str());
    return Handle(CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
}

bool writeAll(HANDLE file, const void* data, size_t bytes) {
    DWORD written = 0;
    return WriteFile(file, data, static_cast<DWORD>(bytes), &written, nullptr) && written == bytes;
}

std::optional<std::string> readManifest(const std::wstring& path) {
    const Handle file = openToVerify(path);
    std::string text(kMaxManifestBytes + 1, '\0');
    DWORD read = 0;
    if (!file || !ReadFile(file.get(), text.data(), static_cast<DWORD>(text.size()), &read, nullptr)) return std::nullopt;
    text.resize(read);
    return text;
}

bool hasSizeAndHash(HANDLE file, const UpdateManifest& manifest, HANDLE cancel) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || static_cast<uint64_t>(size.QuadPart) != manifest.size) return false;
    std::vector<uint8_t> buffer(kReadBytes);
    Sha256 hash;
    for (uint64_t left = manifest.size; left;) {
        DWORD read = 0;
        if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) return false;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) || read == 0 || read > left) return false;
        hash.add(buffer.data(), read);
        left -= read;
    }
    Sha256Digest digest;
    return hash.finish(digest) && toHex(digest) == manifest.sha256;
}

bool setDeleteOnClose(HANDLE file, bool on) {
    FILE_DISPOSITION_INFO info{.DeleteFile = on};
    return SetFileInformationByHandle(file, FileDispositionInfo, &info, sizeof info);
}

bool renameTo(HANDLE file, const std::wstring& path) {
    std::vector<uint8_t> memory(sizeof(FILE_RENAME_INFO) + path.size() * sizeof(wchar_t));
    auto* const info = reinterpret_cast<FILE_RENAME_INFO*>(memory.data());
    info->ReplaceIfExists = TRUE;
    info->FileNameLength = static_cast<DWORD>(path.size() * sizeof(wchar_t));
    std::memcpy(info->FileName, path.data(), info->FileNameLength);
    return SetFileInformationByHandle(file, FileRenameInfo, info, static_cast<DWORD>(memory.size()));
}

}  // namespace

std::optional<Store> Store::open() {
    std::wstring folder = localDataFolder() + L"\\updates";
    CreateDirectoryW(folder.c_str(), nullptr);
    // Without delete sharing nobody can rename or remove the folder; giving a file in it a new name needs write sharing.
    Handle guard(CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!guard || !isPlain(guard.get(), Kind::Folder)) return std::nullopt;
    return Store(std::move(folder), std::move(guard));
}

std::wstring Store::path(std::string_view fileName) const { return folder_ + L"\\" + fromUtf8(fileName); }

std::vector<std::wstring> Store::fileNames() const {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW entry;
    const HANDLE search = FindFirstFileW((folder_ + L"\\AtomPlayer-*").c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE) return names;
    do names.emplace_back(entry.cFileName); while (FindNextFileW(search, &entry));
    FindClose(search);
    return names;
}

std::vector<Version> Store::versions() const {
    constexpr std::string_view kPrefix = "AtomPlayer-", kSuffix = ".update";
    std::vector<Version> found;
    for (const std::wstring& wide : fileNames()) {
        const std::string narrow = toUtf8(wide);
        std::string_view name = narrow;
        if (!name.ends_with(kSuffix)) continue;
        name.remove_prefix(kPrefix.size());
        name.remove_suffix(kSuffix.size());
        if (const auto version = parseVersion(name)) found.push_back(*version);
    }
    std::sort(found.begin(), found.end(), std::greater<>());
    return found;
}

std::optional<GenuineSetup> Store::openGenuine(Version version, std::span<const PublicKey> keys, HANDLE cancel) const {
    GenuineSetup setup{.path = path(setupFileName(version))};
    setup.file = openToVerify(setup.path);
    auto text = readManifest(path(manifestFileName(version)));
    if (!setup.file || !text) return std::nullopt;
    auto manifest = verifyManifest(*text, keys);
    if (!manifest || manifest->version != version || version <= appVersion() || !hasSizeAndHash(setup.file.get(), *manifest, cancel))
        return std::nullopt;
    setup.manifest = std::move(*manifest);
    setup.manifestText = std::move(*text);
    return setup;
}

void Store::removeAllBut(std::optional<Version> keep) const {
    for (const std::wstring& name : fileNames()) {
        const bool ours = name.ends_with(L".exe") || name.ends_with(L".update") || name.ends_with(L".part");
        const bool kept = keep && (name == fromUtf8(setupFileName(*keep)) || name == fromUtf8(manifestFileName(*keep)));
        if (ours && !kept) DeleteFileW((folder_ + L"\\" + name).c_str());
    }
}

PartFile::PartFile(const Store& store, const UpdateManifest& manifest)
    : store_(store), manifest_(manifest), file_(createNew(store.path(manifest.file + ".part"))) {
    if (!file_) return;
    FILE_ALLOCATION_INFO space{};                // a full disk shows now and not after half the download
    space.AllocationSize.QuadPart = static_cast<LONGLONG>(manifest.size);
    const bool deletedOnClose = setDeleteOnClose(file_.get(), true);
    if (!deletedOnClose || !SetFileInformationByHandle(file_.get(), FileAllocationInfo, &space, sizeof space)) file_ = Handle();
}

bool PartFile::add(const uint8_t* data, size_t bytes) {
    hash_.add(data, bytes);
    written_ += bytes;
    return writeAll(file_.get(), data, bytes);
}

bool PartFile::isGenuine() {
    Sha256Digest digest;
    return hash_.finish(digest) && written_ == manifest_.size && toHex(digest) == manifest_.sha256;
}

bool PartFile::keep(const std::string& manifestText) {
    const Handle manifest = createNew(store_.path(manifestFileName(manifest_.version)));
    if (!manifest || !writeAll(manifest.get(), manifestText.data(), manifestText.size()) || !setDeleteOnClose(file_.get(), false)) return false;
    if (renameTo(file_.get(), store_.path(manifest_.file))) return true;
    setDeleteOnClose(file_.get(), true);
    return false;
}

}  // namespace atom::update
