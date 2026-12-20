// A picture of several of our own windows as they lie over each other: PrintWindow for each, never the screen.
#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <string>
#include <vector>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dwmapi.lib")

namespace atom::test {

struct Shot {
    RECT area{};                                    // on the screen
    std::vector<uint32_t> pixels;                   // BGRA
    int width() const { return area.right - area.left; }
    int height() const { return area.bottom - area.top; }
};

inline Shot shoot(HWND hwnd) {
    Shot s;
    GetWindowRect(hwnd, &s.area);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), s.width(), -s.height(), 1, 32, BI_RGB}};
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ before = SelectObject(dc, bitmap);
    DwmFlush();
    PrintWindow(hwnd, dc, 2 /* PW_RENDERFULLCONTENT */);
    GdiFlush();
    const auto* from = static_cast<const uint32_t*>(bits);
    s.pixels.assign(from, from + static_cast<size_t>(s.width()) * s.height());
    SelectObject(dc, before);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return s;
}

inline Shot crop(const Shot& s, RECT to) {
    Shot result{to, {}};
    for (LONG y = to.top; y < to.bottom; ++y)
        for (LONG x = to.left; x < to.right; ++x) {
            const bool inside = x >= s.area.left && x < s.area.right && y >= s.area.top && y < s.area.bottom;
            result.pixels.push_back(inside ? s.pixels[static_cast<size_t>(y - s.area.top) * s.width() + (x - s.area.left)] : 0);
        }
    return result;
}

// Windows hands out such pictures without transparency, on black. So black is left out, and with it the shadows.
inline void layOver(Shot& below, const Shot& above) {
    for (LONG y = std::max(below.area.top, above.area.top); y < std::min(below.area.bottom, above.area.bottom); ++y)
        for (LONG x = std::max(below.area.left, above.area.left); x < std::min(below.area.right, above.area.right); ++x) {
            const uint32_t from = above.pixels[static_cast<size_t>(y - above.area.top) * above.width() + (x - above.area.left)];
            if (from & 0xFFFFFF) below.pixels[static_cast<size_t>(y - below.area.top) * below.width() + (x - below.area.left)] = from;
        }
}

inline bool savePng(const Shot& s, const std::wstring& path) {
    using Microsoft::WRL::ComPtr;
    std::vector<uint32_t> opaque = s.pixels;
    for (uint32_t& p : opaque) p |= 0xFF000000;
    const UINT w = s.width(), h = s.height();
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
           SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h)) &&
           SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WritePixels(h, w * 4, w * 4 * h, reinterpret_cast<BYTE*>(opaque.data()))) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

}  // namespace atom::test
