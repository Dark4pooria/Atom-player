// Shows every control in every state. Never takes the focus.
//   ui_gallery                        interactive, until closed
//   ui_gallery --shot <file.png>      saves the window, a menu, a panel and a time bubble next to <file>, then exits
//   ui_gallery --test [name]          behaviour checks with synthetic input on hidden windows
//   ui_gallery --measure              start-up time, scrolling cost, memory and idle CPU
//   --scale <1.5>                     overrides the monitor's scale
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include "check.h"
#include "ui/internal.h"
#include "ui/panel.h"
#include "ui/widgets.h"
#include <dwmapi.h>
#include <psapi.h>
#include <wincodec.h>
#include <wrl/implements.h>
#pragma comment(lib, "windowscodecs.lib")

using namespace ui;

namespace {

// ---- screenshots -----------------------------------------------------------------------------------------------

struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;                 // 0xAARRGGBB, premultiplied
    uint32_t at(int x, int y) const { return pixels[static_cast<size_t>(y) * w + x] & 0xFFFFFF; }
};

Picture capture(HWND hwnd) {
    RECT r;
    GetWindowRect(hwnd, &r);
    Picture picture{r.right - r.left, r.bottom - r.top, {}};
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), picture.w, -picture.h, 1, 32, BI_RGB}};
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ before = SelectObject(dc, bitmap);
    DwmFlush();
    PrintWindow(hwnd, dc, 2 /* PW_RENDERFULLCONTENT */);
    GdiFlush();
    picture.pixels.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + static_cast<size_t>(picture.w) * picture.h);
    SelectObject(dc, before);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return picture;
}

