#include "app/control_bar.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <utility>

#include "core/format.h"
#include "core/log.h"
#include "ui/widgets.h"

namespace atom {
namespace {

using namespace ui;

enum Part { Previous, Back, Play, Forward, Next, Stop, Repeat, Ab, Subtitles, Time, Seek, Left, Speaker, Volume, Percent, Effects, View, Full, kParts };
constexpr std::string_view kNames[kParts] = {"previous", "back", "play", "forward", "next", "stop", "repeat", "ab", "subtitles", "time", "track", "left",
                                             "speaker", "volume", "percent", "sliders", "view", "full"};

constexpr float kIcon = 16, kLargeIcon = 17, kReach = 6;                       // large: signs that do not fill their square, as big as in the mockup
constexpr float kFooterSkip = 20, kGlassSkip = 21;                              // the 10 seconds are the largest signs of the bar
constexpr float kFooterPadding = 13, kFooterGap = 11;                           // the edge of the sheet and 12
constexpr float kGlassPadding = 15, kGlassGap = 13, kTimeGap = 10;              // the edge of the glass and 14
constexpr float kFirstLine = 20, kSecondLine = 54;                              // middles of the two lines on glass
constexpr float kControl = 28, kLine = 22, kPill = 19, kPillPadding = 8, kMenuGap = 6;
constexpr float kWideVolume = 84, kSmallVolume = 46, kShortestTrack = 90;
constexpr double kRefreshMs = 100;              // while playing; a jump shows at once

const wchar_t* repeatText(RepeatMode mode) {
    switch (mode) {
    case RepeatMode::One: return L"Repeat: this file (R)";
    case RepeatMode::All: return L"Repeat: whole playlist (R)";
    default: return L"Repeat: off (R)";
    }
}

// The time at the right end: what is left, or the whole length after a click.
class RemainingTime : public Label {
public:
    explicit RemainingTime(bool onGlass)
        : Label(L"", onGlass ? TextStyle::Time : TextStyle::TimeSmall, onGlass ? theme::textSecondary : theme::textQuiet, Align::Right), rest_(color) {
        setTooltip(L"Show the total time");
    }
    std::function<void()> onToggle;
    bool total = false;
    bool hitTest(Point p) const override { return bounds_.contains(p); }
    bool onMouseDown(const MouseEvent& e) override {
        if (!e.left) return false;
        total = !total;
        setTooltip(total ? L"Show the remaining time" : L"Show the total time");
        onToggle();
        return true;
    }
    void onMouseEnter() override { setColor(theme::text); }
    void onMouseLeave() override { setColor(rest_); }
private:
    void setColor(Color c) {
        color = c;
        invalidate();
    }
    const Color rest_;
};

// Off, "A-" while it waits for B, on: yellow like the section on the track.
class LoopButton : public Button {
public:
    LoopButton() : Button(false) {}
    static float width() { return std::ceil(measureText(L"A-B", TextStyle::Heading)) + 2 * kPillPadding; }
    void setStage(AbLoop::Stage stage) {
        if (stage == std::exchange(stage_, stage)) return;
        setTooltip(stage == AbLoop::Stage::Active ? L"End the A-B repeat (B)" : stage == AbLoop::Stage::ASet ? L"Set point B (B)" : L"Repeat a section: set point A (B)");
        repaint();
    }
protected:
    void paintButton(Painter& p, bool hovered, bool down) override {
        const bool lit = stage_ != AbLoop::Stage::Off;
        Color ground = !enabled_ || down ? theme::controlDown : lit ? theme::loopPill : theme::controlHover;
        if (hovered && !down) ground.a += 0.1f;
        const Rect pill = bounds_.centered(bounds_.w, kPill);
        p.fillRounded(pill, 6, ground);
        p.text(stage_ == AbLoop::Stage::ASet ? L"A-" : L"A-B", pill, TextStyle::Heading,
               !enabled_ ? theme::textDisabled : lit ? theme::loop : hovered ? theme::text : theme::textSecondary, Align::Center);
    }
private:
    AbLoop::Stage stage_ = AbLoop::Stage::Off;
};

}  // namespace

struct ControlBar::Impl {
    Impl(ControlBar& b, App& a, CommandHost& h, bool inHud) : bar(b), app(a), host(h), hud(inHud) {
        const float skip = hud ? kGlassSkip : kFooterSkip;
        button(Previous, Icon::Previous, L"Previous (P)", Cmd::Previous);
        button(Back, Icon::Back10, L"Back 10 seconds (Left)", Cmd::SkipBack10, skip);
        play = add(Play, bar.emplace<PlayButton>(), PlayButton::kSize);
        play->onClick = [this] { runCommand(Cmd::PlayPause, app, host); };
        button(Forward, Icon::Forward10, L"Forward 10 seconds (Right)", Cmd::SkipForward10, skip);
        button(Next, Icon::Next, L"Next (N)", Cmd::Next);
        button(Stop, Icon::Stop, L"Stop (S)", Cmd::Stop, kLargeIcon);
        repeat = button(Repeat, Icon::Repeat, repeatText(RepeatMode::Off), Cmd::RepeatCycle);
        loop = add(Ab, bar.emplace<LoopButton>(), LoopButton::width());
        loop->setTooltip(L"Repeat a section: set point A (B)");
        loop->onClick = [this] { runCommand(Cmd::AbPress, app, host); };
        subtitles = button(Subtitles, Icon::Subtitles, L"Subtitles (V)", Cmd::None, kLargeIcon);
        subtitles->onClick = [this] { openMenu(Subtitles, subtitleMenu(app)); };

        elapsed = add(Time, bar.emplace<Label>(L"", TextStyle::Time), 0);
        timeline = add(Seek, bar.emplace<Timeline>(), 0);
        timeline->onGlass = hud;
        timeline->timeText = [this](double at) { return formatTime(at * app.player().duration); };
        timeline->onSeek = [this](double at, Timeline::Phase phase) { app.seekFraction(at, phase != Timeline::Phase::End); };
        timeline->onMarker = [this](bool isA, double at, Timeline::Phase phase) { if (phase != Timeline::Phase::Begin) app.dragMarker(isA, at); };
        remaining = add(Left, bar.emplace<RemainingTime>(hud), 0);
        remaining->onToggle = [this] { showTimes(); };

        speaker = button(Speaker, Icon::VolumeHigh, L"Mute (M)", Cmd::Mute, kLargeIcon);
        volume = add(Volume, bar.emplace<Slider>(0, 200, 100, 5), kWideVolume);
        volume->quiet = true;
        volume->onGlass = hud;
        volume->notch = 100;
        volume->valueText = [](double v) { return std::to_wstring(std::lround(v)) + L" %"; };
        volume->onChange = [this](double v) { app.setVolume(static_cast<int>(std::lround(v))); };
        percent = add(Percent, bar.emplace<Label>(L"", TextStyle::TimeSmall, theme::textSecondary), std::ceil(measureText(L"200 %", TextStyle::TimeSmall)));
        effects = button(Effects, Icon::Sliders, L"Video and audio effects (Ctrl+E, Ctrl+Shift+E)", Cmd::None);
        effects->onClick = [this] { openMenu(Effects, effectsMenu()); };
        view = button(View, Icon::Enlarge, L"Video view (L)", Cmd::LibraryToggle, kLargeIcon);
        full = button(Full, Icon::FullscreenEnter, L"Full screen (F)", Cmd::FullscreenToggle, kLargeIcon);
        reserveTimes(0);
    }

