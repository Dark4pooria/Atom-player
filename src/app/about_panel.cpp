#include "app/about_panel.h"

#include <wrl/client.h>

#include <cmath>

#include "app/resource.h"
#include "core/format.h"
#include "core/version.h"
#include "engine/engine_file.h"
#include "ui/widgets.h"

namespace atom {
namespace {

using namespace ui;

constexpr Size kContent{360, 306};
constexpr float kIcon = 72, kIconTop = 6, kButton = 28;

// The program's icon in exactly the size it has on this monitor.
void drawProgramIcon(Painter& p, Rect box) {
    const int px = static_cast<int>(std::lround(box.w * p.scale()));
    const auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, px, px, LR_DEFAULTCOLOR));
    if (!icon) return;
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), px, -px, 1, 32, BI_RGB}};
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP picture = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ before = SelectObject(dc, picture);
    DrawIconEx(dc, 0, 0, icon, px, px, 0, nullptr, DI_NORMAL);          // blends onto nothing, so the result is premultiplied
    GdiFlush();
    const auto properties = D2D1::BitmapProperties({DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96 * p.scale(), 96 * p.scale());
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    if (bits && SUCCEEDED(p.raw()->CreateBitmap({static_cast<UINT32>(px), static_cast<UINT32>(px)}, bits, px * 4, properties, &bitmap))) {
        const float x = std::round(box.x * p.scale()) / p.scale(), y = std::round(box.y * p.scale()) / p.scale();
        p.raw()->DrawBitmap(bitmap.Get(), D2D1::RectF(x, y, x + px / p.scale(), y + px / p.scale()));
    }
    SelectObject(dc, before);
    DeleteObject(picture);
    DeleteDC(dc);
    DestroyIcon(icon);
}

}  // namespace

bool AboutPanel::createFor(HWND owner, std::function<void(Cmd)> onCommand) {
    if (!createPanel(owner, L"About Atom Player", kContent)) return false;
    const Rect c = content();
    float y = c.y + kIconTop + kIcon + 12;
    const auto line = [&](std::wstring text, TextStyle style, Color color, float height, float gap = 0) {
        auto* label = root().emplace<Label>(std::move(text), style, color, Align::Center);
        label->wrap = height > 30;
        label->setBounds({c.x + 24, y, c.w - 48, height});
        y += height + gap;
    };
    const std::string engine = engineVersion();
    line(L"Atom Player", TextStyle::Display, theme::text, 30);
    line(L"Version " + fromUtf8(toString(appVersion())), TextStyle::Body, theme::textSecondary, 18, 12);
    line(L"Plays media with libmpv and FFmpeg. Both are free software under the GNU Lesser General Public License; "
         L"the licences are in the program folder.", TextStyle::Small, theme::textSecondary, 46, 6);
    line(L"The font is Inter, under the SIL Open Font License 1.1.", TextStyle::Small, theme::textSecondary, 16, 6);
    if (!engine.empty()) line(L"Engine " + fromUtf8(engine), TextStyle::Small, theme::textSecondary, 16);

    auto* page = root().emplace<PushButton>(L"Project page");
    const float width = page->preferredWidth();
    page->setBounds({c.x + std::floor((c.w - width) / 2), c.bottom() - kButton - 18, width, kButton});
    page->onClick = [onCommand = std::move(onCommand)] { onCommand(Cmd::OpenWebsite); };
    return true;
}

void AboutPanel::onPaint(Painter& p, Size size) {
    Panel::onPaint(p, size);
    const Rect c = content();
    drawProgramIcon(p, {c.x + (c.w - kIcon) / 2, c.y + kIconTop, kIcon, kIcon});
}

}  // namespace atom
