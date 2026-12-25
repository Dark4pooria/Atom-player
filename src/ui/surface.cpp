#include "ui/surface.h"
#include <algorithm>
#include <utility>

namespace ui {
namespace {

size_t g_bytes = 0;

size_t bytes(SIZE size) { return static_cast<size_t>(size.cx) * size.cy * 4 * 2; }     // two buffers

}  // namespace

size_t bufferBytes() { return g_bytes; }

HRESULT Surface::createChain(SIZE size) {
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = size.cx;
    desc.Height = size.cy;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;                       // the only mode composition accepts
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;        // keeps the buffers, so small changes repaint little
    desc.AlphaMode = transparent_ ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
    const Devices* d = devices();
    return d->factory->CreateSwapChainForComposition(d->d3d.Get(), &desc, nullptr, &chain_);
}

HRESULT Surface::prepare(SIZE wanted, bool roomy) {
    const Devices* d = devices();
    if (!d) return E_FAIL;
    if (generation_ != d->generation) {
        releaseBuffers();
        generation_ = d->generation;
    }
    if (chain_ && ((size_.cx == wanted.cx && size_.cy == wanted.cy) || (roomy && size_.cx >= wanted.cx && size_.cy >= wanted.cy))) return S_OK;

    const auto roundUp = [](LONG v) { return (v + 255) / 256 * 256; };
    const SIZE size = roomy ? SIZE{std::max(size_.cx, roundUp(wanted.cx)), std::max(size_.cy, roundUp(wanted.cy))} : wanted;
    bitmap_.Reset();
    if (chain_ && FAILED(chain_->ResizeBuffers(0, size.cx, size.cy, DXGI_FORMAT_UNKNOWN, 0))) chain_.Reset();
    HRESULT hr = chain_ ? S_OK : createChain(size);
    if (FAILED(hr)) return hr;

    ComPtr<IDXGISurface> back;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                               {DXGI_FORMAT_B8G8R8A8_UNORM, transparent_ ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE});
    hr = chain_->GetBuffer(0, IID_PPV_ARGS(&back));
    if (SUCCEEDED(hr)) hr = d->context->CreateBitmapFromDxgiSurface(back.Get(), &props, &bitmap_);
    if (FAILED(hr)) return hr;
    g_bytes += bytes(size) - bytes(size_);
    size_ = size;
    fresh_ = true;
    return S_OK;
}

HRESULT Surface::draw(RECT place, bool roomy, float scale, Region dirty, UINT vsyncs, const std::function<void(Painter&, Rect)>& paint) {
    HRESULT hr = prepare({place.right - place.left, place.bottom - place.top}, roomy);
    if (FAILED(hr)) return hr;
    const RECT whole{0, 0, size_.cx, size_.cy};
    dirty.moveAndClip(-place.left, -place.top, whole);
    if (fresh_) dirty = previous_ = {{whole}};
    Region stale = previous_;
    stale.add(dirty);
    if (stale.empty()) return S_OK;

    Devices& d = *devices();
    ID2D1DeviceContext* context = d.context.Get();
    const float left = place.left / scale, top = place.top / scale;
    context->SetTarget(bitmap_.Get());
    context->SetDpi(96 * scale, 96 * scale);
    context->SetTransform(D2D1::Matrix3x2F::Translation(-left, -top));        // whole pixels, so everything stays sharp
    context->BeginDraw();
    for (const RECT& part : stale.parts) {
        if (IsRectEmpty(&part)) continue;
        const Rect clip{left + part.left / scale, top + part.top / scale, (part.right - part.left) / scale, (part.bottom - part.top) / scale};
        context->PushAxisAlignedClip({clip.x, clip.y, clip.right(), clip.bottom()}, D2D1_ANTIALIAS_MODE_ALIASED);
        context->Clear(D2D1::ColorF(0, transparent_ ? 0.0f : 1.0f));
        Canvas canvas(d, scale, clip);
        paint(canvas, clip);
        context->PopAxisAlignedClip();
    }
    hr = context->EndDraw();
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->SetTarget(nullptr);
    if (FAILED(hr)) return hr;

    DXGI_PRESENT_PARAMETERS parameters{};
    if (!fresh_ && !dirty.empty()) {
        if (IsRectEmpty(&dirty.parts[0])) std::swap(dirty.parts[0], dirty.parts[1]);
        parameters.DirtyRectsCount = IsRectEmpty(&dirty.parts[1]) ? 1 : 2;
        parameters.pDirtyRects = dirty.parts;
    }
    hr = chain_->Present1(vsyncs, 0, &parameters);
    if (FAILED(hr)) return hr;
    previous_ = dirty;
    fresh_ = false;
    return S_OK;
}

void Surface::releaseBuffers() {
    bitmap_.Reset();
    chain_.Reset();
    g_bytes -= bytes(size_);
    size_ = {};
    fresh_ = true;
}

}  // namespace ui
