#include "app/video_host.h"

namespace atom {

bool VideoHost::create(HWND parent) {
    static const ATOM atom = [] {
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = L"AtomPlayer.Video";
        return RegisterClassExW(&wc);
    }();
    hwnd_ = CreateWindowExW(0, MAKEINTATOM(atom), L"", WS_CHILD | WS_CLIPCHILDREN | WS_DISABLED, 0, 0, 1, 1, parent, nullptr, GetModuleHandleW(nullptr), this);
    return hwnd_ != nullptr;
}

// Its parent may outlive it, and would write into it at the end.
VideoHost::~VideoHost() { if (hwnd_) DestroyWindow(hwnd_); }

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
    if (self && msg == WM_SIZE) self->fitChildren();
    if (self && msg == WM_NCDESTROY) self->hwnd_ = nullptr;
    return DefWindowProcW(hwnd, msg, w, l);
}

}  // namespace atom
