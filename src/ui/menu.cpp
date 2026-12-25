#include <algorithm>
#include <cmath>
#include <cwctype>
#include "ui/controls.h"
#include "ui/internal.h"

namespace ui {
namespace {

constexpr float kPad = 6, kItem = 28, kSeparator = 9, kCheck = 24, kRight = 12, kGap = 30, kArrow = 12, kScrollStrip = 16;
constexpr float kApart = 4;                      // between a menu and what it belongs to
constexpr float kReadable = 400;                 // a submenu gives up width for its place beside the parent, but no more than down to this
constexpr int kSubmenuMs = 150, kScrollMs = 15;
constexpr UINT_PTR kHoverTimer = 1, kScrollTimer = 2;

unsigned g_shown = 0;

class MenuWindow : public Window {
public:
    explicit MenuWindow(const std::vector<MenuItem>& items) : items_(items) {
        float y = 0, text = 0, shortcut = 0;
        for (const MenuItem& item : items) {
            tops_.push_back(y);
            y += item.separator ? kSeparator : kItem;
            text = std::max(text, std::ceil(measureText(item.text, TextStyle::Body)));
            if (!item.shortcut.empty()) shortcut = std::max(shortcut, std::ceil(measureText(item.shortcut, TextStyle::Body)));
            if (!item.children.empty()) shortcut = std::max(shortcut, kArrow - 4);
        }
        tops_.push_back(y);
        tail_ = shortcut > 0 ? kGap + shortcut : 0;
        width_ = kCheck + text + tail_ + kRight + 2 * kPad;
    }

