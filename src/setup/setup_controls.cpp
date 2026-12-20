#include "setup/setup_controls.h"
#include <algorithm>
#include <array>
#include <cmath>
#include "setup/resource.h"

namespace atom::setup {

using namespace ui;

std::wstring shortPath(const std::wstring& path, float width) {
    constexpr size_t kDrive = 3;                           // "C:\\"
    std::wstring shorter = path;
    for (size_t at = kDrive; measureText(shorter, TextStyle::Body) > width && (at = path.find(L'\\', at)) != path.npos; ++at)
        shorter = path.substr(0, kDrive) + L"\u2026" + path.substr(at);
    return shorter;
}

// ---- TitleButtons ----------------------------------------------------------------------------------------------

namespace {

constexpr float kFirstLight = 16, kLightStep = 20, kLightRadius = 6;

Color darker(Color c) { return {c.r * 0.72f, c.g * 0.72f, c.b * 0.72f, c.a}; }

}  // namespace

void TitleButtons::setActive(bool active) {
    if (active == active_) return;
    active_ = active;
    invalidate();
}

int TitleButtons::buttonAt(Point p) const {
    const int i = static_cast<int>(std::floor((p.x - kFirstLight + kLightStep / 2) / kLightStep));
    return bounds_.contains(p) && (i == 0 || i == 1) ? i : -1;
}

void TitleButtons::paint(Painter& p) {
    constexpr std::array lights{theme::close, theme::minimize, theme::lightInactive};
    constexpr std::array glyphs{Icon::Close, Icon::Minus};
    const bool lit = active_ || hovered();
    for (int i = 0; i < static_cast<int>(lights.size()); ++i) {
        const Point c{bounds_.x + kFirstLight + kLightStep * i, bounds_.y + bounds_.h / 2};
        const Color light = lit ? lights[i] : theme::lightInactive;
        p.circle(c, kLightRadius, down_ == i && hot_ == i ? darker(light) : light);
        if (hovered() && i < static_cast<int>(glyphs.size())) p.icon(glyphs[i], {c.x - 4, c.y - 4, 8, 8}, {0, 0, 0, 0.6f});
    }
}

bool TitleButtons::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    down_ = hot_ = buttonAt(e.pos);
    invalidate();
    return true;
}

void TitleButtons::onMouseMove(const MouseEvent& e) {
    const int over = buttonAt(e.pos);
    if (over == hot_) return;
    hot_ = over;
    if (down_ >= 0) invalidate();
}

void TitleButtons::onMouseUp(const MouseEvent& e) {
    if (!e.left) return;
    const int pressed = std::exchange(down_, -1);
    invalidate();
    if (pressed < 0 || pressed != buttonAt(e.pos)) return;
    const auto& action = pressed == 0 ? onClose : onMinimize;
    if (action) action();
}

void TitleButtons::onMouseLeave() { hot_ = -1; invalidate(); }
void TitleButtons::onCaptureLost() { down_ = -1; invalidate(); }

// ---- AppIcon ---------------------------------------------------------------------------------------------------

AppIcon::AppIcon() {
    constexpr int kSide = 256;
    const auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, kSide, kSide, 0));
    ICONINFO parts{};
    if (!icon || !GetIconInfo(icon, &parts)) return;
    pixels_.resize(kSide * kSide);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), kSide, -kSide, 1, 32, BI_RGB}};
    const HDC dc = GetDC(nullptr);
    if (GetDIBits(dc, parts.hbmColor, 0, kSide, pixels_.data(), &info, DIB_RGB_COLORS) == kSide) side_ = kSide;
    ReleaseDC(nullptr, dc);
    DeleteObject(parts.hbmColor);
    DeleteObject(parts.hbmMask);
    DestroyIcon(icon);
    for (uint32_t& pixel : pixels_) {
        const uint32_t a = pixel >> 24;
        const auto scaled = [&](int shift) { return (((pixel >> shift) & 255) * a + 127) / 255 << shift; };
        pixel = a << 24 | scaled(16) | scaled(8) | scaled(0);
    }
}

void AppIcon::paint(Painter& p) {
    if (!side_) return;
    ID2D1DeviceContext* context = p.raw();
    Microsoft::WRL::ComPtr<ID2D1Device> device;
    context->GetDevice(&device);
    if (device != device_) {                               // first time, or Windows has reset the graphics card
        bitmap_.Reset();
        const auto format = D2D1::BitmapProperties({DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED});
        const D2D1_SIZE_U size{static_cast<UINT32>(side_), static_cast<UINT32>(side_)};
        if (FAILED(context->CreateBitmap(size, pixels_.data(), side_ * sizeof(uint32_t), format, &bitmap_))) return;
        device_ = device;
    }
    const auto snap = [s = p.scale()](float v) { return std::round(v * s) / s; };
    const Rect icon = bounds_.inset(kShadow, kShadow);
    const D2D1_RECT_F box{snap(icon.x), snap(icon.y), snap(icon.right()), snap(icon.bottom())};
    const float rim = icon.w * 10 / 256;                   // the picture leaves this much free around the dark square
    drawShadow(p, icon.inset(rim, rim), icon.w * 44 / 256, kShadow * 0.75f, 0.35f);
    context->DrawBitmap(bitmap_.Get(), box, 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
}

// ---- SmoothProgress --------------------------------------------------------------------------------------------

void SmoothProgress::restart() {
    stopTimer();
    shown_ = target_ = 0;
    setValue(0);
}

void SmoothProgress::aim(double fraction) {
    target_ = std::clamp(fraction, 0.0, 1.0);
    startTimer(15);
}

void SmoothProgress::onTimer() {
    constexpr double kEase = 0.2, kClose = 0.002;
    shown_ += (target_ - shown_) * kEase;
    if (std::abs(target_ - shown_) < kClose) {
        shown_ = target_;
        stopTimer();
    }
    setValue(shown_);
    if (shown_ == 1 && onFull) onFull();
}

// ---- FolderField -----------------------------------------------------------------------------------------------

void FolderField::setPath(std::wstring path) {
    path_ = std::move(path);
    invalidate();
}

std::wstring FolderField::shown() const { return shortPath(path_, bounds_.w - 36); }

std::wstring FolderField::tooltipAt(Point) const { return shown() == path_ ? std::wstring() : path_; }

void FolderField::paint(Painter& p) {
    p.fillRounded(bounds_, theme::radius, theme::field);
    p.strokeRounded(bounds_, theme::radius, theme::fieldEdge);
    p.icon(Icon::Folder, {bounds_.x + 8, bounds_.y + (bounds_.h - 14) / 2, 14, 14}, theme::glyph);
    p.text(shown(), {bounds_.x + 28, bounds_.y, bounds_.w - 36, bounds_.h}, TextStyle::Body, theme::text);
}

// ---- Note, FocusRing -------------------------------------------------------------------------------------------

void Note::set(std::wstring text, bool problem) {
    text_ = std::move(text);
    problem_ = problem;
    invalidate();
}

void Note::paint(Painter& p) {
    if (problem_) p.icon(Icon::Warning, {bounds_.x, bounds_.y + (bounds_.h - 12) / 2, 12, 12}, theme::minimize);
    const float indent = problem_ ? 17.0f : 0.0f;
    p.text(text_, {bounds_.x + indent, bounds_.y, bounds_.w - indent, bounds_.h}, TextStyle::Small, problem_ ? theme::text : theme::textSecondary);
}

void FocusRing::paint(Painter& p) { p.strokeRounded(bounds_, theme::radius + 4, theme::focusRing); }

}  // namespace atom::setup
