// The black child window the engine draws into. It lies above our own pixels; mouse input over the picture arrives here,
// because the engine's window inside it is disabled.
#pragma once
#include <windows.h>
#include <functional>
#include <optional>

namespace atom {

class VideoHost {
public:
    std::function<void(POINT screen)> onMove;
    std::function<void()> onClick, onDoubleClick;
    std::function<void(POINT screen)> onMenu;               // right button
    std::function<HCURSOR()> cursor;                        // null: no pointer

    VideoHost() = default;
    VideoHost(const VideoHost&) = delete;
    VideoHost& operator=(const VideoHost&) = delete;
    bool create(HWND parent);                               // hidden
    HWND hwnd() const { return hwnd_; }
    void place(std::optional<RECT> client);                 // px in the parent; nothing: hidden
private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    std::optional<LRESULT> handle(UINT, WPARAM, LPARAM);
    void fitChildren() const;
    HWND hwnd_ = nullptr;
    std::optional<RECT> place_;
};

}  // namespace atom
