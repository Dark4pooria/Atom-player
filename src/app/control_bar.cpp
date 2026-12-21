#include "app/control_bar.h"

#include <algorithm>
#include <cmath>

#include "core/format.h"
#include "core/log.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kButton = 28, kAbButton = 32, kHeight = 22, kGap = 8, kEdge = 8, kTextGap = 6;
constexpr float kElapsed = 44, kSpeaker = 22, kSlider = 84, kSmallestVolume = 60, kPercent = 42, kShortestTimeline = 120;
constexpr double kRefreshMs = 100;              // while playing; a jump shows at once

struct Id { enum { Previous = 1, Play, Next, Stop, List, Repeat, Ab, Mute, Effects, Fullscreen }; };

const wchar_t* repeatText(RepeatMode mode) {
    switch (mode) {
    case RepeatMode::One: return L"Repeat: this file";
    case RepeatMode::All: return L"Repeat: whole playlist";
    default: return L"Repeat: off";
    }
}

// The time at the right end: what is left, or the whole length after a click.
class RemainingTime : public Label {
public:
    RemainingTime() : Label(L"", TextStyle::Time, theme::text, Align::Center) { setTooltip(L"Show the total time"); }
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
    void onMouseEnter() override { setColor(theme::glyphOn); }
    void onMouseLeave() override { setColor(theme::text); }
private:
    void setColor(Color c) {
        color = c;
        invalidate();
    }
};

}  // namespace

struct ControlBar::Impl {
    Impl(ControlBar& b, App& a, CommandHost& h, bool inHud) : bar(b), app(a), host(h), hud(inHud) {
        transport = group({{.id = Id::Previous, .icon = Icon::Previous, .tooltip = L"Previous", .width = kButton},
                           {.id = Id::Play, .icon = Icon::Play, .tooltip = L"Play", .width = kButton},
                           {.id = Id::Next, .icon = Icon::Next, .tooltip = L"Next", .width = kButton}});
        stop = group({{.id = Id::Stop, .icon = Icon::Stop, .tooltip = L"Stop", .width = kButton}});
        modes = group({{.id = Id::List, .icon = Icon::List, .tooltip = L"Playlist", .width = kButton},
                       {.id = Id::Repeat, .icon = Icon::Repeat, .tooltip = repeatText(RepeatMode::Off), .width = kButton},
                       {.id = Id::Ab, .text = L"A-B", .width = kAbButton}});
        elapsed = bar.emplace<Label>(L"", TextStyle::Time, theme::text, Align::Center);
        timeline = bar.emplace<Timeline>();
        timeline->timeText = [this](double at) { return formatTime(at * app.player().duration); };
        timeline->onSeek = [this](double at, Timeline::Phase phase) { app.seekFraction(at, phase != Timeline::Phase::End); };
        timeline->onMarker = [this](bool isA, double at, Timeline::Phase phase) { if (phase != Timeline::Phase::Begin) app.dragMarker(isA, at); };
        remaining = bar.emplace<RemainingTime>();
        remaining->onToggle = [this] { showTimes(); };
        speaker = group({{.id = Id::Mute, .icon = Icon::VolumeHigh, .tooltip = L"Mute", .width = kSpeaker}});
        speaker->flat = true;
        volume = bar.emplace<Slider>(0, 200, 100, 5);
        volume->notch = 100;
        volume->valueText = [](double v) { return std::to_wstring(std::lround(v)) + L" %"; };
        volume->onChange = [this](double v) { app.setVolume(static_cast<int>(std::lround(v))); };
        percent = bar.emplace<Label>(L"", TextStyle::Time, theme::textSecondary, Align::Right);
        const ButtonGroup::Item fullscreen{.id = Id::Fullscreen, .icon = Icon::FullscreenEnter, .tooltip = L"Full screen", .width = kButton};
        tools = group({{.id = Id::Effects, .icon = Icon::Sliders, .tooltip = L"Video effects", .width = kButton}, fullscreen});
        toolsNarrow = group({fullscreen});
    }

    ButtonGroup* group(std::vector<ButtonGroup::Item> items) {
        auto* g = bar.emplace<ButtonGroup>();
        g->setItems(std::move(items));
        g->flat = hud;
        g->onClick = [this](int id) { click(id); };
        return g;
    }