    template <class T> T* add(Part which, T* widget, float width) {
        part[which] = widget;
        widths[which] = width;
        return widget;
    }

    IconButton* button(Part which, Icon icon, const wchar_t* tooltip, Cmd cmd, float size = kIcon) {
        IconButton* made = add(which, bar.emplace<IconButton>(icon, size), size);
        made->hitInset = (hud ? kGlassGap : kFooterGap) / 2;                    // up to the half way to its neighbour
        made->setTooltip(tooltip);
        made->onClick = [this, cmd] { runCommand(cmd, app, host); };
        return made;
    }

    // Above the bar, so that it covers none of it: what lies below the button counts as taken.
    void openMenu(Part which, const std::vector<MenuItem>& items) {
        const Rect b = bar.bounds(), from = part[which]->bounds();
        RECT avoid = bar.window()->toScreen({from.x, b.y - kMenuGap, from.w, b.h + kMenuGap});
        MONITORINFO monitor{sizeof monitor};
        if (GetMonitorInfoW(MonitorFromRect(&avoid, MONITOR_DEFAULTTONEAREST), &monitor)) avoid.bottom = std::max(avoid.bottom, monitor.rcMonitor.bottom);
        if (const int id = host.popUp(avoid, items)) runCommand(static_cast<Cmd>(id), app, host);
    }

