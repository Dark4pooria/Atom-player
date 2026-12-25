// Pixels of our own: a flip-model swap chain for a rectangle of a window, drawn with Direct2D. The stage puts it on the screen.
#pragma once
#include "ui/internal.h"
#include "ui/region.h"

namespace ui {

class Surface {
public:
    Surface() = default;
    ~Surface() { releaseBuffers(); }
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    void setTransparent(bool on) { transparent_ = on; }
    // Repaints `dirty` and presents it. `area` is what the pixels cover; both in px of the window. `roomy` over-allocates, so that
    // live resizing rarely reallocates. `paint` runs for each part of what is painted.
    HRESULT draw(RECT area, bool roomy, float scale, Region dirty, UINT vsyncs, const std::function<void(Painter&, Rect clip)>& paint);
    bool exactFor(RECT area) const { return size_.cx == area.right - area.left && size_.cy == area.bottom - area.top; }
    IDXGISwapChain1* chain() const { return fresh_ ? nullptr : chain_.Get(); }   // null until something was presented
    void releaseBuffers();                        // while hidden
private:
    HRESULT prepare(SIZE wanted, bool roomy);
    HRESULT createChain(SIZE);

    bool transparent_ = false;
    ComPtr<IDXGISwapChain1> chain_; ComPtr<ID2D1Bitmap1> bitmap_;
    SIZE size_{}; unsigned generation_ = 0;
    bool fresh_ = true;                           // nothing presented yet
    Region previous_{};                           // the other buffer misses this part
};

}  // namespace ui
