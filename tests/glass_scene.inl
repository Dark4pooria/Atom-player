// What the checks stand on: pictures of windows, a pretend film and windows with layers.

struct Shot {
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;                 // 0xAARRGGBB, premultiplied
    uint32_t at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0xDEAD00 : pixels[static_cast<size_t>(y) * w + x] & 0xFFFFFF; }
};

// Until everything that was drawn is there: on a busy PC that takes longer than a frame.
void finish(ID3D11Device* device) {
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Query> done;
    const D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
    device->GetImmediateContext(&context);
    if (FAILED(device->CreateQuery(&desc, &done))) return;
    context->End(done.Get());
    context->Flush();
    for (int i = 0; i < 2000 && context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE; ++i) Sleep(1);
}

Shot capture(HWND hwnd) {
    if (devices()) finish(devices()->d3d.Get());
    RECT r;
    GetWindowRect(hwnd, &r);
    Shot shot{r.right - r.left, r.bottom - r.top, {}};
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), shot.w, -shot.h, 1, 32, BI_RGB}};
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ before = SelectObject(dc, bitmap);
    DwmFlush();
    PrintWindow(hwnd, dc, 2 /* PW_RENDERFULLCONTENT */);
    GdiFlush();
    shot.pixels.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + static_cast<size_t>(shot.w) * shot.h);
    SelectObject(dc, before);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return shot;
}

bool save(const Shot& shot, const std::wstring& path) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    std::vector<uint32_t> opaque = shot.pixels;
    for (uint32_t& p : opaque) p |= 0xFF000000;
    const UINT stride = shot.w * 4;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
           SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(shot.w, shot.h)) &&
           SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WritePixels(shot.h, stride, stride * shot.h, reinterpret_cast<BYTE*>(opaque.data()))) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

void pump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (MSG msg;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const ULONGLONG now = GetTickCount64();
        if (now >= end) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(end - now), QS_ALLINPUT);
    }
}

// For a window that stands still. The screen is right, but PrintWindow now and then gives glass with the blur of a window that is gone. So: until
// three in a row are the same. A new layer needs about 300 ms before.
Shot settled(HWND hwnd) {
    Shot last = capture(hwnd);
    for (int same = 1, tries = 0; same < 3 && tries < 20; ++tries) {
        pump(60);
        Shot next = capture(hwnd);
        same = next.pixels == last.pixels ? same + 1 : 1;
        last = std::move(next);
    }
    return last;
}

constexpr int part(uint32_t color, int shift) { return static_cast<int>(color >> shift & 255); }

int difference(uint32_t a, uint32_t b) {
    return std::max({std::abs(part(a, 0) - part(b, 0)), std::abs(part(a, 8) - part(b, 8)), std::abs(part(a, 16) - part(b, 16))});
}

std::string hex(uint32_t color) {
    char text[16];
    std::snprintf(text, sizeof text, "%06x", color);
    return text;
}