    bool playing() const {
        const PlayerState& player = app.player();
        return player.loaded && !player.paused && !player.atEnd;
    }

    void showButtons(bool libraryShown, bool fullscreen) {
        const bool loaded = !app.stopped(), files = !app.playlist().empty(), running = loaded && !app.player().paused && !app.player().atEnd;
        for (const Part p : {Previous, Play, Next}) part[p]->setEnabled(files);
        for (const Part p : {Back, Forward, Stop, Ab, View, Full}) part[p]->setEnabled(loaded);
        subtitles->setEnabled(loaded && app.player().hasVideo);
        play->setPlaying(running);
        play->setTooltip(running ? L"Pause (Space)" : L"Play (Space)");
        effects->setOn(host.effectsOpen());
        view->setTooltip(libraryShown ? L"Video view (L)" : L"Playlist (L)");
        full->setIcon(fullscreen ? Icon::FullscreenExit : Icon::FullscreenEnter);
        full->setTooltip(fullscreen ? L"Leave full screen (F)" : L"Full screen (F)");
    }

    void showRepeat() {
        const RepeatMode mode = app.playlist().repeat();
        repeat->setIcon(mode == RepeatMode::One ? Icon::RepeatOne : Icon::Repeat);
        repeat->setOn(mode != RepeatMode::Off);
        repeat->setTooltip(repeatText(mode));
    }

    void showLoop() {
        const AbLoop& section = app.loop();
        loop->setStage(section.stage());
        const double length = app.player().duration;
        const auto fraction = [length](std::optional<double> at) { return at && length > 0 ? std::optional(*at / length) : std::nullopt; };
        timeline->setMarkers(fraction(section.a()), fraction(section.b()));
    }

    void showVolume() {
        const int value = app.audio().volume;
        const bool muted = app.muted();
        speaker->setIcon(muted || value == 0 ? Icon::VolumeMute : value < 50 ? Icon::VolumeLow : Icon::VolumeHigh);
        speaker->setTooltip(muted ? L"Sound on (M)" : L"Mute (M)");
        volume->setValue(value);
        volume->setTooltip(L"Volume " + std::to_wstring(value) + L" % (Up, Down)");
        percent->setText(value > 100 ? std::to_wstring(value) + L" %" : L"");
        if (boosted != (value > 100)) {
            boosted = value > 100;
            bar.layout();
        }
    }

    void showTimes() {
        const PlayerState& player = app.player();
        const double at = app.displayPosition(), length = player.duration;
        shownAt = log::nowMs();
        shownPosition = at;
        if (app.stopped()) {
            elapsed->setText(L"");
            remaining->setText(L"");
        } else {
            elapsed->setText(formatTime(at));
            remaining->setText(remaining->total ? formatTime(length) : formatRemaining(at, length));
        }
        timeline->setSeekable(player.loaded && length > 0 && player.seekable);
        timeline->setValue(length > 0 ? at / length : 0);
        if (reserveTimes(std::max(at, length))) bar.layout();
    }

