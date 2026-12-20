// Downloaded setups in %LOCALAPPDATA%\Atom Player\updates. Nothing in that folder is trusted: a setup counts only
// while it is held open here and has just passed signature, version, size and hash.
#pragma once
#include <windows.h>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "core/sha256.h"
#include "core/update_manifest.h"

namespace atom::update {

class Handle {                                   // closes itself
public:
    Handle() = default;
    explicit Handle(HANDLE h) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    Handle(Handle&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    Handle& operator=(Handle&& o) noexcept { std::swap(h_, o.h_); return *this; }
    ~Handle() { if (h_) CloseHandle(h_); }
    explicit operator bool() const { return h_ != nullptr; }
    HANDLE get() const { return h_; }
private:
    HANDLE h_ = nullptr;
};

struct GenuineSetup {
    UpdateManifest manifest;
    std::string manifestText;
    std::wstring path;
    Handle file;                                 // nobody can write, rename or delete the setup while this is open
};

class Store {
public:
    // nullopt: the folder is a junction or link, or cannot be made. It cannot be swapped while the Store exists.
    static std::optional<Store> open();

    std::vector<Version> versions() const;       // versions that have a manifest here, newest first
    std::optional<GenuineSetup> openGenuine(Version version, std::span<const PublicKey> keys, HANDLE cancel) const;
    void removeAllBut(std::optional<Version> keep) const;    // files in use stay until the next time
    std::wstring path(std::string_view fileName) const;

private:
    Store(std::wstring folder, Handle guard) : folder_(std::move(folder)), guard_(std::move(guard)) {}
    std::vector<std::wstring> fileNames() const;

    std::wstring folder_;
    Handle guard_;
};

// The setup while it downloads. Windows deletes the file when this object or the whole process ends, unless it was kept.
class PartFile {
public:
    PartFile(const Store& store, const UpdateManifest& manifest);
    explicit operator bool() const { return static_cast<bool>(file_); }
    bool add(const uint8_t* data, size_t bytes);             // false: the disk is full or fails
    bool isGenuine();                                        // call once, after the last add()
    bool keep(const std::string& manifestText);              // gives it its final name, with the manifest beside it
private:
    const Store& store_;
    const UpdateManifest& manifest_;
    Handle file_;
    Sha256 hash_;
    uint64_t written_ = 0;
};

}  // namespace atom::update
