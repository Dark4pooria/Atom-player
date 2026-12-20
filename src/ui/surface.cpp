#include "ui/surface.h"
#include <algorithm>

namespace ui {

bool Surface::ensureTarget() {
    if (target_) return true;
    IDCompositionDesktopDevice* device = composition();
    ComPtr<IDCompositionTarget> target;
    // topmost = FALSE: child windows (the video) stay above our pixels.
    if (!device || FAILED(device->CreateTargetForHwnd(hwnd_, FALSE, &target)) || FAILED(device->CreateVisual(&visual_)) ||
        FAILED(target->SetRoot(visual_.Get())))
        return false;
    target_ = std::move(target);
    shown_ = false;
    return true;
}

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
    shown_ = false;
    return d->factory->CreateSwapChainForComposition(d->d3d.Get(), &desc, nullptr, &chain_);
}

HRESULT Surface::prepare(SIZE client, bool roomy) {
    const Devices* d = devices();
    if (!d || !ensureTarget()) return E_FAIL;
    if (generation_ != d->generation) {
        releaseBuffers();
        generation_ = d->generation;
    }
    if (chain_ && (exactFor(client) || (roomy && size_.cx >= client.cx && size_.cy >= client.cy))) return S_OK;

    const auto roundUp = [](LONG v) { return (v + 255) / 256 * 256; };
    const SIZE size = roomy ? SIZE{std::max(size_.cx, roundUp(client.cx)), std::max(size_.cy, roundUp(client.cy))} : client;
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
    size_ = size;
    fresh_ = true;
    return S_OK;
}

HRESULT Surface::draw(SIZE client, bool roomy, float scale, RECT dirty, UINT vsyncs, const std::function<void(Painter&, Rect)>& paint) {
    HRESULT hr = prepare(client, roomy);
    if (FAILED(hr)) return hr;
    const RECT whole{0, 0, size_.cx, size_.cy};
    if (fresh_) dirty = previous_ = whole;
    RECT area;
    UnionRect(&area, &dirty, &previous_);
    if (!IntersectRect(&area, &area, &whole)) return S_OK;
    IntersectRect(&dirty, &dirty, &whole);

    Devices& d = *devices();
    ID2D1DeviceContext* context = d.context.Get();
    const Rect clip{area.left / scale, area.top / scale, (area.right - area.left) / scale, (area.bottom - area.top) / scale};
    context->SetTarget(bitmap_.Get());
    context->SetDpi(96 * scale, 96 * scale);
    context->BeginDraw();
    context->PushAxisAlignedClip({clip.x, clip.y, clip.right(), clip.bottom()}, D2D1_ANTIALIAS_MODE_ALIASED);
    context->Clear(D2D1::ColorF(0, transparent_ ? 0.0f : 1.0f));
    Canvas canvas(d, scale, clip);
    paint(canvas, clip);
    context->PopAxisAlignedClip();
    hr = context->EndDraw();
    context->SetTarget(nullptr);
    if (FAILED(hr)) return hr;

    DXGI_PRESENT_PARAMETERS parameters{};
    if (!fresh_ && !IsRectEmpty(&dirty)) {
        parameters.DirtyRectsCount = 1;
        parameters.pDirtyRects = &dirty;
    }
    hr = chain_->Present1(vsyncs, 0, &parameters);
    if (FAILED(hr)) return hr;
    previous_ = dirty;
    fresh_ = false;
    if (!shown_) {
        visual_->SetContent(chain_.Get());
        composition()->Commit();
        shown_ = true;
    }
    return S_OK;
}

float Surface::opacityNow() const {
    const ULONGLONG passed = GetTickCount64() - fade_.start;
    if (fade_.ms <= 0 || passed >= static_cast<ULONGLONG>(fade_.ms)) return fade_.to;
    const float t = static_cast<float>(passed) / fade_.ms;
    return fade_.from + (fade_.to - fade_.from) * t * (2 - t);
}

void Surface::fade(float opacity, int ms) {
    const float from = opacityNow();
    if (!ensureTarget()) return;
    IDCompositionDesktopDevice* device = composition();
    fade_ = {from, opacity, GetTickCount64(), from == opacity ? 0 : ms};
    ComPtr<IDCompositionEffectGroup> effect;
    if (FAILED(device->CreateEffectGroup(&effect))) return;
    ComPtr<IDCompositionAnimation> animation;
    if (fade_.ms > 0 && SUCCEEDED(device->CreateAnimation(&animation))) {
        const double seconds = ms / 1000.0;
        const float change = opacity - from;                   // ease out: from + change * (2t - t^2)
        animation->AddCubic(0, from, static_cast<float>(2 * change / seconds), static_cast<float>(-change / (seconds * seconds)), 0);
        animation->End(seconds, opacity);
        effect->SetOpacity(animation.Get());
    } else {
        effect->SetOpacity(opacity);
    }
    visual_->SetEffect(fade_.ms <= 0 && opacity >= 1 ? nullptr : effect.Get());
    device->Commit();
}

void Surface::releaseBuffers() {
    if (!chain_) return;
    bitmap_.Reset();
    if (visual_) {
        visual_->SetContent(nullptr);
        composition()->Commit();
    }
    chain_.Reset();
    size_ = {};
    fresh_ = true;
    shown_ = false;
}

void Surface::release() {
    releaseBuffers();
    visual_.Reset();
    if (target_) {
        target_.Reset();
        composition()->Commit();
    }
    fade_ = {};
}

}  // namespace ui