    // Room for the longest time of this file, so that nothing moves while it plays.
    bool reserveTimes(double longest) {
        const std::wstring time = formatTime(std::max(0.0, longest));
        if (time.size() == std::exchange(timeSigns, time.size())) return false;
        widths[Time] = std::ceil(measureText(time, elapsed->style));
        widths[Left] = std::ceil(measureText(L"\u2212" + time, remaining->style));
        return true;
    }

    // The engine reports every frame. Ten steps a second look the same and cost a sixth.
    bool worthShowing() const {
        if (!playing() || bar.interacting()) return true;
        const double passed = log::nowMs() - shownAt, moved = app.displayPosition() - shownPosition;
        return passed >= kRefreshMs || moved < 0 || moved > 1;
    }

    // ---- places --------------------------------------------------------------------------------------------------

    using Row = std::span<const Part>;

    float widthOf(Row row, float gap) const {
        float width = -gap;
        for (const Part p : row) if (shown[p]) width += widths[p] + gap;
        return std::max(0.0f, width);
    }

    // Side by side from x on, each around the middle of the line. Icons get half of the gaps beside them.
    void put(Row row, float x, float middle, float gap) {
        for (const Part p : row) {
            if (!shown[p]) continue;
            const bool icon = dynamic_cast<IconButton*>(part[p]) != nullptr;
            const float w = widths[p], side = icon ? gap / 2 : 0;
            const float h = icon ? w + 2 * kReach : p == Play ? w : p == Ab || p == Volume ? kControl : kLine;
            part[p]->setBounds({x - side, middle - h / 2, w + 2 * side, h});
            x += w + gap;
        }
    }

    void hide(Part p) {
        shown[p] = false;
        if (p == Previous) shown[Next] = false;
    }

    // What does not fit leaves in the order of `leaving`; the volume gets shorter in its turn.
    template <class Fits> void makeRoom(std::initializer_list<Part> leaving, Fits fits) {
        for (const Part p : leaving) {
            if (fits()) return;
            if (p == Volume) widths[Volume] = kSmallVolume;
            else hide(p);
        }
    }

    void arrange(Rect b) {
        shown.fill(true);
        shown[Percent] = boosted;
        widths[Volume] = kWideVolume;
        if (hud && b.h >= theme::glassBar) arrangeGlass(b);
        else arrangeFooter(b);                   // also in the lower full-screen bar of 1.0.0, until it goes
        for (int p = 0; p < kParts; ++p) part[p]->setVisible(shown[p]);
    }

    // In both forms the number above 100 % stands before the slider. Behind it, it would push the slider away from below the pointer,
    // and a drag to 105 % would leap to 200.
    void arrangeFooter(Rect b) {
        static constexpr std::array kRow{Previous, Back, Play, Forward, Next, Stop, Ab, Time, Seek, Left, Speaker, Percent, Volume, Effects, View, Full};
        for (const Part p : {Repeat, Subtitles}) hide(p);          // in the playlist view they are above the list
        widths[Seek] = 0;
        const auto room = [&] { return b.w - 2 * kFooterPadding - widthOf(kRow, kFooterGap); };
        makeRoom({Percent, Volume, Previous, View, Ab, Effects, Left, Stop, Time}, [&] { return room() >= kShortestTrack; });
        widths[Seek] = std::max(0.0f, room());
        put(kRow, b.x + kFooterPadding, b.y + std::floor(b.h / 2), kFooterGap);
    }