bool save(const Picture& picture, const std::wstring& path) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    std::vector<uint32_t> opaque = picture.pixels;
    for (uint32_t& p : opaque) p |= 0xFF000000;
    const UINT stride = picture.w * 4;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
           SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
           SUCCEEDED(frame->SetSize(picture.w, picture.h)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
           SUCCEEDED(frame->WritePixels(picture.h, stride, stride * picture.h, reinterpret_cast<BYTE*>(opaque.data()))) &&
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

// ---- the gallery -----------------------------------------------------------------------------------------------

struct Tracks : ListView::Model {
    size_t rows = 100000;
    size_t count() const override { return rows; }
    void paintRow(Painter& p, size_t row, Rect r, bool selected, bool) override {
        const Color ink = selected ? theme::glyphOn : theme::text;
        if (row == 1) p.icon(Icon::Play, Rect{r.x + 6, r.y, 14, r.h}.centered(12, 12), ink);
        p.text(L"Holiday film, part " + std::to_wstring(row + 1) + L".mkv", {r.x + 26, r.y, r.w - 100, r.h}, TextStyle::Body, ink);
        p.text(L"1:0" + std::to_wstring(row % 10) + L":42", {r.right() - 76, r.y, 60, r.h}, TextStyle::Time, selected ? theme::text : theme::textSecondary, Align::Right);
    }
};

std::vector<MenuItem> sampleMenu() {
    return {
        {.id = 1, .text = L"Open files\u2026", .shortcut = L"Ctrl+O"},
        {.id = 2, .text = L"Open folder\u2026", .shortcut = L"Ctrl+Shift+O"},
        MenuItem::line(),
        {.id = 3, .text = L"Repeat the playlist", .shortcut = L"R", .checked = true},
        {.id = 4, .text = L"Aspect ratio", .children = {{.id = 41, .text = L"Default", .checked = true}, {.id = 42, .text = L"16:9"}, {.id = 43, .text = L"4:3"},
                                                        MenuItem::line(), {.id = 44, .text = L"2.35:1"}}},
        {.id = 5, .text = L"Clear the loop", .enabled = false},
        MenuItem::line(),
        {.id = 6, .text = L"Exit", .shortcut = L"Alt+F4"},
    };
}

std::vector<ButtonGroup::Item> transport() {
    return {{.id = 1, .icon = Icon::Previous, .tooltip = L"Previous", .width = 28}, {.id = 2, .icon = Icon::Play, .tooltip = L"Play", .width = 28},
            {.id = 3, .icon = Icon::Next, .tooltip = L"Next", .width = 28}};
}

MouseEvent at(Widget* w, float dx = 0.5f, float dy = 0.5f) {
    MouseEvent e;
    e.pos = {w->bounds().x + dx * w->bounds().w, w->bounds().y + dy * w->bounds().h};
    e.left = true;
    return e;
}

class EqualizerPanel : public Panel {
public:
    bool open(HWND owner) {
        if (!createPanel(owner, L"Audio Effects", {404, 268})) return false;
        const Rect c = content();
        auto* tabs = root().emplace<Tabs>(std::vector<std::wstring>{L"Boost", L"Equalizer"});
        tabs->setBounds({c.x + (c.w - tabs->preferredWidth()) / 2, c.y + 12, tabs->preferredWidth(), 22});
        tabs->select(1);
        root().emplace<Checkbox>(L"Enable", true)->setBounds({c.x + 20, c.y + 46, 90, 20});
        auto* presets = root().emplace<Dropdown>();
        presets->setItems({L"Flat", L"Rock", L"Classical"}, 0);
        presets->setBounds({c.x + 222, c.y + 46, 162, 21});
        const wchar_t* names[] = {L"Preamp", L"60", L"170", L"310", L"600", L"1K", L"3K", L"6K", L"12K", L"14K", L"16K"};
        const double gains[] = {4, 6, 4, 1, -2, -4, -2, 1, 4, 6, 7};
        for (int i = 0; i < 11; ++i) {
            const float x = c.x + (i ? 88 + 29 * (i - 1) : 20);
            auto* band = root().emplace<Slider>(-20, 20, 0, 1, true);
            band->notch = 0;
            band->setValue(gains[i]);
            band->valueText = [](double v) { return std::to_wstring(std::lround(v)) + L" dB"; };
            band->setBounds({x, c.y + 84, 26, 120});
            root().emplace<Label>(names[i], TextStyle::Small, theme::textSecondary, Align::Center)->setBounds({x - 12, c.y + 210, 50, 16});
        }
        const std::pair<const wchar_t*, float> scaleMarks[] = {{L"+20", 84.0f}, {L"0 dB", 136.0f}, {L"\u221220", 188.0f}};
        for (const auto& [text, y] : scaleMarks)
            root().emplace<Label>(text, TextStyle::Small, theme::textDisabled)->setBounds({c.x + 50, c.y + y, 34, 16});
        root().emplace<PushButton>(L"Reset")->setBounds({c.x + 310, c.y + 236, 74, 22});
        return true;
    }
};

class Gallery : public Window {
public:
    static constexpr Size kSize{980, 720};

    bool open(POINT px) {
        const float s = monitorScale(px);
        const RECT bounds{px.x, px.y, px.x + std::lround(kSize.w * s), px.y + std::lround(kSize.h * s)};
        if (!create({.title = L"Atom Player UI gallery", .style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_SYSMENU, .bounds = bounds})) return false;
        SetWindowPos(hwnd(), nullptr, 0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);   // creation limits it to the screen
        build();
        paintNow();
        SetWindowPos(hwnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW | SWP_NOACTIVATE);
        return true;
    }
    ListView* list = nullptr;
    Timeline* timeline = nullptr;
    SearchField *search = nullptr, *focused = nullptr;
    EqualizerPanel panel;
    bool quitWhenClosed = true;

protected:
    void onPaint(Painter& p, Size size) override {
        paintTitleBar(p, size);
        p.fill({0, 28, size.w, 24}, rgb(0x242424));
        p.line({0, 51.5f}, {size.w, 51.5f}, theme::divider);
        float x = 8;
        for (const wchar_t* name : {L"File", L"Playback", L"Audio", L"Video", L"Subtitles", L"View", L"Help"}) {
            const float w = measureText(name, TextStyle::Body) + 18;
            p.text(name, {x, 28, w, 23}, TextStyle::Body, theme::text, Align::Center);
            x += w;
        }
        paintSidebar(p, {0, 52, 220, size.h - 52 - 36});
        p.gradient({220, 52, size.w - 220, 24}, 0, rgb(0x3A3A3A), rgb(0x2A2A2A));
        p.line({220, 75.5f}, {size.w, 75.5f}, theme::divider);
        p.text(L"Playlist", {230, 52, 200, 24}, TextStyle::BodyStrong, theme::text);
        p.fill({220, 268, size.w - 220, size.h - 268 - 36}, theme::panel);
        p.line({220, 268.5f}, {size.w, 268.5f}, theme::divider);
        paintIcons(p, {236, 538});
        const Rect bar{0, size.h - 36, size.w, 36};
        p.gradient(bar, 0, theme::barTop, theme::barBottom);
        p.line({0, bar.y + 0.5f}, {size.w, bar.y + 0.5f}, theme::barHighlight);
        p.line({0, bar.y - 0.5f}, {size.w, bar.y - 0.5f}, theme::divider);
    }
    void onLayout(Size size) override {
        if (!list) return;
        list->setBounds({220, 76, size.w - 220, 192});
        search->setBounds({size.w - 168, 54.5f, 160, 19});
        const float y = size.h - 29;
        float x = 8;
        for (ButtonGroup* g : bar_) {
            g->setBounds({x, y, g->preferredWidth(), 22});
            x += g->preferredWidth() + 8;
        }
        bar_.back()->setBounds({size.w - 8 - bar_.back()->preferredWidth(), y, bar_.back()->preferredWidth(), 22});
        x -= bar_.back()->preferredWidth() + 8;
        elapsed_->setBounds({x, y, 44, 22});
        const float right = bar_.back()->bounds().x;
        volume_->setBounds({right - 96, y, 84, 22});
        speaker_->setBounds({right - 120, y, 22, 22});
        remaining_->setBounds({right - 170, y, 48, 22});
        timeline->setBounds({x + 50, y, right - 176 - x - 50, 22});
    }
    std::optional<LRESULT> onMessage(UINT msg, WPARAM w, LPARAM l) override {
        switch (msg) {
        case WM_NCCALCSIZE: return 0;
        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {1 << 14, 1 << 14};   // --scale may exceed the screen
            return 0;
        case WM_NCHITTEST: {
            POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
            ScreenToClient(hwnd(), &p);
            const float x = p.x / scale(), y = p.y / scale();
            const bool right = x > size().w - 6, bottom = y > size().h - 6;
            if (right || bottom) return right && bottom ? HTBOTTOMRIGHT : right ? HTRIGHT : HTBOTTOM;
            return y < 28 && x > 70 ? HTCAPTION : HTCLIENT;
        }
        case WM_KEYDOWN:
            if (!search->onKey(w, GetKeyState(VK_CONTROL) < 0)) list->onKey(w, GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0);
            return 0;
        case WM_CHAR:
            search->onChar(static_cast<wchar_t>(w));
            return 0;
        case WM_DESTROY:
            if (quitWhenClosed) PostQuitMessage(0);
            return 0;
        }
        return std::nullopt;
    }

private:
    static void paintTitleBar(Painter& p, Size size) {
        p.gradient({0, 0, size.w, 28}, 0, theme::titleTop, theme::titleBottom);
        p.line({0, 0.5f}, {size.w, 0.5f}, theme::titleHighlight);
        const Color lights[] = {theme::close, theme::minimize, theme::zoom};
        const Icon glyphs[] = {Icon::Close, Icon::Minus, Icon::Plus};
        for (int i = 0; i < 3; ++i) {
            const Point c{16.0f + 20 * i, 14};
            p.circle(c, 6, lights[i]);
            p.icon(glyphs[i], {c.x - 4, c.y - 4, 8, 8}, {0, 0, 0, 0.55f});
        }
        p.text(L"Holiday film, part 2.mkv", {0, 0, size.w, 28}, TextStyle::Title, theme::text, Align::Center);
    }
    static void paintSidebar(Painter& p, Rect r) {
        p.fill(r, theme::sidebar);
        p.line({r.right() - 0.5f, r.y}, {r.right() - 0.5f, r.bottom()}, theme::divider);
        struct Row { const wchar_t* text; std::optional<Icon> icon; bool on = false; };
        const Row rows[] = {{L"LIBRARY", {}}, {L"Playlist", Icon::PlaylistFile, true}, {L"MY COMPUTER", {}}, {L"Videos", Icon::Film}, {L"Music", Icon::Music}, {L"Downloads", Icon::Download}};
        float y = r.y + 8;
        for (const Row& row : rows) {
            if (!row.icon) {
                if (y > r.y + 10) y += 8;
                p.text(row.text, {r.x + 10, y, r.w, 20}, TextStyle::Heading, theme::textQuiet);
                y += 20;
                continue;
            }
            const Rect line{r.x, y, r.w - 1, 24};
            if (row.on) p.fill(line, theme::selection);
            p.icon(*row.icon, {r.x + 20, y + 4, 16, 16}, row.on ? theme::glyphOn : theme::glyph);
            p.text(row.text, {r.x + 43, y, 120, 24}, TextStyle::Body, row.on ? theme::glyphOn : theme::text);
            if (row.on) {
                p.fillRounded({r.right() - 40, y + 5, 30, 14}, 7, theme::glyph);
                p.text(L"12", {r.right() - 40, y + 5, 30, 14}, TextStyle::Heading, rgb(0x303030), Align::Center);
            }
            y += 24;
        }
        const Rect drop{r.x + 60, r.bottom() - 220, 100, 100};
        p.strokeRounded(drop, 16, theme::dropOutline, 2.5f, true);
        p.icon(Icon::ArrowDown, drop.inset(16, 16), theme::dropOutline);
        p.text(L"Drop media here", {r.x, drop.bottom() + 12, r.w, 26}, TextStyle::Large, theme::textSecondary, Align::Center);
    }
    static void paintIcons(Painter& p, Point at) {
        float y = at.y;
        for (const float box : {12.0f, 16.0f, 20.0f, 24.0f}) {
            for (int i = 0; i <= static_cast<int>(Icon::Warning); ++i)
                p.icon(static_cast<Icon>(i), Rect{at.x + (i % 35) * 20.4f, y, 20.4f, box + 6}.centered(box, box), theme::glyph);
            y += box + 8;
        }
    }

    template <class T> T* place(T* w, Rect r) { w->setBounds(r); return w; }
    void caption(const wchar_t* text, float y) { place(root().emplace<Label>(text, TextStyle::Small, theme::textSecondary), {236, y, 90, 22}); }

    void build() {
        list = root().emplace<ListView>();
        list->model = &tracks_;
        list->reorderable = true;
        list->modelChanged();
        list->setSelection({3, 4});
        list->onContextMenu = [this](std::vector<size_t>, POINT p) { trackMenu(hwnd(), p, sampleMenu()); };
        search = root().emplace<SearchField>();

        buildStates();

        for (int i = 0; i < 4; ++i) bar_.push_back(root().emplace<ButtonGroup>());
        bar_[0]->setItems(transport());
        bar_[1]->setItems({{.id = 4, .icon = Icon::Stop, .tooltip = L"Stop", .width = 28}});
        bar_[2]->setItems({{.id = 5, .icon = Icon::List, .tooltip = L"Playlist", .on = true, .width = 28}, {.id = 6, .icon = Icon::Repeat, .tooltip = L"Repeat", .width = 28},
                           {.id = 7, .text = L"A-B", .tooltip = L"Repeat a section", .width = 32}});
        bar_[3]->setItems({{.id = 8, .icon = Icon::Sliders, .tooltip = L"Video effects", .width = 28}, {.id = 9, .icon = Icon::FullscreenEnter, .tooltip = L"Full screen", .width = 28}});
        bar_[3]->onClick = [this](int id) { if (id == 8) panel.toggle(); };
        elapsed_ = root().emplace<Label>(L"18:21", TextStyle::Time, theme::text, Align::Center);
        timeline = root().emplace<Timeline>();
        timeline->timeText = [](double f) { const int s = static_cast<int>(f * 3600); return std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60); };
        timeline->setSeekable(true);
        timeline->setValue(0.3);
        timeline->setMarkers(0.22, 0.55);
        remaining_ = root().emplace<Label>(L"\u221241:39", TextStyle::Time, theme::text, Align::Center);
        speaker_ = root().emplace<ButtonGroup>();
        speaker_->flat = true;
        speaker_->setItems({{.id = 10, .icon = Icon::VolumeHigh, .tooltip = L"Mute", .width = 22}});
        volume_ = root().emplace<Slider>(0, 200, 100, 5);
        volume_->notch = 100;
        volume_->valueText = [](double v) { return std::to_wstring(std::lround(v)) + L" %"; };
        panel.open(hwnd());
    }

    void buildStates() {
        // Buttons: normal, hovered, pressed, on, disabled.
        caption(L"Buttons", 280);
        auto* states = place(root().emplace<ButtonGroup>(), {326, 280, 140, 22});
        states->setItems({{.id = 1, .icon = Icon::Previous, .width = 28}, {.id = 2, .icon = Icon::Pause, .width = 28}, {.id = 3, .icon = Icon::RepeatOne, .on = true, .width = 28},
                          {.id = 4, .icon = Icon::Stop, .enabled = false, .width = 28}, {.id = 5, .icon = Icon::Next, .width = 28}});
        states->onMouseMove(at(states, 0.1f));
        auto* pressed = place(root().emplace<ButtonGroup>(), {476, 280, 84, 22});
        pressed->setItems(transport());
        pressed->onMouseDown(at(pressed));
        auto* text = place(root().emplace<ButtonGroup>(), {570, 280, 96, 22});
        text->setItems({{.id = 1, .text = L"A-B", .width = 32}, {.id = 2, .text = L"A-", .width = 32}, {.id = 3, .text = L"A-B", .on = true, .width = 32}});
        auto* flat = place(root().emplace<ButtonGroup>(), {680, 278, 120, 26});
        flat->flat = true;
        flat->setItems({{.id = 1, .icon = Icon::Previous}, {.id = 2, .icon = Icon::Pause}, {.id = 3, .icon = Icon::Next, .on = true}, {.id = 4, .icon = Icon::FullscreenExit, .enabled = false}});
        flat->onMouseMove(at(flat, 0.4f));

        struct Hot : PushButton { explicit Hot(const wchar_t* t) : PushButton(t) { hovered_ = true; } };
        caption(L"Push buttons", 312);
        place(root().emplace<PushButton>(L"Open media\u2026"), {326, 312, 102, 22});
        place(root().emplace<Hot>(L"Hovered"), {436, 312, 80, 22});
        auto* down = place(root().emplace<Hot>(L"Pressed"), {524, 312, 80, 22});
        down->onMouseDown(at(down));
        place(root().emplace<PushButton>(L"Install"), {612, 312, 80, 22})->isDefault = true;
        place(root().emplace<PushButton>(L"Disabled"), {700, 312, 80, 22})->setEnabled(false);

        caption(L"Tabs, lists", 346);
        place(root().emplace<Tabs>(std::vector<std::wstring>{L"Picture", L"Rotate and crop", L"Subtitles"}), {326, 346, 260, 22});
        auto* drop = place(root().emplace<Dropdown>(), {600, 346, 150, 22});
        drop->setItems({L"Default", L"16:9", L"4:3"}, 0);
        auto* empty = place(root().emplace<Dropdown>(), {760, 346, 110, 22});
        empty->placeholder = L"Preset";
        empty->setItems({L"Flat"}, -1);
        auto* off = place(root().emplace<Dropdown>(), {880, 346, 84, 22});
        off->setItems({L"Flat"}, 0);
        off->setEnabled(false);

        caption(L"Checkboxes", 378);
        place(root().emplace<Checkbox>(L"Enable"), {326, 378, 80, 22});
        place(root().emplace<Checkbox>(L"Two passes", true), {410, 378, 100, 22});
        place(root().emplace<Checkbox>(L"Disabled"), {514, 378, 90, 22})->setEnabled(false);
        place(root().emplace<Checkbox>(L"Disabled", true), {604, 378, 90, 22})->setEnabled(false);
        auto* typed = place(root().emplace<SearchField>(), {704, 379, 120, 20});
        typed->setText(L"holiday");
        focused = place(root().emplace<SearchField>(), {834, 379, 130, 20});
        focused->setFocused(true);

        caption(L"Timelines", 410);
        auto* plain = place(root().emplace<Timeline>(), {326, 410, 200, 22});
        plain->setSeekable(true);
        plain->setValue(0.42);
        auto* onlyA = place(root().emplace<Timeline>(), {536, 410, 200, 22});
        onlyA->setSeekable(true);
        onlyA->setValue(0.6);
        onlyA->setMarkers(0.0, std::nullopt);
        onlyA->onMouseMove(at(onlyA, 0.8f));
        place(root().emplace<Timeline>(), {746, 410, 218, 22});                 // nothing loaded

        caption(L"Sliders", 442);
        const double values[] = {0, 60, 100, 160, 200};
        for (int i = 0; i < 5; ++i) {
            auto* s = place(root().emplace<Slider>(0, 200, 100, 5), {326 + 96.0f * i, 442, 86, 22});
            s->notch = 100;
            s->setValue(values[i]);
            s->setEnabled(i != 1);
        }
        caption(L"Progress", 474);
        for (int i = 0; i < 4; ++i) place(root().emplace<ProgressBar>(), {326 + 160.0f * i, 474, 150, 22})->setValue(i / 3.0);

        caption(L"Text", 506);
        const std::pair<const wchar_t*, TextStyle> texts[] = {{L"Body 12", TextStyle::Body}, {L"Strong 12", TextStyle::BodyStrong}, {L"Small 11", TextStyle::Small}, {L"HEADING 11", TextStyle::Heading},
                                                              {L"1:08:42", TextStyle::Time}, {L"Large 17", TextStyle::Large}, {L"Display 22", TextStyle::Display}};
        float x = 326;
        for (const auto& [t, style] : texts) {
            place(root().emplace<Label>(t, style), {x, 504, 120, 26});
            x += measureText(t, style) + 22;
        }
        place(root().emplace<Label>(L"A name that is far too long for its place.mkv", TextStyle::Body), {x, 504, 964 - x, 26});
    }

    Tracks tracks_;
    std::vector<ButtonGroup*> bar_;
    Label *elapsed_ = nullptr, *remaining_ = nullptr;
    ButtonGroup* speaker_ = nullptr;
    Slider* volume_ = nullptr;
};