    // Opens beside `avoid`: below or above it (a menu), or right or left of it (a submenu).
    bool open(HWND owner, const RECT& avoid, bool submenu, int minWidthPx) {
        MONITORINFO monitor{sizeof monitor};
        GetMonitorInfoW(MonitorFromRect(&avoid, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT& work = monitor.rcWork;
        const float s = monitorScale({avoid.left, avoid.top});
        const auto px = [s](float v) { return static_cast<int>(std::lround(v * s)); };
        for (float& top : tops_) top = std::round(top * s) / s;      // whole pixels: sharp edges below a separator too
        const int apart = submenu || avoid.bottom > avoid.top ? px(kApart) : 0;       // none at the pointer
        int most = work.right - work.left;                                            // names of tracks may be longer
        if (submenu) most = std::min(most, std::max<int>(px(kReadable), std::max(work.right - avoid.right, avoid.left - work.left) - apart));
        const int w = std::min(most, std::max(minWidthPx, static_cast<int>(std::ceil(width_ * s))));    // rounded down it would cut the longest line
        const int h = std::min<int>(px(tops_.back() + 2 * kPad), work.bottom - work.top);
        int x = avoid.left, y = avoid.bottom + apart;
        if (submenu) {
            x = avoid.right + apart + w <= work.right ? avoid.right + apart : avoid.left - apart - w;
            y = avoid.top - px(kPad);
        } else {
            if (x + w > work.right) x = std::max<int>(avoid.right, avoid.left) - w;
            if (y + h > work.bottom && avoid.top - apart - h >= work.top) y = avoid.top - apart - h;
        }
        x = std::clamp<int>(x, work.left, std::max<int>(work.left, work.right - w));
        y = std::clamp<int>(y, work.top, std::max<int>(work.top, work.bottom - h));
        const int margin = px(glass::menuShadow);
        const RECT bounds{x - margin, y - margin, x + w + margin, y + h + margin};
        if (!create({.exStyle = WS_EX_TOOLWINDOW | WS_EX_TOPMOST, .owner = owner, .bounds = bounds, .glassMargin = glass::menuShadow, .activates = false})) return false;
        paintNow();
        SetWindowPos(hwnd(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return true;
    }

    const std::vector<MenuItem>& items() const { return items_; }
    int hot() const { return hot_; }
    int opened() const { return opened_; }
    void setOpened(int i) { opened_ = i; }
    void setHot(int i) {
        if (i == hot_) return;
        hot_ = i;
        invalidate();
    }
    bool selectable(int i) const { return i >= 0 && i < static_cast<int>(items_.size()) && !items_[i].separator; }
    bool usable(int i) const { return selectable(i) && items_[i].enabled; }

    bool contains(POINT screen) const {
        const RECT r = toScreen(box());
        return PtInRect(&r, screen) != FALSE;
    }
    int itemAt(POINT screen) const {
        const Rect list = listArea();
        const Point p = toDips(screen);
        if (!contains(screen) || p.y < list.y || p.y >= list.bottom()) return -1;
        const float y = p.y - list.y + scroll_;
        const int i = static_cast<int>(std::upper_bound(tops_.begin(), tops_.end(), y) - tops_.begin()) - 1;
        return selectable(i) ? i : -1;
    }
    RECT itemRect(int i) const {
        const Rect list = listArea();
        return toScreen({box().x, list.y + tops_[i] - scroll_, box().w, kItem});
    }
    void reveal(int i) {
        const float h = listArea().h;
        if (tops_[i] < scroll_) scrollBy(tops_[i] - scroll_);
        else if (tops_[i + 1] > scroll_ + h) scrollBy(tops_[i + 1] - scroll_ - h);
    }
    bool scrollBy(float dy) {
        const float to = std::clamp(scroll_ + dy, 0.0f, maxScroll());
        if (to == scroll_) return false;
        scroll_ = to;
        invalidate();
        return true;
    }
    // -1 / +1 over the strip that scrolls up / down, else 0.
    int stripAt(POINT screen) const {
        if (maxScroll() <= 0 || !contains(screen)) return 0;
        const Rect list = listArea();
        const float y = toDips(screen).y;
        return y < list.y ? -1 : y >= list.bottom() ? 1 : 0;
    }

protected:
    void onPaint(Painter& p, Size) override {
        const Rect b = box(), list = listArea();
        p.pushClip(list);
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            const float y = list.y + tops_[i] - scroll_;
            if (y < list.bottom() && y + kItem > list.y) paintItem(p, i, {b.x + kPad, y, b.w - 2 * kPad, tops_[i + 1] - tops_[i]});
        }
        p.popClip();
        if (maxScroll() <= 0) return;
        paintStrip(p, {b.x, b.y, b.w, list.y - b.y}, true, scroll_ > 0);
        paintStrip(p, {b.x, list.bottom(), b.w, b.bottom() - list.bottom()}, false, scroll_ < maxScroll());
    }

private:
    Rect box() const {
        const Size s = size();
        return Rect{0, 0, s.w, s.h}.inset(glass::menuShadow, glass::menuShadow);
    }
    bool clipped() const { return box().h + 1 < tops_.back() + 2 * kPad; }
    Rect listArea() const { return box().inset(0, clipped() ? kScrollStrip : std::round(kPad * scale()) / scale()); }
    float maxScroll() const { return clipped() ? tops_.back() - listArea().h : 0; }
    Point toDips(POINT screen) const {
        ScreenToClient(hwnd(), &screen);
        return {screen.x / scale(), screen.y / scale()};
    }
    void paintStrip(Painter& p, Rect r, bool up, bool active) const {
        const float x = r.x + r.w / 2, y = r.y + r.h / 2, d = up ? 1.0f : -1.0f;
        const Color c = active ? theme::glyph : theme::glyphDisabled;
        p.line({x - 4, y + 2 * d}, {x, y - 2 * d}, c, 1.5f);
        p.line({x, y - 2 * d}, {x + 4, y + 2 * d}, c, 1.5f);
    }
    void paintItem(Painter& p, int i, Rect r) const {
        const MenuItem& item = items_[i];
        if (item.separator) {
            p.line({r.x + 8, r.y + r.h / 2}, {r.right() - 8, r.y + r.h / 2}, theme::hairlineStrong);
            return;
        }
        const bool lit = item.enabled && (i == hot_ || (hot_ < 0 && i == opened_));
        if (lit) p.fillRounded(r, theme::controlRadius, theme::accent);
        const Color ink = !item.enabled ? theme::textDisabled : lit ? theme::onAccent : theme::text;
        const Rect line{r.x + kCheck, r.y, r.w - kCheck - kRight, r.h};
        const bool parent = !item.children.empty();
        if (item.checked) p.icon(Icon::Check, Rect{r.x + 6, r.y, 12, r.h}.centered(12, 12), ink);
        p.text(item.text, {line.x, line.y, line.w - (parent || !item.shortcut.empty() ? tail_ : 0), line.h}, TextStyle::Body, ink);
        if (parent) p.icon(Icon::ChevronRight, Rect{r.right() - kArrow - 8, r.y, kArrow, r.h}.centered(10, 10), ink);
        else if (!item.shortcut.empty()) p.text(item.shortcut, line, TextStyle::Body, item.enabled && !lit ? theme::textQuiet : ink, Align::Right);
    }

    const std::vector<MenuItem>& items_;
    std::vector<float> tops_;                     // item positions, then the total height
    float width_ = 0, tail_ = 0, scroll_ = 0;     // tail: the gap and the column of shortcuts and arrows
    int hot_ = -1, opened_ = -1;                  // under the pointer or keyboard; whose submenu is open
};

class MenuTracker {
public:
    MenuTracker(HWND owner, std::function<int(POINT)> neighbour) : owner_(owner), neighbour_(std::move(neighbour)) {}

    MenuResult run(const std::vector<MenuItem>& items, const RECT& avoid, int minWidthPx) {
        GetCursorPos(&pointer_);
        openedAt_ = pointer_;
        levels_.push_back(std::make_unique<MenuWindow>(items));
        if (!levels_[0]->open(owner_, avoid, false, minWidthPx)) return {};
        MSG msg;
        while (!done_) {
            const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
            if (got <= 0) {
                if (got == 0) PostQuitMessage(static_cast<int>(msg.wParam));
                break;
            }
            if (!handle(msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (!IsWindow(owner_)) done_ = true;
        }
        while (!levels_.empty()) levels_.pop_back();
        return result_;
    }
    void cancel() {
        done_ = true;
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    }

private:
    bool handle(const MSG& msg) {
        const UINT m = msg.message;
        if (m == WM_TIMER) return timer(msg);
        if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) {
            key(msg.wParam);
            return true;
        }
        if (m == WM_CHAR || m == WM_SYSCHAR) return true;
        if (m == WM_MOUSELEAVE || m == WM_NCMOUSELEAVE) return false;
        if (m == WM_MOUSEWHEEL) {
            if (const int level = levelAt(msg.pt); level >= 0)
                levels_[level]->scrollBy(-static_cast<float>(GET_WHEEL_DELTA_WPARAM(msg.wParam)) / WHEEL_DELTA * 3 * kItem);
            return true;
        }
        if (m == WM_MOUSEMOVE || m == WM_NCMOUSEMOVE) {
            move(msg.pt);
            return true;
        }
        switch (m) {
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_NCLBUTTONUP: case WM_NCRBUTTONUP:
            release(msg.pt);
            return true;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_NCMBUTTONDOWN: case WM_NCLBUTTONDBLCLK: case WM_NCRBUTTONDBLCLK:
            if (levelAt(msg.pt) < 0) done_ = true;                  // the click only closes the menu
            else armed_ = true;
            return true;
        }
        return false;
    }

    int levelAt(POINT p) const {
        for (int i = static_cast<int>(levels_.size()) - 1; i >= 0; --i)
            if (levels_[i]->contains(p)) return i;
        return -1;
    }
    MenuWindow& top() { return *levels_.back(); }

    void closeBelow(int level) {                  // keeps levels 0..level
        while (static_cast<int>(levels_.size()) > level + 1) levels_.pop_back();
        levels_[level]->setOpened(-1);
    }
    void openSubmenu(int level, int item) {
        if (levels_[level]->opened() == item) return;
        closeBelow(level);
        const MenuItem& parent = levels_[level]->items()[item];
        if (parent.children.empty() || !parent.enabled) return;
        auto child = std::make_unique<MenuWindow>(parent.children);
        if (!child->open(levels_[level]->hwnd(), levels_[level]->itemRect(item), true, 0)) return;
        levels_[level]->setOpened(item);
        levels_.push_back(std::move(child));
    }

    void move(POINT p) {
        if (p.x == pointer_.x && p.y == pointer_.y) return;         // sent when windows appear; the keyboard keeps its selection
        pointer_ = p;
        if (std::abs(p.x - openedAt_.x) + std::abs(p.y - openedAt_.y) > GetSystemMetrics(SM_CXDRAG) + 2) armed_ = true;
        const int level = levelAt(p);
        if (level < 0) {
            if (const int step = neighbour_ ? neighbour_(p) : 0) finish({0, step});
            else top().setHot(-1);
            return;
        }
        MenuWindow& menu = *levels_[level];
        for (int i = 0; i < level; ++i) levels_[i]->setHot(levels_[i]->opened());
        for (int i = level + 1; i < static_cast<int>(levels_.size()); ++i) levels_[i]->setHot(-1);
        const int item = menu.itemAt(p);
        if (menu.stripAt(p)) SetTimer(menu.hwnd(), kScrollTimer, kScrollMs, nullptr);
        if (item == menu.hot()) return;
        menu.setHot(item);
        hoverLevel_ = level;
        SetTimer(levels_[0]->hwnd(), kHoverTimer, kSubmenuMs, nullptr);
    }

    bool timer(const MSG& msg) {
        for (const auto& menu : levels_) {
            if (msg.hwnd != menu->hwnd()) continue;
            if (msg.wParam == kScrollTimer) {
                const int step = menu->stripAt(pointer_);
                if (!step || !menu->scrollBy(step * 5.0f)) KillTimer(msg.hwnd, kScrollTimer);
                return true;
            }
            if (msg.wParam != kHoverTimer) return false;
            KillTimer(msg.hwnd, kHoverTimer);
            if (hoverLevel_ >= static_cast<int>(levels_.size())) return true;
            const int item = levels_[hoverLevel_]->hot();
            if (item >= 0) openSubmenu(hoverLevel_, item);          // also closes another item's submenu
            return true;
        }
        return false;
    }

    void release(POINT p) {
        const int level = levelAt(p);
        if (level < 0 || !armed_) return;                           // the release of the click that opened the menu
        choose(level, levels_[level]->itemAt(p));
    }

    void choose(int level, int item) {
        if (!levels_[level]->usable(item)) return;
        if (levels_[level]->items()[item].children.empty()) return finish({levels_[level]->items()[item].id, 0});
        openSubmenu(level, item);
    }

    void key(WPARAM vk) {
        MenuWindow& menu = top();
        const int level = static_cast<int>(levels_.size()) - 1, count = static_cast<int>(menu.items().size());
        switch (vk) {
        case VK_UP: step(menu.hot() < 0 ? count : menu.hot(), -1); return;
        case VK_DOWN: step(menu.hot(), 1); return;
        case VK_HOME: step(-1, 1); return;
        case VK_END: step(count, -1); return;
        case VK_LEFT:
            if (level > 0) closeTop();
            else if (neighbour_) finish({0, -1});
            return;
        case VK_RIGHT:
            if (menu.usable(menu.hot()) && !menu.items()[menu.hot()].children.empty()) enter(level, menu.hot());
            else if (neighbour_) finish({0, 1});
            return;
        case VK_RETURN: case VK_SPACE:
            if (menu.usable(menu.hot()) && !menu.items()[menu.hot()].children.empty()) enter(level, menu.hot());
            else if (menu.hot() >= 0) choose(level, menu.hot());
            return;
        case VK_ESCAPE:
            if (level > 0) closeTop();
            else done_ = true;
            return;
        case VK_MENU: case VK_F10:
            done_ = true;
            return;
        default:
            letter(level, static_cast<wchar_t>(vk));
        }
    }
    void step(int from, int direction) {
        MenuWindow& menu = top();
        const int count = static_cast<int>(menu.items().size());
        for (int n = 0, i = from; n < count; ++n) {
            i = (i + direction + count) % count;
            if (!menu.selectable(i)) continue;
            menu.setHot(i);
            menu.reveal(i);
            return;
        }
    }
    void enter(int level, int item) {
        openSubmenu(level, item);
        if (static_cast<int>(levels_.size()) == level + 2) step(-1, 1);
    }
    void closeTop() {
        const int level = static_cast<int>(levels_.size()) - 2, item = levels_[level]->opened();
        closeBelow(level);
        levels_[level]->setHot(item);
    }
    void letter(int level, wchar_t c) {
        if (!std::iswalnum(c)) return;
        MenuWindow& menu = top();
        const int count = static_cast<int>(menu.items().size());
        int found = -1, matches = 0;
        for (int n = 1; n <= count; ++n) {
            const int i = (menu.hot() + n + count) % count;
            if (!menu.usable(i) || menu.items()[i].text.empty() || std::towupper(menu.items()[i].text[0]) != c) continue;
            if (!matches++) found = i;
        }
        if (!matches) return;
        menu.setHot(found);
        menu.reveal(found);
        if (matches > 1) return;
        if (menu.items()[found].children.empty()) choose(level, found);
        else enter(level, found);
    }

    void finish(MenuResult result) {
        result_ = result;
        done_ = true;
    }

    HWND owner_;
    std::function<int(POINT)> neighbour_;
    std::vector<std::unique_ptr<MenuWindow>> levels_;
    POINT pointer_{}, openedAt_{};
    int hoverLevel_ = 0;
    bool armed_ = false, done_ = false;           // armed: a release may choose
    MenuResult result_;
};

MenuTracker* g_tracker = nullptr;

}  // namespace

MenuResult trackMenuBeside(HWND owner, RECT avoid, const std::vector<MenuItem>& items, std::function<int(POINT)> neighbour, int minWidthPx) {
    if (g_tracker || items.empty() || !initGraphics()) return {};
    hideTooltip();
    if (GetCapture()) ReleaseCapture();
    ++g_shown;
    MenuTracker tracker(GetAncestor(owner, GA_ROOT), std::move(neighbour));
    g_tracker = &tracker;
    const MenuResult result = tracker.run(items, avoid, minWidthPx);
    g_tracker = nullptr;
    return result;
}

MenuResult trackMenu(HWND owner, POINT screen, const std::vector<MenuItem>& items, std::function<int(POINT)> neighbour, int minWidthPx) {
    return trackMenuBeside(owner, {screen.x, screen.y, screen.x, screen.y}, items, std::move(neighbour), minWidthPx);
}

bool menuOpen() { return g_tracker != nullptr; }
void dismissMenus() { if (g_tracker) g_tracker->cancel(); }
unsigned menusShown() { return g_shown; }

}  // namespace ui
