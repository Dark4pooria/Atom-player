// The child window for an engine that draws in a window of its own: the way out when it cannot draw into a swap chain. It lies below
// the main window's own pixels and is disabled, so all mouse input goes to the main window.
#pragma once
#include <windows.h>
#include <optional>

namespace atom {

class VideoHost {
public:
    VideoHost() = default;
    ~VideoHost();
    VideoHost(const VideoHost&) = delete;
    VideoHost& operator=(const VideoHost&) = delete;
    bool create(HWND parent);                               // hidden
    HWND hwnd() const { return hwnd_; }
    void place(std::optional<RECT> client);                 // px in the parent; nothing: hidden
private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    void fitChildren() const;
    HWND hwnd_ = nullptr;
    std::optional<RECT> place_;
};

}  // namespace atom
