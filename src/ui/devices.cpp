#include "ui/internal.h"

namespace ui {
namespace {

struct Graphics {
    ComPtr<ID2D1Factory1> d2dFactory;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDCompositionDesktopDevice> dcomp;
    bool changed = false;                                   // the composition waits for a Commit
    int held = 0;
    unsigned commits = 0;
    std::unique_ptr<Devices> devices;
    unsigned generation = 0;
};

Graphics& graphics() {
    static Graphics g;
    return g;
}

// d3d11.dll and dcomp.dll bring further DLLs (dxgi.dll). If they were imported, Windows would look for those beside the
// program, before its first statement could forbid it: in a Downloads folder anybody's file could be there.
template <class Function>
Function* systemFunction(const wchar_t* dll, const char* name) {
    const HMODULE module = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? reinterpret_cast<Function*>(GetProcAddress(module, name)) : nullptr;
}

ComPtr<ID3D11Device> createD3D() {
    const auto create = systemFunction<decltype(D3D11CreateDevice)>(L"d3d11.dll", "D3D11CreateDevice");
    if (!create) return nullptr;
    constexpr UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED;
    constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3};
    // Software first: it opens in 10 ms instead of 200, needs 45 MB less and repaints this kind of window faster than a
    // round trip to the graphics card. The picture is the engine's business and always drawn by the card.
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_WARP, D3D_DRIVER_TYPE_HARDWARE}) {
        ComPtr<ID3D11Device> device;
        if (SUCCEEDED(create(nullptr, type, nullptr, flags, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, &device, nullptr, nullptr)))
            return device;
    }
    return nullptr;
}

std::unique_ptr<Devices> createDevices() {
    auto d = std::make_unique<Devices>();
    d->d3d = createD3D();
    ComPtr<IDXGIAdapter> adapter;
    if (!d->d3d || !direct2d() || FAILED(d->d3d.As(&d->dxgi)) || FAILED(d->dxgi->GetAdapter(&adapter)) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(&d->factory))) || FAILED(direct2d()->CreateDevice(d->dxgi.Get(), &d->d2d)) ||
        FAILED(d->d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d->context)) ||
        FAILED(d->context->CreateSolidColorBrush(D2D1::ColorF(0), &d->brush)))
        return nullptr;
    d->dxgi->SetMaximumFrameLatency(1);
    d->context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // ClearType fringes would show on gradients and alpha
    d->generation = ++graphics().generation;
    return d;
}

}  // namespace

ID2D1Factory1* direct2d() {
    auto& factory = graphics().d2dFactory;
    if (!factory) D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&factory));
    return factory.Get();
}

IDWriteFactory* directWrite() {
    auto& factory = graphics().dwrite;
    if (!factory) DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &factory);
    return factory.Get();
}

IDCompositionDesktopDevice* composition() {
    auto& device = graphics().dcomp;
    if (device) return device.Get();
    if (const auto create = systemFunction<decltype(DCompositionCreateDevice3)>(L"dcomp.dll", "DCompositionCreateDevice3"))
        create(nullptr, IID_PPV_ARGS(&device));             // only swap chains are shown, so no rendering device
    return device.Get();
}

ComPtr<IDCompositionGaussianBlurEffect> gaussianBlur() {
    ComPtr<IDCompositionDevice3> effects;
    ComPtr<IDCompositionGaussianBlurEffect> blur;
    if (composition() && SUCCEEDED(composition()->QueryInterface(IID_PPV_ARGS(&effects)))) effects->CreateGaussianBlurEffect(&blur);
    return blur;
}

void compositionChanged() { graphics().changed = true; }

void commitComposition() {
    Graphics& g = graphics();
    if (!g.changed || g.held || !g.dcomp) return;
    g.changed = false;
    ++g.commits;
    g.dcomp->Commit();
}

void holdCommits() { ++graphics().held; }

void releaseCommits() {
    if (--graphics().held == 0) commitComposition();
}

unsigned compositionCommits() { return graphics().commits; }

void finishDrawing() {
    constexpr ULONGLONG kLongestMs = 50;
    Devices* d = devices();
    const D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
    ComPtr<ID3D11Query> done;
    ComPtr<ID3D11DeviceContext> context;
    if (!d || FAILED(d->d3d->CreateQuery(&desc, &done))) return;
    d->d3d->GetImmediateContext(&context);
    context->End(done.Get());
    for (const ULONGLONG begin = GetTickCount64(); context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE && GetTickCount64() - begin < kLongestMs;)
        if (!SwitchToThread()) YieldProcessor();
}

Devices* devices() {
    auto& d = graphics().devices;
    if (!d) d = createDevices();
    return d.get();
}

IDXGISwapChain1* onePixel(Color c) {
    Devices* d = devices();
    if (!d) return nullptr;
    for (const auto& p : d->pixels)
        if (p.color.r == c.r && p.color.g == c.g && p.color.b == c.b && p.color.a == c.a) return p.chain.Get();
    const bool solid = c.a >= 1;
    const DXGI_SWAP_CHAIN_DESC1 desc{1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2, DXGI_SCALING_STRETCH,
                                     DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, solid ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_PREMULTIPLIED, 0};
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11Texture2D> back;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11DeviceContext> context;
    if (FAILED(d->factory->CreateSwapChainForComposition(d->d3d.Get(), &desc, nullptr, &chain)) || FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back))) ||
        FAILED(d->d3d->CreateRenderTargetView(back.Get(), nullptr, &view)))
        return nullptr;
    d->d3d->GetImmediateContext(&context);
    const float premultiplied[] = {c.r * c.a, c.g * c.a, c.b * c.a, c.a};
    context->ClearRenderTargetView(view.Get(), premultiplied);
    chain->Present(0, 0);
    d->pixels.push_back({c, std::move(chain)});
    return d->pixels.back().chain.Get();
}

void rebuildDevices() {
    graphics().devices.reset();
    repaintAllWindows();
}

void releaseUnusedMemory(bool anythingVisible) {
    const auto& d = graphics().devices;
    if (!d) return;
    d->d2d->ClearResources(anythingVisible ? 1000 : 0);
    if (!anythingVisible) d->dxgi->Trim();
}

bool initGraphics() {
    prepareFonts();                                         // while the devices are made, which takes about as long
    return devices() && directWrite() && composition();
}

void shutdownGraphics() {
    releaseTooltip();
    releaseIcons();
    releaseDashes();
    releaseFonts();
    graphics() = {};
}

}  // namespace ui
