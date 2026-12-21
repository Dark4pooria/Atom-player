#include "ui/internal.h"

namespace ui {
namespace {

struct Graphics {
    ComPtr<ID2D1Factory1> d2dFactory;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDCompositionDesktopDevice> dcomp;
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
    if (const auto create = systemFunction<decltype(DCompositionCreateDevice2)>(L"dcomp.dll", "DCompositionCreateDevice2"))
        create(nullptr, IID_PPV_ARGS(&device));             // only swap chains are shown, so no rendering device
    return device.Get();
}

Devices* devices() {
    auto& d = graphics().devices;
    if (!d) d = createDevices();
    return d.get();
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

bool initGraphics() { return devices() && directWrite() && composition(); }

void shutdownGraphics() {
    releaseTooltip();
    releaseIcons();
    releaseDashes();
    releaseFonts();
    graphics() = {};
}

}  // namespace ui
