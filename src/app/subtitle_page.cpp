#include <cmath>
#include "app/effects_pages.h"

namespace atom {
namespace {

using namespace ui;

constexpr double kTimingStep = 0.05;             // seconds

std::wstring timingText(double seconds) {
    const long ms = std::lround(seconds * 1000);
    return signedText(ms) + L" ms";
}

class SubtitlePage : public EffectsPage {
public:
    SubtitlePage(App& app, CommandHost& host) : app_(app) {
        constexpr float kTrack = EffectsTabs::kPageTop, kAdd = kTrack + 38, kTiming = kAdd + 38, kSize = kTiming + 38, kStep = 28, kValue = 72;
        trackName_ = caption(L"Track", kTrack);
        track_ = put<Dropdown>({kControls, kTrack, kPageRight - kControls, kLine});
        track_->onSelect = [this](int i) { if (i < static_cast<int>(ids_.size())) app_.selectTrack(TrackType::Subtitle, ids_[i]); };
        add_ = put<PushButton>({kControls, kAdd, 2 * kStep + kValue + 20, kLine}, L"Add subtitle file\u2026");
        add_->onClick = [this, &host] { runCommand(Cmd::AddSubtitle, app_, host); };

        timingName_ = caption(L"Timing", kTiming);
        earlier_ = step({kControls, kTiming, kStep, kLine}, Icon::Minus, L"50 ms earlier", -kTimingStep);
        timing_ = put<Label>({kControls + kStep, kTiming, kValue, kLine}, L"", TextStyle::Time, theme::text, Align::Center);
        later_ = step({kControls + kStep + kValue, kTiming, kStep, kLine}, Icon::Plus, L"50 ms later", kTimingStep);

        size_ = put<ValueSlider>(ValueSlider::place(kSize + (kLine - ValueSlider::kHeight) / 2), L"Size", ValueSlider::Range{50, 250, 100, 5}, percentText);
        size_->onChange = [this](double v) { change([v](VideoEffects& e) { e.subtitleScale = std::round(v) / 100; }); };
        resetButton(EffectsTabs::kResetTop, [this] { change([](VideoEffects& e) { e.subtitleDelay = 0; e.subtitleScale = 1; }); });
    }

    void refresh(uint32_t changes) override {
        if (changes & (kTracks | kPlayback | kCurrent)) refreshTracks();
        if (changes & kEffects) {
            timing_->setText(timingText(app_.effects().subtitleDelay));
            size_->setValue(app_.effects().subtitleScale * 100);
        }
    }

private:
    ButtonGroup* step(Rect place, Icon icon, std::wstring tooltip, double seconds) {
        auto* button = put<ButtonGroup>(place);
        button->setItems({{.id = 1, .icon = icon, .tooltip = std::move(tooltip), .width = place.w}});
        button->onClick = [this, seconds](int) { app_.nudgeSubtitle(seconds); };
        return button;
    }
    void change(const std::function<void(VideoEffects&)>& edit) {
        VideoEffects effects = app_.effects();
        edit(effects);
        app_.setEffects(effects);
    }
    void refreshTracks() {
        std::vector<int> ids{0};
        std::vector<std::wstring> names{L"Off"};
        int selected = 0;
        for (const Track& t : app_.player().tracks) {
            if (t.type != TrackType::Subtitle) continue;
            if (t.selected) selected = static_cast<int>(ids.size());
            ids.push_back(t.id);
            names.push_back(t.label);
        }
        const bool any = ids.size() > 1, loaded = app_.player().loaded;
        track_->placeholder = loaded ? L"This file has no subtitles" : L"No file is open";
        if (ids != ids_ || names != names_) {
            ids_ = std::move(ids);
            names_ = std::move(names);
            track_->setItems(names_, any ? selected : -1);
        }
        track_->select(any ? selected : -1);
        enable({trackName_, track_}, any);
        add_->setEnabled(app_.player().hasVideo);
        enable({timingName_, earlier_, timing_, later_}, loaded);
    }

    App& app_;
    std::vector<int> ids_;                       // of the dropdown's lines
    std::vector<std::wstring> names_;
    Label *trackName_, *timingName_, *timing_;
    Dropdown* track_;
    PushButton* add_;
    ButtonGroup *earlier_, *later_;
    ValueSlider* size_;
};

}  // namespace

std::unique_ptr<EffectsPage> makeSubtitlePage(App& app, CommandHost& host) { return std::make_unique<SubtitlePage>(app, host); }

}  // namespace atom
