// The pixels of one window: a flip-model swap chain shown by DirectComposition, behind the window's children.
#pragma once
#include "ui/internal.h"

namespace ui {

class Surface {
public:
    void attach(HWND hwnd, bool transparent) { hwnd_ = hwnd; transparent_ = transparent; }
    // Repaints `dirty` (px) and shows it. `roomy` over-allocates, so that live resizing rarely reallocates.
    HRESULT draw(SIZE client, bool roomy, float scale, RECT dirty, UINT vsyncs, const std::function<void(Painter&, Rect area)>& paint);
    bool exactFor(SIZE client) const { return size_.cx == client.cx && size_.cy == client.cy; }
    void fade(float opacity, int ms);
    void releaseBuffers();                        // while hidden
    void release();
private:
    HRESULT prepare(SIZE client, bool roomy);
    bool ensureTarget();
    HRESULT createChain(SIZE);
    float opacityNow() const;

    HWND hwnd_ = nullptr; bool transparent_ = false;
    ComPtr<IDCompositionTarget> target_; ComPtr<IDCompositionVisual2> visual_;
    ComPtr<IDXGISwapChain1> chain_; ComPtr<ID2D1Bitmap1> bitmap_;
    SIZE size_{}; unsigned generation_ = 0;
    bool fresh_ = true, shown_ = false;           // nothing presented yet; chain is the visual's content
    RECT previous_{};                             // the other buffer misses this part
    struct { float from = 1, to = 1; ULONGLONG start = 0; int ms = 0; } fade_;
};

}  // namespace ui
