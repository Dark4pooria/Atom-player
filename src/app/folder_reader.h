// Reads one folder on a worker thread: names and sizes only, no file is opened. The answer arrives on the UI thread.
#pragma once
#include <windows.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace atom {

struct FolderEntry {
    enum class Kind : uint8_t { Folder, Video, Sound } kind = Kind::Video;
    std::wstring name;
    uint64_t size = 0;
    bool operator==(const FolderEntry&) const = default;
};

struct FolderListing {
    std::wstring path;
    std::vector<FolderEntry> entries;   // folders first, then media files, both in natural order
    std::wstring problem;               // plain words when the folder cannot be read
};

// Whether Windows takes files with this extension for sound. Ask once for each: it is slow.
bool isSound(const std::wstring& extension);

class FolderReader {
public:
    explicit FolderReader(std::function<void(FolderListing)> onRead);
    ~FolderReader();
    // `trail`: the folders from the section down to the wanted one. Links that lead back to one of them are left out, so
    // that nobody can walk in circles, and so is every symbolic link. A running read is dropped.
    void read(std::vector<std::wstring> trail);
    void cancel();
private:
    struct Job;
    static LRESULT CALLBACK onMessage(HWND, UINT, WPARAM, LPARAM);
    static void run(const std::shared_ptr<Job>&);
    std::function<void(FolderListing)> onRead_;
    HWND inbox_ = nullptr;              // message-only window: posted messages also arrive while a menu is open
    std::shared_ptr<Job> job_;
    std::thread worker_;
};

}  // namespace atom