std::vector<HWND> popups() {                      // our visible tool windows: menus, tooltip, panels
    std::vector<HWND> found;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) -> BOOL {
        if (IsWindowVisible(h) && (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) reinterpret_cast<std::vector<HWND>*>(p)->push_back(h);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

// Opens a menu, runs the keys through it and calls `look` while it is still open.
MenuResult menuWithKeys(HWND owner, POINT where, const std::vector<MenuItem>& items, std::vector<WPARAM> keys, std::function<void()> look = nullptr,
                        std::function<int(POINT)> neighbour = nullptr) {
    static std::vector<WPARAM> script;
    static std::function<void()> finish;
    script = std::move(keys);
    finish = std::move(look);
    SetTimer(nullptr, 0, 30, [](HWND, UINT, UINT_PTR id, DWORD) {
        KillTimer(nullptr, id);
        for (const WPARAM vk : script) PostMessageW(nullptr, WM_KEYDOWN, vk, 0);
        if (finish) SetTimer(nullptr, 0, 60, [](HWND, UINT, UINT_PTR last, DWORD) {
            KillTimer(nullptr, last);
            std::exchange(finish, nullptr)();
            dismissMenus();
        });
    });
    return trackMenu(owner, where, items, std::move(neighbour));
}

int shoot(const std::wstring& file) {
    const std::wstring stem = file.substr(0, file.rfind(L'.'));
    Gallery gallery;
    gallery.quitWhenClosed = false;
    if (!gallery.open({60, 60})) return 1;
    pump(150);
    bool ok = save(capture(gallery.hwnd()), file);

    const RECT line = gallery.toScreen(gallery.timeline->bounds());
    SendMessageW(gallery.hwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(0, 0));
    const Point p = at(gallery.timeline, 0.7f).pos;
    SendMessageW(gallery.hwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(std::lround(p.x * gallery.scale()), std::lround(p.y * gallery.scale())));
    for (const HWND h : popups()) ok &= save(capture(h), stem + L"-bubble.png");
    hideTooltip();

    menuWithKeys(gallery.hwnd(), {line.left, line.top - 500}, sampleMenu(), {VK_DOWN, VK_DOWN, VK_DOWN, VK_DOWN, VK_RIGHT, VK_DOWN}, [&] {
        int n = 0;
        for (const HWND h : popups()) ok &= save(capture(h), stem + (n++ ? L"-menu.png" : L"-submenu.png"));
    });
    gallery.panel.show();
    pump(250);
    ok &= save(capture(gallery.panel.hwnd()), stem + L"-panel.png");
    std::printf("%s at %.0f %%\n", ok ? "saved" : "could not save", gallery.scale() * 100);
    return !ok;
}

// ---- measurements ----------------------------------------------------------------------------------------------

double processAgeMs() {
    FILETIME created, unused, now;
    GetProcessTimes(GetCurrentProcess(), &created, &unused, &unused, &unused);
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = [](FILETIME t) { return (static_cast<long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return static_cast<double>(ticks(now) - ticks(created)) / 1e4;
}

double cpuMs() {
    FILETIME unused, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &unused, &unused, &kernel, &user);
    const auto ticks = [](FILETIME t) { return (static_cast<long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return static_cast<double>(ticks(kernel) + ticks(user)) / 1e4;
}

double privateMb() {
    PROCESS_MEMORY_COUNTERS_EX m{sizeof m};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    return m.PrivateUsage / 1048576.0;
}

int measure() {
    LARGE_INTEGER from, to, hz;
    const double entered = processAgeMs();
    initGraphics();
    const double devicesReady = processAgeMs();
    Gallery gallery;
    gallery.quitWhenClosed = false;
    if (!gallery.open({60, 60})) return 1;
    std::printf("first paint      %.0f ms after process start (main() at %.0f, devices at %.0f)\n", processAgeMs(), entered, devicesReady);
    pump(500);
    std::printf("private memory   %.1f MB\n", privateMb());

    QueryPerformanceFrequency(&hz);
    const auto time = [&](const char* name, int frames, const std::function<void(int)>& step) {
        const double cpu = cpuMs();
        QueryPerformanceCounter(&from);
        for (int i = 0; i < frames; ++i) {
            step(i);
            gallery.paintNow();
        }
        QueryPerformanceCounter(&to);
        std::printf("%-16s %.2f ms per frame, %.2f ms CPU\n", name, 1000.0 * (to.QuadPart - from.QuadPart) / hz.QuadPart / frames, (cpuMs() - cpu) / frames);
    };
    time("whole window", 300, [&](int) { gallery.invalidate(); });
    time("list scrolling", 300, [&](int i) { gallery.list->scrollTo(static_cast<size_t>(i) * 300); });
    time("timeline only", 300, [&](int i) { gallery.timeline->setValue(i / 300.0); });

    gallery.focused->setFocused(false);           // its caret blinks
    pump(1500);
    const double cpu = cpuMs();
    pump(10000);
    std::printf("idle CPU         %.1f ms in 10 s (%.2f %% of one core)\n", cpuMs() - cpu, (cpuMs() - cpu) / 100);
    ShowWindow(gallery.hwnd(), SW_HIDE);
    pump(200);
    std::printf("private memory   %.1f MB while hidden\n", privateMb());
    return 0;
}

#include "ui_checks.inl"

}  // namespace

#include "popup_checks.inl"

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    std::string mode, value;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scale" && i + 1 < argc) forceScale(static_cast<float>(std::atof(argv[++i])));
        else if (arg.starts_with("--")) mode = arg;
        else value = arg;
    }
    int result = 0;
    if (mode == "--shot") {
        result = shoot(std::wstring(value.begin(), value.end()));
    } else if (mode == "--measure") {
        result = measure();
    } else if (mode == "--test") {
        result = runChecks(value);
    } else {
        Gallery gallery;
        if (!gallery.open({60, 60})) return 1;
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        result = static_cast<int>(msg.wParam);
    }
    shutdownGraphics();
    CoUninitialize();
    return result;
}
