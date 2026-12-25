#include "setup/setup_controls.h"
#include <algorithm>
#include <cmath>
#include "setup/resource.h"
#include "ui/internal.h"                                   // textLayout: the public measureText knows no lines

namespace atom::setup {

using namespace ui;

std::wstring shortPath(const std::wstring& path, float width) {
    constexpr size_t kDrive = 3, kLeastName = 20;          // "C:\\"
    const auto tooLong = [&](const std::wstring& text) { return measureText(text, TextStyle::Body) > width; };
    std::wstring shorter = path;
    for (size_t at = kDrive; tooLong(shorter) && (at = path.find(L'\\', at)) != path.npos; ++at)
        shorter = path.substr(0, kDrive) + L"\u2026" + path.substr(at);
    const size_t name = shorter.rfind(L'\\') + 1;
    for (size_t length = shorter.size() - name; length > kLeastName && tooLong(shorter); --length)
        if (const size_t kept = name + length - 1; !IS_HIGH_SURROGATE(shorter[kept - 1])) shorter = shorter.substr(0, kept) + L"\u2026";
    return shorter;
}

Size wrappedSize(std::wstring_view text, float width) {
    constexpr float kStep = 8;
    // Measured as it is painted: Windows' own messages come in the user's language, and lines of other scripts are higher than those of Inter.
    const auto layout = textLayout(text, TextStyle::Body, true, {width, 0}, Align::Center);
    DWRITE_TEXT_METRICS best{};
    if (text.empty() || !layout || FAILED(layout->GetMetrics(&best))) return {width, 0};
    for (float narrower = width - kStep; best.lineCount > 1 && narrower > 0; narrower -= kStep) {
        DWRITE_TEXT_METRICS m{};
        if (FAILED(layout->SetMaxWidth(narrower)) || FAILED(layout->GetMetrics(&m)) || m.lineCount > best.lineCount || m.width > narrower) break;
        best = m;
        width = narrower;
    }
    return {width, std::ceil(best.height)};
}

Words buttonWords(const PushButton& button) {
    return {button.text, button.isDefault ? TextStyle::BodyStrong : TextStyle::Medium, button.bounds().inset(6, 0)};
}

float checkboxWidth(const Checkbox& box) { return std::ceil(measureText(box.text, TextStyle::Body)) + 24; }

Words checkboxWords(const Checkbox& box) {
    const Rect all = box.bounds();
    return {box.text, TextStyle::Body, {all.x + 22, all.y, all.w - 22, all.h}};
}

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

Words FolderField::words() const {
    constexpr float kText = 30, kRight = 10;               // as in the search field: icon of 14, 9 from the left
    const Rect box{bounds_.x + kText, bounds_.y, bounds_.w - kText - kRight, bounds_.h};
    return {shortPath(path_, box.w), TextStyle::Body, box};
}

std::wstring FolderField::tooltipAt(Point) const { return words().text == path_ ? std::wstring() : path_; }

void FolderField::paint(Painter& p) {
    const Words folder = words();
    p.fillRounded(bounds_, theme::rowRadius, theme::field);
    p.strokeRounded(bounds_, theme::rowRadius, theme::fieldEdge);
    p.icon(Icon::Folder, {bounds_.x + 9, bounds_.y + (bounds_.h - 14) / 2, 14, 14}, theme::fieldHint);
    p.text(folder.text, folder.box, folder.style, theme::text);
}

// ---- Note, FocusRing -------------------------------------------------------------------------------------------

void Note::set(std::wstring text, bool problem) {
    text_ = std::move(text);
    problem_ = problem;
    invalidate();
}

Words Note::words() const {
    const float indent = problem_ ? 17.0f : 0.0f;
    return {text_, TextStyle::Small, {bounds_.x + indent, bounds_.y, bounds_.w - indent, bounds_.h}};
}

void Note::paint(Painter& p) {
    const Words note = words();
    if (problem_) p.icon(Icon::Warning, {bounds_.x, bounds_.y + (bounds_.h - 12) / 2, 12, 12}, theme::danger);
    p.text(note.text, note.box, note.style, problem_ ? theme::text : theme::textSecondary);
}

void FocusRing::paint(Painter& p) { p.strokeRounded(bounds_, theme::controlRadius + kReach, theme::focusRing, 2); }

}  // namespace atom::setup
