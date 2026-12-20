#include "app/video_host.h"

namespace atom {

bool VideoHost::create(HWND parent) {
    static const ATOM atom = [] {
        WNDCLASSEXW wc{sizeof wc};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = L"AtomPlayer.Video";
        return RegisterClassExW(&wc);
    }();
    hwnd_ = CreateWindowExW(0, MAKEINTATOM(atom), L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 1, 1, parent, nullptr, GetModuleHandleW(nullptr), this);
    return hwnd_ != nullptr;
}

void VideoHost::place(std::optional<RECT> client) {
    if (client.has_value() == place_.has_value() && (!client || EqualRect(&*client, &*place_))) return;
    place_ = client;
    if (!client) {
        ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    SetWindowPos(hwnd_, HWND_TOP, client->left, client->top, client->right - client->left, client->bottom - client->top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// The engine would notice by itself, but later than our own pixels change. It answers on its own thread, so nobody waits.
void VideoHost::fitChildren() const {
    RECT r;
    GetClientRect(hwnd_, &r);
    for (HWND child = GetWindow(hwnd_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        SetWindowPos(child, nullptr, 0, 0, r.right, r.bottom, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

LRESULT CALLBACK VideoHost::proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) {
        auto* created = static_cast<VideoHost*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        created->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
    }
    auto* self = reinterpret_cast<VideoHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) if (const auto result = self->handle(msg, w, l)) return *result;
    return DefWindowProcW(hwnd, msg, w, l);                 // also passes the wheel on to the main window
}

std::optional<LRESULT> VideoHost::handle(UINT msg, WPARAM, LPARAM l) {
    POINT at{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
    switch (msg) {
    case WM_SIZE:
        fitChildren();
        break;
    case WM_SETCURSOR:
        SetCursor(cursor());
        return TRUE;
    case WM_MOUSEMOVE:
        ClientToScreen(hwnd_, &at);
        onMove(at);
        return 0;
    case WM_LBUTTONUP:
        onClick();
        return 0;
    case WM_LBUTTONDBLCLK:
        onDoubleClick();
        return 0;
    case WM_RBUTTONUP:
        ClientToScreen(hwnd_, &at);
        onMenu(at);
        return 0;
    case WM_NCDESTROY:
        hwnd_ = nullptr;
        break;
    }
    return std::nullopt;
}

}  // namespace atom
