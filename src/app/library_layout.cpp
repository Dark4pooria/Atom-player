#include "app/library_layout.h"

#include <algorithm>

#include "ui/widgets.h"

namespace atom {

using namespace ui;

LibraryLayout libraryLayout(Size size, bool maximized) {
    constexpr float kSmallBelow = 640, kCaptionsRight = 5, kCaptionsTop = 9, kCaptions = 3 * CaptionButtons::kWidth;
    LibraryLayout l;
    l.narrow = size.w < kSmallBelow;
    const float height = std::max(0.0f, size.h - 2 * theme::margin);
    l.sidebar = {theme::margin, theme::margin, l.narrow ? theme::sidebarSmall : theme::sidebarWide, height};
    const float x = l.sidebar.right() + theme::gap, w = std::max(0.0f, size.w - theme::margin - x);
    l.sheet = {x, theme::margin, w, height};
    l.toolbar = {x, l.sheet.y, w, theme::toolbar};
    l.titleBlock = {x, l.toolbar.bottom(), w, theme::titleBlock};
    l.footer = {x, l.sheet.bottom() - theme::footer, w, theme::footer};
    l.list = {x, l.titleBlock.bottom(), w, std::max(0.0f, l.footer.y - l.titleBlock.bottom())};
    // The buttons stay where they are drawn. In a maximised window the place around them belongs to them too.
    const float left = l.sheet.right() - kCaptionsRight - kCaptions, top = l.toolbar.y + kCaptionsTop, bottom = top + CaptionButtons::kHeight;
    l.captions = maximized ? Rect{left, 0, size.w - left, bottom} : Rect{left, top, kCaptions, CaptionButtons::kHeight};
    return l;
}

}  // namespace atom
