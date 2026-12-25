// A standard window without its title bar. Windows still does snapping, shadow, rounded corners, resizing at the edges and
// animations; only the strip at the top belongs to us. Also covers the whole monitor and comes back to the same place.
#pragma once
#include <windows.h>
#include <optional>
#include "core/settings.h"

namespace atom {

struct DipSize { int w, h; };

class WindowFrame {
public:
    static constexpr DWORD kStyle = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    static constexpr DipSize kDefault{960, 620}, kSmallest{480, 320};      // of the visible window

    static RECT startBounds(const Settings&);                              // always on a monitor that is there
    void attach(HWND);
    // WM_NCCALCSIZE, WM_NCHITTEST (nothing: inside the window), WM_NCACTIVATE, WM_GETMINMAXINFO
    std::optional<LRESULT> handle(UINT, WPARAM, LPARAM);
    void moved();                                                          // after WM_SIZE and WM_MOVE: remembers the place
    void store(Settings&) const;

    bool fullscreen() const { return fullscreen_; }
    void setFullscreen(bool);
    void coverMonitor() const;                                             // again, after the screen has changed

    void systemMenu(POINT screen) const;                                   // Restore, Move, Size, ... in our own look
private:
    void showEdge(bool) const;
    void shrinkToClient(RECT& window) const;
    RECT placeAfterFullscreen() const;
    std::optional<LRESULT> hitTest(WPARAM, LPARAM) const;
    UINT dpi() const { return GetDpiForWindow(hwnd_); }
    HWND hwnd_ = nullptr;
    RECT normal_{};                                                        // neither maximised nor full screen
    RECT before_{}, workBefore_{};                                         // full screen: the window and its work area
    bool fullscreen_ = false;
};

}  // namespace atom