    void click(int id) {
        switch (id) {
        case Id::Previous: return runCommand(Cmd::Previous, app, host);
        case Id::Play: return runCommand(Cmd::PlayPause, app, host);
        case Id::Next: return runCommand(Cmd::Next, app, host);
        case Id::Stop: return runCommand(Cmd::Stop, app, host);
        case Id::List: return runCommand(Cmd::LibraryToggle, app, host);
        case Id::Repeat: return runCommand(Cmd::RepeatCycle, app, host);
        case Id::Ab: return runCommand(Cmd::AbPress, app, host);
        case Id::Mute: return runCommand(Cmd::Mute, app, host);
        case Id::Effects: return runCommand(Cmd::VideoEffects, app, host);
        case Id::Fullscreen: return runCommand(Cmd::FullscreenToggle, app, host);
        }
    }

    bool playing() const {
        const PlayerState& player = app.player();
        return player.loaded && !player.paused && !player.atEnd;
    }

    void showButtons(bool libraryShown, bool fullscreen) {
        const bool loaded = !app.stopped(), files = !app.playlist().empty(), running = loaded && !app.player().paused && !app.player().atEnd;
        for (const int id : {Id::Previous, Id::Next}) transport->update(id, [files](auto& b) { b.enabled = files; });
        transport->update(Id::Play, [&](auto& b) {
            b.enabled = files;
            b.icon = running ? Icon::Pause : Icon::Play;
            b.tooltip = running ? L"Pause" : L"Play";
        });
        stop->update(Id::Stop, [loaded](auto& b) { b.enabled = loaded; });
        modes->update(Id::List, [&](auto& b) { b.on = libraryShown; });
        for (ButtonGroup* g : {tools, toolsNarrow})
            g->update(Id::Fullscreen, [&](auto& b) {
                b.enabled = loaded;
                b.icon = fullscreen ? Icon::FullscreenExit : Icon::FullscreenEnter;
                b.tooltip = fullscreen ? L"Leave full screen" : L"Full screen";
            });
    }

    void showRepeat() {
        const RepeatMode mode = app.playlist().repeat();
        modes->update(Id::Repeat, [mode](auto& b) {
            b.icon = mode == RepeatMode::One ? Icon::RepeatOne : Icon::Repeat;
            b.on = mode != RepeatMode::Off;
            b.tooltip = repeatText(mode);
        });
    }

    void showLoop() {
        const AbLoop& loop = app.loop();
        const bool loaded = !app.stopped();
        modes->update(Id::Ab, [&](auto& b) {
            b.enabled = loaded;
            b.on = loop.active();
            b.text = loop.stage() == AbLoop::Stage::ASet ? L"A-" : L"A-B";
            b.tooltip = loop.active() ? L"End the A-B repeat" : loop.a() ? L"Set point B" : L"Repeat a section: set point A";
        });
        const double length = app.player().duration;
        const auto fraction = [length](std::optional<double> at) { return at && length > 0 ? std::optional(*at / length) : std::nullopt; };
        timeline->setMarkers(fraction(loop.a()), fraction(loop.b()));
    }

    void showVolume() {
        const int value = app.audio().volume;
        const bool muted = app.muted();
        speaker->update(Id::Mute, [&](auto& b) {
            b.icon = muted || value == 0 ? Icon::VolumeMute : value < 50 ? Icon::VolumeLow : Icon::VolumeHigh;
            b.tooltip = muted ? L"Sound on" : L"Mute";
        });
        volume->setValue(value);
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
        // Wide enough for the longest time of this file, so that nothing moves while it plays.
        const float width = length >= 3600 ? std::ceil(measureText(formatTime(length >= 36000 ? 88 * 3600 : 8 * 3600), TextStyle::Time)) + 4 : kElapsed;
        if (width != timeWidth) {
            timeWidth = width;
            bar.layout();
        }
    }

    // The engine reports every frame. Ten steps a second look the same and cost a sixth.
    bool worthShowing() const {
        if (!playing() || bar.interacting()) return true;
        const double passed = log::nowMs() - shownAt, moved = app.displayPosition() - shownPosition;
        return passed >= kRefreshMs || moved < 0 || moved > 1;
    }