#define CHECK_COLOR(actual, expected, tolerance) \
    do { const uint32_t a_ = (actual), e_ = (expected); \
         if (difference(a_, e_) > (tolerance)) atom::test::fail(__FILE__, __LINE__, #actual " is " + hex(a_) + ", expected " + hex(e_)); } while (false)

// What glass makes of a large area of one colour.
uint32_t behindGlass(uint32_t color) {
    uint32_t result = 0;
    for (const int shift : {0, 8, 16})
        result |= static_cast<uint32_t>(std::lround(part(color, shift) * glass::dim * (1 - glass::tint.a) + part(0x26272B, shift) * glass::tint.a)) << shift;
    return result;
}

constexpr uint32_t kSolid = 0x26272B;

// ---- the film --------------------------------------------------------------------------------------------------

// Drawn by the graphics card into a chain of its own, as the engine does.
class Film {
public:
    using Pixels = std::function<uint32_t(int x, int y)>;
    Film(int w, int h) : w_(w), h_(h) {
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
            if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_))) break;
        if (!device_ || FAILED(device_.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return;
        const DXGI_SWAP_CHAIN_DESC1 desc{static_cast<UINT>(w), static_cast<UINT>(h), DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, 3,
                                         DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_ALPHA_MODE_IGNORE, 0};
        factory->CreateSwapChainForComposition(device_.Get(), &desc, nullptr, &chain_);
    }
    void resize(int w, int h) {                   // as the engine does: the same chain, new buffers
        if (!chain_ || (w == w_ && h == h_)) return;
        if (SUCCEEDED(chain_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0))) w_ = w, h_ = h;
    }
    void show(const Pixels& color) {
        if (!chain_) return;
        std::vector<uint32_t> pixels(static_cast<size_t>(w_) * h_);
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) pixels[static_cast<size_t>(y) * w_ + x] = color(x, y) | 0xFF000000;
        ComPtr<ID3D11Texture2D> back;
        if (FAILED(chain_->GetBuffer(0, IID_PPV_ARGS(&back)))) return;
        context_->UpdateSubresource(back.Get(), 0, nullptr, pixels.data(), w_ * 4, 0);
        chain_->Present(0, 0);
        finish(device_.Get());
    }
    void show(uint32_t color) { show([color](int, int) { return color; }); }
    IDXGISwapChain1* chain() const { return chain_.Get(); }
    RECT all() const { return {0, 0, w_, h_}; }
    SIZE size() const { return {w_, h_}; }
    ULONG references() const { chain_->AddRef(); return chain_->Release(); }
private:
    int w_, h_;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain1> chain_;
};

// ---- windows ---------------------------------------------------------------------------------------------------

struct Block : Widget {                           // one colour; counts what happens to it
    explicit Block(Color c) : color(c) {}
    Color color;
    int paints = 0, clicks = 0, lost = 0;
    Rect painted{};
    void paint(Painter& p) override {
        ++paints;
        painted = static_cast<Canvas&>(p).area();
        p.fill(bounds(), color);
    }
    bool onMouseDown(const MouseEvent&) override { ++clicks; return true; }
    void onCaptureLost() override { ++lost; }
};

// 640 x 400, see-through, with a film below its own pixels.
struct Screen : Window {
    Film film;
    explicit Screen(bool overChildren = false, float scale = 1) : film(static_cast<int>(640 * scale), static_cast<int>(400 * scale)) {
        create({.title = L"glass", .style = WS_POPUP, .exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST, .bounds = {80, 80, 80 + film.all().right, 80 + film.all().bottom},
                .transparent = true, .overChildren = overChildren, .activates = false});
        film.show(0x808080);
        if (!overChildren) setPicture(film.chain(), film.all());
    }
    void appear() {
        paintNow();
        SetWindowPos(hwnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        pump(120);
    }
    Layer* layer(Rect box, float shadow = glass::barShadow) {
        auto* made = root().emplace<Layer>(shadow);
        made->setBounds(box);
        return made;
    }
    void press(int x, int y) { SendMessageW(hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); }
    void release(int x, int y) { SendMessageW(hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(x, y)); }
};

// Its glass box covers `box` of the screen, in px.
struct Popup : Window {
    float margin;
    std::function<void(Painter&, Rect box)> draw;
    Popup(const Window& owner, RECT box, float glassMargin = glass::menuShadow) : margin(glassMargin) {
        const int around = std::lround(margin * owner.scale());
        create({.style = WS_POPUP, .exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST, .owner = owner.hwnd(),
                .bounds = {box.left - around, box.top - around, box.right + around, box.bottom + around}, .transparent = true, .glassMargin = glassMargin, .activates = false});
    }
    void onPaint(Painter& p, Size s) override {
        if (draw) draw(p, Rect{0, 0, s.w, s.h}.inset(margin, margin));
    }
    void appear() {
        paintNow();
        SetWindowPos(hwnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        pump(120);
    }
};

// The film with a colour for the left and one for the right half.
Film::Pixels halves(uint32_t left, uint32_t right, int middle) {
    return [=](int x, int) { return x < middle ? left : right; };
}
