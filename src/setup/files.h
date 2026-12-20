// Changing files in the install folder so that nothing is done through a link and everything can be undone until commit().
#pragma once
#include <windows.h>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace atom::setup {

class Handle {                                   // closes itself
public:
    explicit Handle(HANDLE h = nullptr) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    Handle(Handle&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    Handle& operator=(Handle&& o) noexcept { std::swap(h_, o.h_); return *this; }
    ~Handle() { if (h_) CloseHandle(h_); }
    explicit operator bool() const { return h_ != nullptr; }
    HANDLE get() const { return h_; }
private:
    HANDLE h_;
};

// Names one file below a folder: backslashes only, no "..", drive, stream, wildcard, device name or trailing dot.
bool isSafeRelativePath(std::wstring_view path);

std::wstring joinPath(const std::wstring& folder, std::wstring_view name);
std::wstring parentFolder(const std::wstring& path);           // "" for a root or a single name
std::wstring lastName(const std::wstring& path);
std::wstring randomName();                                     // nobody can guess it and put something there first
bool samePath(std::wstring_view a, std::wstring_view b);       // case-insensitive
bool fileExists(const std::wstring& path);
bool folderExists(const std::wstring& path);
std::optional<std::vector<uint8_t>> readFile(const std::wstring& path);        // up to 2 GB
bool writeFile(const std::wstring& path, const void* data, size_t size);       // flushed to the disk
std::wstring systemMessage(DWORD error);                       // one sentence, for the user

// Deletes the file. One that is still running cannot be deleted: it goes to the temp folder instead.
bool discardFile(const std::wstring& path);

// A folder held open: nobody can rename or replace it meanwhile. Windows looks up the names below it from this handle and
// refuses any that pass through a junction or symbolic link, so swapping one in never leads a change elsewhere.
// Functions that return a DWORD return a Windows error code, 0 = done.
class Folder {
public:
    Folder() = default;
    explicit Folder(const std::wstring& path);                 // the folder itself may be reached through links
    explicit operator bool() const { return static_cast<bool>(folder_); }
    HANDLE handle() const { return folder_.get(); }                            // for reading its properties
    DWORD reopen(Handle& out, ACCESS_MASK access) const;                       // the same folder, whatever its path leads to now

    bool isAt(const std::wstring& path) const;                 // the path still leads here
    bool isEmpty() const;
    bool has(const std::wstring& file) const;
    std::optional<std::vector<uint8_t>> read(const std::wstring& file, uint64_t limit) const;
    DWORD createFile(const std::wstring& file, Handle& out) const;             // a new one that only this handle can change or rename
    DWORD createFolder(const std::wstring& name, bool& created) const;         // or finds it; ERROR_INVALID_OWNER: somebody else's
    DWORD rename(const std::wstring& file, const std::wstring& newName) const; // stays in its folder, replaces a file there
    bool discard(const std::wstring& file) const;                              // like discardFile(); a missing one is fine
    void removeIfEmpty(const std::wstring& name) const;
    void removeTree(const std::wstring& name) const;                           // a link in there goes, what it leads to stays

private:
    DWORD open(Handle& out, const std::wstring& name, ACCESS_MASK access, ULONG share, ULONG disposition, ULONG options) const;
    Handle folder_;
};

class FileTransaction {
public:
    // Folders it has to create are closed to other accounts if asked.
    explicit FileTransaction(std::wstring folder, bool privately = false) : path_(std::move(folder)), folder_(path_), privately_(privately) {}
    ~FileTransaction() { if (!committed_) rollback(); }
    FileTransaction(const FileTransaction&) = delete;
    FileTransaction& operator=(const FileTransaction&) = delete;

    bool open(std::wstring& error);                                            // creates the folder if needed; stage() does it too
    const Folder& folder() const { return folder_; }
    // Opens <file>.new for writing and creates the folders above it. Nothing replaces anything before placeStaged().
    // The file stays open and locked until then, so what was checked is what gets placed. Null: see error.
    HANDLE stage(const std::wstring& relative, std::wstring& error);
    // The file named last goes after all others, so a run that is cut off before it leaves the old one there.
    bool placeStaged(std::wstring& error, const std::wstring& last = {});
    bool retire(const std::wstring& relative, std::wstring& error);            // takes a file away; a missing one is fine
    void commit();

private:
    enum class Kind { Folder, Staged, Placed, Replaced, Retired };
    struct Change { Kind kind; std::wstring path; Handle staged; };
    bool createAbove(const std::wstring& path, std::wstring& error);
    bool createBelow(const std::wstring& relative, std::wstring& error);
    void rollback();

    std::wstring path_;
    Folder folder_;
    bool privately_;
    std::vector<std::wstring> created_;          // the folder itself and the ones above it
    std::vector<Change> changes_;                // below the folder
    bool committed_ = false;
};

// Finishes or undoes what an interrupted run left next to these files.
void recoverLeftovers(const Folder& folder, const std::vector<std::wstring>& relativePaths);

// Remembers small files before they change and puts them back unless keep() is called.
class FileUndo {
public:
    FileUndo() = default;
    ~FileUndo();
    FileUndo(const FileUndo&) = delete;
    FileUndo& operator=(const FileUndo&) = delete;
    void remember(const std::wstring& path) { files_.emplace_back(path, readFile(path)); }
    void keep() { files_.clear(); }
private:
    std::vector<std::pair<std::wstring, std::optional<std::vector<uint8_t>>>> files_;
};

}  // namespace atom::setup