    void arrange(Rect b) {
        const float y = std::floor(b.y + (b.h - kHeight) / 2);
        float x = b.x + kEdge;
        for (ButtonGroup* g : {transport, stop, modes}) {
            g->setBounds({x, y, g->preferredWidth(), kHeight});
            x += g->preferredWidth() + kGap;
        }
        x -= kGap;

        // What does not fit goes, in this order: volume text, effects, elapsed time. Then the volume slider gets shorter.
        bool showPercent = boosted, showEffects = true, showElapsed = true;
        float volumeWidth = kSlider;
        const auto room = [&] {
            const float left = x + kTextGap + (showElapsed ? timeWidth + kTextGap : 2);
            const float right = kEdge + kButton + (showEffects ? kButton : 0) + kGap + (showPercent ? kPercent : 0) + volumeWidth + 2 + kSpeaker + 2 + timeWidth + 4 + kTextGap;
            return b.right() - right - left;
        };
        for (bool* part : {&showPercent, &showEffects, &showElapsed}) if (room() < kShortestTimeline) *part = false;
        if (const float missing = kShortestTimeline - room(); missing > 0) volumeWidth = std::max(kSmallestVolume, kSlider - std::ceil(missing));

        elapsed->setVisible(showElapsed);
        tools->setVisible(showEffects);
        toolsNarrow->setVisible(!showEffects);
        percent->setVisible(showPercent);
        elapsed->setBounds({x + kTextGap, y, timeWidth, kHeight});
        const float from = x + kTextGap + (showElapsed ? timeWidth + kTextGap : 2), length = std::max(0.0f, room());

        ButtonGroup* last = showEffects ? tools : toolsNarrow;
        float right = b.right() - kEdge - last->preferredWidth();
        last->setBounds({right, y, last->preferredWidth(), kHeight});
        right -= kGap;
        if (showPercent) percent->setBounds({right -= kPercent, y, kPercent, kHeight});
        volume->setBounds({right -= volumeWidth, y, volumeWidth, kHeight});
        speaker->setBounds({right -= kSpeaker + 2, y, kSpeaker, kHeight});
        remaining->setBounds({right -= timeWidth + 4 + 2, y, timeWidth + 4, kHeight});
        timeline->setBounds({from, y, length, kHeight});
    }

    ControlBar& bar;
    App& app;
    CommandHost& host;
    const bool hud;
    ButtonGroup *transport, *stop, *modes, *speaker, *tools, *toolsNarrow;
    Label *elapsed, *percent;
    Timeline* timeline;
    RemainingTime* remaining;
    Slider* volume;
    float timeWidth = kElapsed;
    bool boosted = false;
    double shownAt = 0, shownPosition = 0;
};

ControlBar::ControlBar(App& app, CommandHost& host, bool hud) : impl_(std::make_unique<Impl>(*this, app, host, hud)) {}
ControlBar::~ControlBar() = default;

void ControlBar::refresh(uint32_t changes, bool libraryShown, bool fullscreen) {
    Impl& d = *impl_;
    if (changes == kPosition) {
        if (d.worthShowing()) d.showTimes();
        return;
    }
    d.showButtons(libraryShown, fullscreen);
    if (changes & kRepeat) d.showRepeat();
    if (changes & (kLoop | kPlayback | kCurrent)) d.showLoop();
    if (changes & kVolume) d.showVolume();
    if (changes & (kPosition | kPlayback | kCurrent)) d.showTimes();
}

bool ControlBar::interacting() const { return window() && GetCapture() == window()->hwnd(); }

void ControlBar::layout() { impl_->arrange(bounds_); }

void ControlBar::paint(Painter& p) {
    if (impl_->hud) return;
    p.gradient(bounds_, 0, theme::barTop, theme::barBottom);
    p.line({bounds_.x, bounds_.y + 0.5f}, {bounds_.right(), bounds_.y + 0.5f}, theme::divider);
    p.line({bounds_.x, bounds_.y + 1.5f}, {bounds_.right(), bounds_.y + 1.5f}, theme::barHighlight);
}

bool ControlBar::onWheel(const MouseEvent& e) { return impl_->volume->onWheel(e); }

}  // namespace atom