    void arrangeGlass(Rect b) {
        static constexpr std::array kTimes{Time, Seek, Left};
        static constexpr std::array kLeft{Repeat, Ab, Subtitles, Stop};
        static constexpr std::array kMiddle{Previous, Back, Play, Forward, Next}, kRight{Speaker, Percent, Volume, Effects, Full};
        hide(View);                              // it is in the glass title
        const float x = b.x + kGlassPadding, width = b.w - 2 * kGlassPadding, second = b.y + kSecondLine;
        widths[Seek] = 0;
        widths[Seek] = std::max(0.0f, width - widthOf(kTimes, kTimeGap));
        put(kTimes, x, b.y + kFirstLine, kTimeGap);

        makeRoom({Percent, Volume, Previous, Effects, Subtitles}, [&] {
            const float side = (width - widthOf(kMiddle, kGlassGap)) / 2 - kGlassGap;
            return widthOf(kLeft, kGlassGap) <= side && widthOf(kRight, kGlassGap) <= side;
        });
        put(kLeft, x, second, kGlassGap);
        put(kMiddle, b.x + std::floor((b.w - widthOf(kMiddle, kGlassGap)) / 2), second, kGlassGap);
        put(kRight, x + width - widthOf(kRight, kGlassGap), second, kGlassGap);
    }

    ControlBar& bar;
    App& app;
    CommandHost& host;
    const bool hud;
    std::array<Widget*, kParts> part{};
    std::array<float, kParts> widths{};          // as drawn, without the reach of a button around it
    std::array<bool, kParts> shown{};
    PlayButton* play;
    IconButton *repeat, *subtitles, *speaker, *effects, *view, *full;
    LoopButton* loop;
    Label *elapsed, *percent;
    Timeline* timeline;
    RemainingTime* remaining;
    Slider* volume;
    size_t timeSigns = 0;                        // the times have room for so many
    bool boosted = false;
    double shownAt = 0, shownPosition = 0;
};

ControlBar::ControlBar(App& app, CommandHost& host, bool hud) : impl_(std::make_unique<Impl>(*this, app, host, hud)) {}
ControlBar::~ControlBar() = default;

void ControlBar::refresh(uint32_t changes, bool libraryShown, bool fullscreen) {
    Impl& d = *impl_;
    if (changes && !(changes & ~(kPosition | kMessage))) {
        if ((changes & kPosition) && d.worthShowing()) d.showTimes();
        return;
    }
    d.showButtons(libraryShown, fullscreen);
    if (changes & kRepeat) d.showRepeat();
    if (changes & (kLoop | kPlayback | kCurrent)) d.showLoop();
    if (changes & kVolume) d.showVolume();
    if (changes & (kPosition | kPlayback | kCurrent)) d.showTimes();
}

bool ControlBar::interacting() const { return window() && GetCapture() == window()->hwnd(); }

void ControlBar::places(const PlaceSink& say) const {
    for (int p = 0; p < kParts; ++p)
        if (impl_->shown[p]) say(kNames[p], impl_->part[p]->bounds());
}

std::wstring ControlBar::tooltipAt(Point at) const {
    for (const Widget* part : impl_->part)
        if (part->visible() && part->hitTest(at)) return part->tooltipAt(at);
    return {};
}

void ControlBar::layout() { impl_->arrange(bounds_); }

// The foot of the sheet: its lower corners are round and its edge goes on. The body begins higher, so that the upper corners are square.
void ControlBar::paint(Painter& p) {
    if (impl_->hud) return;
    constexpr float above = theme::sheetRadius;
    const Rect body{bounds_.x, bounds_.y - above, bounds_.w, bounds_.h + above};
    p.pushClip(bounds_);
    p.gradient(body, theme::sheetRadius, theme::sheet, theme::sheetBottom);
    p.strokeRounded(body, theme::sheetRadius, theme::sheetEdge);
    p.line({bounds_.x, bounds_.y + 0.5f}, {bounds_.right(), bounds_.y + 0.5f}, theme::hairlineStrong);
    p.popClip();
}

bool ControlBar::onMouseDown(const MouseEvent& e) { return e.left && impl_->hud; }
bool ControlBar::onWheel(const MouseEvent& e) { return impl_->volume->onWheel(e); }

}  // namespace atom
