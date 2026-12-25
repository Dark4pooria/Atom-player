#include <algorithm>
#include <cmath>
#include <vector>
#include "ui/internal.h"

namespace ui {
namespace {

// Named by winnt.h, which only declares them. The first one is Windows 11 24H2 and later, there also for a PC without a battery.
constexpr GUID kEnergySaverStatus{0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};
constexpr GUID kPowerSavingStatus{0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};

struct State {
    std::optional<GlassConditions> known, pretended;
    std::optional<bool> forced;
    std::optional<bool> saver, olderSaver;        // what Windows has told us
    std::vector<std::pair<HWND, HPOWERNOTIFY>> watches;
};

State& state() {
    static State s;
    return s;
}

bool transparencyEffects() {
    DWORD on = 1, size = sizeof on;               // no such value: on
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &on, &size);
    return on != 0;
}

bool highContrast() {
    HIGHCONTRASTW contrast{sizeof contrast};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

bool energySaver() {
    const State& s = state();
    if (s.saver || s.olderSaver) return s.saver.value_or(false) || s.olderSaver.value_or(false);
    SYSTEM_POWER_STATUS power{};                  // until the first message is there
    return GetSystemPowerStatus(&power) && power.SystemStatusFlag == 1;
}

GlassConditions read() {
    static const bool blurWorks = gaussianBlur() != nullptr;
    return {transparencyEffects(), highContrast(), energySaver(), GetSystemMetrics(SM_REMOTESESSION) != 0, blurWorks};
}

}  // namespace

GlassConditions glassConditions() {
    State& s = state();
    if (s.pretended) return *s.pretended;
    if (!s.known) s.known = read();
    return *s.known;
}

bool glassBlurs() {
    const GlassConditions c = glassConditions();
    return c.blurWorks && state().forced.value_or(glassAllowed(c));
}

void forceGlass(std::optional<bool> on) {
    state().forced = on;
    refreshGlass();
}

void pretendGlass(std::optional<GlassConditions> conditions) { state().pretended = conditions; }

void noteGlassMessage(UINT msg, WPARAM w, LPARAM l) {
    State& s = state();
    switch (msg) {
    case WM_POWERBROADCAST: {
        const auto* setting = reinterpret_cast<const POWERBROADCAST_SETTING*>(l);
        if (w != PBT_POWERSETTINGCHANGE || !setting || setting->DataLength < sizeof(DWORD)) return;
        const bool on = *reinterpret_cast<const DWORD*>(setting->Data) != 0;
        if (setting->PowerSetting == kEnergySaverStatus) s.saver = on;
        else if (setting->PowerSetting == kPowerSavingStatus) s.olderSaver = on;
        else return;
        break;
    }
    case WM_SETTINGCHANGE: case WM_THEMECHANGED: case WM_DISPLAYCHANGE: break;
    default: return;
    }
    if (!s.known && !s.pretended) return;         // nobody has asked yet
    s.known = read();
    refreshGlass();
}

void watchEnergySaver(HWND hwnd) {
    for (const GUID& what : {kEnergySaverStatus, kPowerSavingStatus})         // Windows that lacks one never sends it
        if (const HPOWERNOTIFY watch = RegisterPowerSettingNotification(hwnd, &what, DEVICE_NOTIFY_WINDOW_HANDLE)) state().watches.push_back({hwnd, watch});
}

void unwatchEnergySaver(HWND hwnd) {
    std::erase_if(state().watches, [hwnd](const auto& watch) {
        if (watch.first != hwnd) return false;
        UnregisterPowerSettingNotification(watch.second);
        return true;
    });
}

// ---- drawing ---------------------------------------------------------------------------------------------------

RECT glassBox(Rect box, float scale) {
    const auto px = [scale](float v) { return static_cast<LONG>(std::floor(v * scale + 0.5f)); };
    return {px(box.x), px(box.y), px(box.right()), px(box.bottom())};
}

namespace {

// The light that the box takes away around it: a soft edge along each axis, multiplied. Under the glass nothing: it would
// darken what shines through.
void paintShadow(Canvas& canvas, Rect box, float reach) {
    using glass::radius;
    const float s = canvas.scale();
    const Rect clip = canvas.area();
    const float inside = radius * 0.3f + 1;       // this far in, the round corners are behind us
    const Rect full = box.inset(inside, inside);
    if (clip.x >= full.x && clip.y >= full.y && clip.right() <= full.right() && clip.bottom() <= full.bottom()) return;
    const auto down = [s](float v) { return static_cast<int>(std::floor(v * s)); };
    const auto up = [s](float v) { return static_cast<int>(std::ceil(v * s)); };
    const int left = down(std::max(clip.x, box.x - reach)), top = down(std::max(clip.y, box.y - reach));
    const int width = up(std::min(clip.right(), box.right() + reach)) - left, height = up(std::min(clip.bottom(), box.bottom() + reach)) - top;
    if (width <= 0 || height <= 0) return;

    // It is cast from above: smaller than the box, a little lower, gone where `reach` ends.
    const float sigma = reach / 3 * s, shrink = reach / 8 * s, drop = reach / 4 * s;
    const RECT px = glassBox(box, s);
    const auto along = [sigma](int from, int count, float a, float b) {
        std::vector<float> values(count);
        const float width = sigma * std::sqrt(2.0f);
        for (int i = 0; i < count; ++i) {
            const float at = from + i + 0.5f;
            values[i] = 0.5f * (std::erf((at - a) / width) - std::erf((at - b) / width));
        }
        return values;
    };
    const std::vector<float> across = along(left, width, px.left + shrink, px.right - shrink);
    const std::vector<float> downward = along(top, height, px.top + shrink + drop, px.bottom - shrink + drop);
    const float r = radius * s, middleX = (px.left + px.right) / 2.0f, middleY = (px.top + px.bottom) / 2.0f;
    const float halfX = (px.right - px.left) / 2.0f - r, halfY = (px.bottom - px.top) / 2.0f - r;
    std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        const float dark = downward[y] * glass::shadowOpacity * 255, dy = std::abs(top + y + 0.5f - middleY) - halfY;
        uint32_t* row = &pixels[static_cast<size_t>(y) * width];
        for (int x = 0; x < width; ++x) {
            const float dx = std::abs(left + x + 0.5f - middleX) - halfX;
            float outside = 1;                    // 0 below the box, in between on its edge
            if (dx < r + 1 && dy < r + 1) {
                const float distance = dx > 0 && dy > 0 ? std::sqrt(dx * dx + dy * dy) - r : std::max(dx, dy) - r;
                outside = std::clamp(distance + 0.5f, 0.0f, 1.0f);
            }
            row[x] = static_cast<uint32_t>(dark * across[x] * outside + 0.5f) << 24;
        }
    }
    ComPtr<ID2D1Bitmap> bitmap;
    const auto properties = D2D1::BitmapProperties({DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED});
    if (FAILED(canvas.raw()->CreateBitmap({static_cast<UINT32>(width), static_cast<UINT32>(height)}, pixels.data(), width * 4, properties, &bitmap))) return;
    canvas.raw()->DrawBitmap(bitmap.Get(), D2D1::RectF(left / s, top / s, (left + width) / s, (top + height) / s), 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
}

}  // namespace

void paintGlass(Painter& p, Rect box, float shadow, bool blurred) {
    if (shadow > 0) paintShadow(static_cast<Canvas&>(p), box, shadow);        // whatever paints a window is a Canvas
    p.fillRounded(box, glass::radius, blurred ? glass::tint : glass::solid);
    p.strokeRounded(box, glass::radius, glass::edge);
}

}  // namespace ui
