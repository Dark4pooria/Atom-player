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
#include "ui/controls.h"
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

// A tile of 26 with an icon of 16, as at the left of every row.
void paintTile(Painter& p, Rect box, Icon icon, Color ground, Color ink, float size = 16) {
    p.fillRounded(box, 8, ground);
    p.icon(icon, box.centered(size, size), ink);
}

struct Tracks : ListView::Model {
    size_t rows = 100000;
    size_t count() const override { return rows; }
    void paintRow(Painter& p, size_t row, Rect r, bool, bool) override {
        struct File { const wchar_t *name, *length; bool sound = false; };
        static constexpr File files[] = {{L"Evening at the lake.mkv", L"12:34"}, {L"Moonrise.mp4", L"22:05"}, {L"Harbour walk.mov", L"03:07"},
                                         {L"Night train to the coast.mp4", L"06:52"}, {L"Northern lights, take 2.mp4", L"01:36"}, {L"Birdsong.flac", L"03:41", true},
                                         {L"Rain on the roof.mp3", L"05:44", true}, {L"Summer 2026.mp4", L"04:23"}};
        const File& file = files[row % std::size(files)];
        const Rect tile{r.x + 13, r.y + (r.h - 26) / 2, 26, 26};
        const float right = r.right() - 13;
        if (row == 1) {                           // plays
            paintTile(p, tile, Icon::Play, theme::accent, theme::onAccent, 14);
            const Rect block{right - 120, r.y, 120, r.h}, bar{block.x, r.y + 25, 120, 4};
            p.text(L"10:02", {block.x, r.y + 7, 60, 15}, TextStyle::Heading, theme::text);
            p.text(L"of 22:05", {block.x, r.y + 7, 120, 15}, TextStyle::TimeSmall, theme::textSecondary, Align::Right);
            p.fillRounded(bar, 2, theme::trackOnGlass);
            p.fillRounded({bar.x, bar.y, 54, bar.h}, 2, theme::accentBar);
        } else {
            paintTile(p, tile, file.sound ? Icon::Music : Icon::Film, file.sound ? theme::tileMusic : theme::tileVideo, file.sound ? theme::music : theme::accentText);
            p.text(file.length, {right - 60, r.y, 60, r.h}, TextStyle::TimeSmall, theme::textQuiet, Align::Right);
        }
        p.text(row < std::size(files) ? std::wstring(file.name) : std::to_wstring(row + 1) + L" " + file.name, {tile.right() + 10, r.y, r.w - 200, r.h},
               row == 1 ? TextStyle::BodyStrong : TextStyle::Medium, theme::text);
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

// As the panel of the program: boost above, equalizer below.
class EqualizerPanel : public Panel {
public:
    bool open(HWND owner) {
        if (!createPanel(owner, L"Audio Effects", {404, 286})) return false;
        const Rect c = content();
        const auto put = [&](auto* widget, Rect r) {
            widget->setBounds({c.x + r.x, c.y + r.y, r.w, r.h});
            return widget;
        };
        put(root().emplace<Label>(L"Boost"), {20, 0, 100, 20});
        put(root().emplace<Label>(L"150 %", TextStyle::Heading, theme::accentText, Align::Right), {284, 0, 100, 20});
        auto* boost = put(root().emplace<Slider>(0, 200, 100, 5), {20, 18, 364, 22});
        boost->notch = 100;
        boost->onGlass = true;
        boost->setValue(150);
        put(root().emplace<Label>(L"Equalizer"), {20, 60, 70, 28});
        put(root().emplace<Checkbox>(L"Enable", true), {94, 60, 76, 28});
        auto* presets = put(root().emplace<Dropdown>(), {176, 60, 128, 28});
        presets->setItems({L"Flat", L"Rock", L"Classical"}, 0);
        put(root().emplace<PushButton>(L"Reset"), {312, 60, 72, 28});
        const wchar_t* names[] = {L"Preamp", L"60", L"170", L"310", L"600", L"1K", L"3K", L"6K", L"12K", L"14K", L"16K"};
        const double gains[] = {4, 6, 4, 1, -2, -4, -2, 1, 4, 6, 7};
        for (int i = 0; i < 11; ++i) {
            const float x = i ? 88.0f + 29 * (i - 1) : 50.0f;
            auto* band = put(root().emplace<Slider>(-20, 20, 0, 1, true), {x, 104, 26, 140});
            band->notch = 0;
            band->onGlass = true;
            band->setValue(gains[i]);
            band->valueText = [](double v) { return std::to_wstring(std::lround(v)) + L" dB"; };
            put(root().emplace<Label>(names[i], TextStyle::Small, theme::textSecondary, Align::Center), {x - 12, 250, 50, 16});
        }
        return true;
    }
};

// At the left the library of the design (docs/superpowers/specs), at the same places. Beside and below it every state of every control.
class Gallery : public Window {
public:
    static constexpr Size kSize{980, 720}, kLibrary{678, 498};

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
    CaptionButtons* captions = nullptr;
    EqualizerPanel panel;
    bool quitWhenClosed = true;

protected:
    void onPaint(Painter& p, Size size) override {
        p.fill({0, 0, size.w, size.h}, theme::window);
        drawGlows(p, kLibrary);
        paintSidebar(p);
        paintSheet(p);
        p.fill({0, kLibrary.h, size.w, size.h - kLibrary.h}, theme::sheet);
        p.line({0, kLibrary.h + 0.5f}, {size.w, kLibrary.h + 0.5f}, theme::hairlineStrong);
        p.fill({kLibrary.w, 0, size.w - kLibrary.w, kLibrary.h}, theme::sheet);
        p.line({kLibrary.w + 0.5f, 0}, {kLibrary.w + 0.5f, kLibrary.h}, theme::hairlineStrong);
        paintIcons(p, {7, 582});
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
            const Point at{p.x / scale(), p.y / scale()};
            return at.y < 50 && at.x < 180 ? HTCAPTION : HTCLIENT;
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
    static constexpr Rect kSheet{176, 6, 496, 486};

    static void paintSidebar(Painter& p) {
        const Rect r{6, 6, theme::sidebarWide, kLibrary.h - 12};
        p.gradient(r, theme::sheetRadius, theme::sidebarTop, theme::sidebarBottom);
        p.strokeRounded(r, theme::sheetRadius, theme::sidebarEdge);
        drawAppTile(p, {17, 15, 26, 26});
        p.text(L"Atom Player", {51, 15, 110, 26}, TextStyle::Name, theme::text);
        const Rect chosen{13, 51, 150, 28};
        drawAccentShadow(p, chosen, 8);
        p.fillRounded(chosen, 8, theme::accent);
        fillTopLight(p, chosen, 8, theme::accentEdge);
        const auto entry = [&](Icon icon, const wchar_t* text, float y, Color ink, Color words) {
            p.icon(icon, {21, y + 6, 16, 16}, ink);
            p.text(text, {45, y, 80, 28}, TextStyle::Medium, words);
        };
        entry(Icon::PlaylistFile, L"Playlist", 51, theme::onAccent, theme::onAccent);
        p.fillRounded({132, 56.5f, 23, 17}, 8.5f, theme::countPill);
        p.text(L"8", {132, 56.5f, 23, 17}, TextStyle::Heading, theme::countPillText, Align::Center);
        p.text(L"My computer", {21, 91, 120, 15}, TextStyle::Heading, theme::sidebarCaption);
        entry(Icon::Film, L"Videos", 110, theme::sidebarIcon, theme::sidebarText);
        entry(Icon::Music, L"Music", 138, theme::sidebarIcon, theme::sidebarText);
        entry(Icon::Download, L"Downloads", 166, theme::sidebarIcon, theme::sidebarText);
        const Rect card{13, 370, 150, 112};
        p.fillRounded(card, 11, theme::card);
        p.strokeRounded(card, 11, theme::cardEdge);
        p.fillRounded({20, 377, 136, 76}, 6, theme::glowBlue);
        p.text(L"Moonrise.mp4", {23, 459, 100, 16}, TextStyle::Medium, theme::text);
        p.icon(Icon::Enlarge, {139, 460, 14, 14}, theme::textQuiet);
    }
    static void paintSheet(Painter& p) {
        const Rect inner = kSheet.inset(1, 1);
        p.fillRounded(kSheet, theme::sheetRadius, theme::sheet);
        p.pushClip({inner.x, inner.y, inner.w, theme::toolbar});
        p.gradient({inner.x, inner.y, inner.w, theme::toolbar + 14}, theme::sheetRadius - 1, theme::sheetTop, theme::sheet);
        p.popClip();
        p.pushClip({inner.x, inner.bottom() - theme::footer, inner.w, theme::footer});
        p.gradient({inner.x, inner.bottom() - theme::footer - 14, inner.w, theme::footer + 14}, theme::sheetRadius - 1, theme::sheet, theme::sheetBottom);
        p.popClip();
        p.line({inner.x, 50.5f}, {inner.right(), 50.5f}, theme::hairline);
        p.line({inner.x, 439.5f}, {inner.right(), 439.5f}, theme::hairlineStrong);
        p.strokeRounded(kSheet, theme::sheetRadius, theme::sheetEdge);
        p.text(L"Playlist", {191, 61, 200, 20}, TextStyle::Page, theme::text);
        p.text(L"8 files, 1 hour in total", {191, 81, 200, 15}, TextStyle::Small, theme::textQuiet);
    }
    static void paintIcons(Painter& p, Point at) {
        float y = at.y;
        for (const float box : {12.0f, 14.0f, 16.0f, 20.0f, 24.0f}) {
            for (int i = 0; i < kIconCount; ++i)
                p.icon(static_cast<Icon>(i), Rect{at.x + i * 23.0f, y, 23, box + 4}.centered(box, box), theme::glyph);
            y += box + 9;
        }
    }

    template <class T> T* place(T* w, Rect r) { w->setBounds(r); return w; }
    template <class... A> Label* label(Rect r, A&&... a) { return place(root().emplace<Label>(std::forward<A>(a)...), r); }
    void caption(const wchar_t* text, float y) { label({690, y, 60, 22}, text, TextStyle::Small, theme::textQuiet); }

    void build() {
        list = place(root().emplace<ListView>(), {177, 104, 494, 335});
        list->model = &tracks_;
        list->reorderable = true;
        list->modelChanged();
        list->setSelection({1});
        list->onContextMenu = [this](std::vector<size_t>, POINT p) { trackMenu(hwnd(), p, sampleMenu()); };

        auto* open = root().emplace<PushButton>(L"Open");
        open->isDefault = true;
        open->icon = Icon::Plus;
        place(open, {187, 15, open->preferredWidth(), 28});
        float x = open->bounds().right() + 6;
        for (const Icon icon : {Icon::Folder, Icon::Subtitles, Icon::Menu}) {
            place(root().emplace<IconButton>(icon), {x, 15, 28, 28});
            x += 28;
        }
        captions = root().emplace<CaptionButtons>();
        place(captions, {667 - captions->preferredWidth(), 15, captions->preferredWidth(), CaptionButtons::kHeight});
        search = place(root().emplace<SearchField>(), {captions->bounds().x - 156, 15, 150, 28});
        auto* repeat = root().emplace<Segments>(std::vector<std::wstring>{L"Off", L"One", L"All"});
        repeat->select(2);
        place(repeat, {657 - repeat->preferredWidth(), 64.5f, repeat->preferredWidth(), Segments::kHeight});
        label({repeat->bounds().x - 60, 64.5f, 52, 27}, L"Repeat", TextStyle::Small, theme::textQuiet, Align::Right);
        buildFooter();
        buildStates();
        buildBottom();
        panel.open(hwnd());
    }

    void buildFooter() {
        constexpr float y = 465.5f;               // the middle of the row
        const auto icon = [&](Icon i, float left, float size) {
            return place(root().emplace<IconButton>(i, size), Rect{left, y - size / 2, size, size}.inset(-6, -6));
        };
        icon(Icon::Back10, 189, 20);
        auto* play = place(root().emplace<PlayButton>(), {220, y - 17, 34, 34});
        play->setPlaying(true);
        play->onClick = [play, on = true]() mutable { play->setPlaying(on = !on); };
        icon(Icon::Forward10, 265, 20);
        icon(Icon::Stop, 296, 16);
        label({323, y - 11, 40, 22}, L"10:02", TextStyle::Time);
        timeline = place(root().emplace<Timeline>(), {365, y - 11, 111, 22});
        timeline->timeText = [](double f) { const int s = static_cast<int>(f * 3600); return std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60); };
        timeline->setSeekable(true);
        timeline->setValue(0.45);
        label({481, y - 11, 40, 22}, L"\u221212:02", TextStyle::TimeSmall, theme::textQuiet, Align::Right);
        icon(Icon::VolumeHigh, 532, 16);
        auto* volume = place(root().emplace<Slider>(0, 200, 100, 5), {559, y - 11, 46, 22});
        volume->quiet = true;
        volume->setValue(120);
        volume->valueText = [](double v) { return std::to_wstring(std::lround(v)) + L" %"; };
        icon(Icon::Sliders, 616, 16)->onClick = [this] { panel.toggle(); };
        icon(Icon::FullscreenEnter, 643, 16);
    }

    void buildStates() {
        struct Hot : PushButton { explicit Hot(const wchar_t* t) : PushButton(t) { hovered_ = true; } };
        struct HotIcon : IconButton { explicit HotIcon(Icon i) : IconButton(i) { hovered_ = true; } };
        caption(L"Buttons", 14);
        place(root().emplace<PushButton>(L"Normal"), {752, 11, 68, 28});
        place(root().emplace<Hot>(L"Hovered"), {826, 11, 68, 28});
        auto* down = place(root().emplace<Hot>(L"Pressed"), {900, 11, 68, 28});
        down->onMouseDown(at(down));
        place(root().emplace<PushButton>(L"Install"), {752, 47, 68, 28})->isDefault = true;
        auto* hot = place(root().emplace<Hot>(L"Hovered"), {826, 47, 68, 28});
        hot->isDefault = true;
        auto* pressed = place(root().emplace<Hot>(L"Pressed"), {900, 47, 68, 28});
        pressed->isDefault = true;
        pressed->onMouseDown(at(pressed));
        place(root().emplace<PushButton>(L"Disabled"), {752, 83, 68, 28})->setEnabled(false);
        auto* withIcon = root().emplace<PushButton>(L"Open folder");
        withIcon->icon = Icon::Folder;
        place(withIcon, {826, 83, withIcon->preferredWidth(), 28});

        caption(L"Icons", 122);
        place(root().emplace<IconButton>(Icon::Repeat), {752, 119, 28, 28});
        place(root().emplace<HotIcon>(Icon::Repeat), {784, 119, 28, 28});
        place(root().emplace<IconButton>(Icon::RepeatOne), {816, 119, 28, 28})->setOn(true);
        place(root().emplace<HotIcon>(Icon::RepeatOne), {848, 119, 28, 28})->setOn(true);
        place(root().emplace<IconButton>(Icon::Repeat), {880, 119, 28, 28})->setEnabled(false);
        place(root().emplace<PlayButton>(), {926, 116, 34, 34});

        caption(L"Window", 158);
        auto* hotClose = root().emplace<CaptionButtons>();
        place(hotClose, {752, 155, hotClose->preferredWidth(), CaptionButtons::kHeight});
        hotClose->setMaximized(true);
        hotClose->onMouseMove(at(hotClose, 0.9f));
        auto* asleep = root().emplace<CaptionButtons>(false);
        place(asleep, {880, 155, asleep->preferredWidth(), CaptionButtons::kHeight});
        asleep->setActive(false);

        caption(L"Groups", 194);
        auto* states = place(root().emplace<ButtonGroup>(), {752, 192, 112, 26});
        states->setItems({{.id = 1, .icon = Icon::Previous, .width = 28}, {.id = 2, .icon = Icon::Pause, .width = 28}, {.id = 3, .icon = Icon::RepeatOne, .on = true, .width = 28},
                          {.id = 4, .icon = Icon::Next, .enabled = false, .width = 28}});
        states->onMouseMove(at(states, 0.1f));
        auto* flat = place(root().emplace<ButtonGroup>(), {874, 192, 94, 26});
        flat->flat = true;
        flat->setItems({{.id = 1, .icon = Icon::Previous}, {.id = 2, .text = L"A-B", .on = true}, {.id = 3, .icon = Icon::Next}});
        flat->onMouseMove(at(flat, 0.9f));

        caption(L"Choices", 228);
        auto* pages = root().emplace<Segments>(std::vector<std::wstring>{L"Picture", L"Rotate and crop", L"Subtitles"});
        place(pages, {752, 226, 216, Segments::kHeight});
        pages->onMouseMove(at(pages, 0.5f));
        auto* unused = root().emplace<Segments>(std::vector<std::wstring>{L"Default", L"All"});
        place(unused, {752, 259, unused->preferredWidth(), Segments::kHeight});
        unused->setEnabled(false);
        auto* drop = place(root().emplace<Dropdown>(), {752, 292, 100, 24});
        drop->setItems({L"Default", L"16:9", L"4:3"}, 0);
        auto* empty = place(root().emplace<Dropdown>(), {858, 292, 110, 24});
        empty->placeholder = L"Preset";
        empty->setItems({L"Flat"}, -1);
        empty->setEnabled(false);

        caption(L"Boxes", 326);
        place(root().emplace<Checkbox>(L"Enable"), {752, 326, 70, 22});
        place(root().emplace<Checkbox>(L"Two passes", true), {822, 326, 90, 22});
        place(root().emplace<Checkbox>(L"Off"), {752, 350, 60, 22})->setEnabled(false);
        place(root().emplace<Checkbox>(L"Off", true), {822, 350, 60, 22})->setEnabled(false);

        caption(L"Search", 383);
        auto* typed = place(root().emplace<SearchField>(), {752, 380, 104, 28});
        typed->setText(L"holiday");
        focused = place(root().emplace<SearchField>(), {862, 380, 106, 28});
        focused->setFocused(true);

        caption(L"Sliders", 418);
        const double values[] = {0, 100, 160};
        for (int i = 0; i < 3; ++i) {
            auto* s = place(root().emplace<Slider>(0, 200, 100, 5), {752 + 74.0f * i, 418, 66, 22});
            s->notch = 100;
            s->setValue(values[i]);
        }
        auto* quiet = place(root().emplace<Slider>(0, 200, 100, 5), {752, 442, 66, 22});
        quiet->quiet = true;
        auto* off = place(root().emplace<Slider>(0, 200, 100, 5), {826, 442, 66, 22});
        off->setEnabled(false);
        caption(L"Progress", 466);
        for (int i = 0; i < 3; ++i) place(root().emplace<ProgressBar>(), {752 + 74.0f * i, 466, 66, 22})->setValue(i / 2.0);
    }

    void buildBottom() {
        auto* loop = place(root().emplace<Timeline>(), {12, 508, 240, 22});
        loop->setSeekable(true);
        loop->setValue(0.39);
        loop->setMarkers(0.3, 0.56);
        auto* hovered = place(root().emplace<Timeline>(), {268, 508, 240, 22});
        hovered->setSeekable(true);
        hovered->setValue(0.2);
        hovered->setMarkers(0.3, 0.56);
        hovered->onMouseMove(at(hovered, 0.8f));
        auto* onlyA = place(root().emplace<Timeline>(), {524, 508, 200, 22});
        onlyA->setSeekable(true);
        onlyA->setValue(0.6);
        onlyA->setMarkers(0.0, std::nullopt);
        place(root().emplace<Timeline>(), {740, 508, 228, 22});                 // nothing loaded

        const std::pair<const wchar_t*, TextStyle> texts[] = {
            {L"Body 12", TextStyle::Body}, {L"Medium 12", TextStyle::Medium}, {L"Strong 12", TextStyle::BodyStrong}, {L"Small 11", TextStyle::Small},
            {L"Medium 11", TextStyle::SmallMedium}, {L"Heading 11", TextStyle::Heading}, {L"Name 13", TextStyle::Name}, {L"Page 15", TextStyle::Page},
            {L"1:08:42", TextStyle::Time}, {L"1:08:42", TextStyle::TimeSmall}, {L"Large 17", TextStyle::Large}, {L"Display 22", TextStyle::Display}};
        float x = 12;
        for (const auto& [t, style] : texts) {
            label({x, 542, 140, 30}, t, style);
            x += measureText(t, style) + 16;
        }
        label({x, 542, 968 - x, 30}, L"A name that is far too long.mkv");
    }

    Tracks tracks_;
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
    prepareFonts();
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
