#include <algorithm>
#include <array>
#include <cmath>
#include "app/effects_pages.h"

namespace atom {
namespace {

using namespace ui;

// ---- Boost -----------------------------------------------------------------------------------------------------

class BoostPage : public EffectsPage {
public:
    explicit BoostPage(App& app) : app_(app) {
        value_ = put<Label>({20, 58, 364, 30}, L"", TextStyle::Display, theme::text, Align::Center);
        put<VolumeIcon>({kLeft - 26, 104, 18, 22}, Icon::VolumeLow);
        put<VolumeIcon>({kLeft + kWidth + 8, 104, 18, 22}, Icon::VolumeHigh);
        volume_ = put<Slider>({kLeft, 104, kWidth, 22}, 0, kMaxVolume, 100, 5);
        volume_->notch = 100;
        volume_->onChange = [this](double v) { app_.setVolume(static_cast<int>(std::lround(v))); };
        constexpr float kMark = 60, kEnd = 5;            // the knob's centre stops 5 before either end
        const std::pair<const wchar_t*, float> marks[] = {{L"0 %", kLeft + kEnd}, {L"100 %", kLeft + kWidth / 2}, {L"200 %", kLeft + kWidth - kEnd}};
        for (const auto& [text, x] : marks) put<Label>({x - kMark / 2, 128, kMark, 16}, text, TextStyle::Small, theme::textSecondary, Align::Center);
        auto* note = put<Label>({52, 164, 300, 50}, L"Above 100 % the sound is made louder than it was recorded. A limiter keeps loud parts from distorting.",
                                TextStyle::Body, theme::textSecondary, Align::Center);
        note->wrap = true;
        resetButton([this] { app_.setVolume(100); });
    }
    void refresh(uint32_t changes) override {
        if (!(changes & kVolume)) return;
        volume_->setValue(app_.audio().volume);
        value_->setText(app_.muted() ? L"Muted" : percentText(app_.audio().volume));
    }
private:
    struct VolumeIcon : Widget {
        explicit VolumeIcon(Icon i) : icon(i) {}
        void paint(Painter& p) override { p.icon(icon, bounds_.centered(16, 16), theme::glyph); }
        bool hitTest(Point) const override { return false; }
        Icon icon;
    };
    static constexpr float kLeft = 62, kWidth = 280;
    App& app_;
    Label* value_;
    Slider* volume_;
};

// ---- Equalizer -------------------------------------------------------------------------------------------------

constexpr float kBandsTop = 84, kBandsHeight = 120, kSliderWidth = 26, kKnob = 6;

std::wstring frequencyText(int hz) { return hz < 1000 ? std::to_wstring(hz) : std::to_wstring(hz / 1000) + L"K"; }
std::wstring gainText(double db) { return signedText(std::lround(db)) + L" dB"; }

class EqualizerPage : public EffectsPage {
public:
    explicit EqualizerPage(App& app) : app_(app) {
        enabled_ = put<Checkbox>({20, 46, 90, 20}, L"Enable");
        enabled_->onChange = [this](bool on) { change([on](AudioSettings& a) { a.eqEnabled = on; }); };
        presets_ = put<Dropdown>({222, 46, 162, 21});
        presets_->placeholder = L"Custom";
        std::vector<std::wstring> names;
        for (const EqPreset& preset : eqPresets()) names.push_back(preset.name);
        presets_->setItems(std::move(names), -1);
        presets_->onSelect = [this](int i) { apply(eqPresets()[i]); };

        preamp_ = gain(20, L"Preamp");
        preamp_->onChange = [this](double v) { change([v](AudioSettings& a) { a.preampDb = std::round(v * 10) / 10; }); };
        for (int i = 0; i < kEqBands; ++i) {
            bands_[i] = gain(88.0f + 29 * i, frequencyText(kEqFrequencies[i]));
            bands_[i]->onChange = [this, i](double v) { change([&](AudioSettings& a) { a.bandsDb[i] = std::round(v * 10) / 10; }); };
        }
        for (const auto& [text, db] : {std::pair{L"+20 dB", 20}, std::pair{L"0 dB", 0}, std::pair{L"\u221220 dB", -20}})
            labels_.push_back(put<Label>({44, lineOf(db) - 8, 44, 16}, text, TextStyle::Small, theme::textSecondary, Align::Right));
        resetButton([this] { apply(eqPresets().front()); });
    }

    void refresh(uint32_t changes) override {
        if (!(changes & (kVolume | kEffects))) return;
        const AudioSettings& audio = app_.audio();
        enabled_->setChecked(audio.eqEnabled);
        preamp_->setValue(audio.preampDb);
        for (int i = 0; i < kEqBands; ++i) bands_[i]->setValue(audio.bandsDb[i]);
        const auto same = std::ranges::find_if(eqPresets(), [&](const EqPreset& p) { return p.preampDb == audio.preampDb && p.bandsDb == audio.bandsDb; });
        presets_->select(same == eqPresets().end() ? -1 : static_cast<int>(same - eqPresets().begin()));

        enable({presets_, preamp_}, audio.eqEnabled);
        for (Slider* s : bands_) s->setEnabled(audio.eqEnabled);
        for (Label* l : labels_) l->setEnabled(audio.eqEnabled);
    }

    void paint(Painter& p) override {                    // a small scale beside every slider, as in VLC
        for (const Slider* s : bands_) paintScale(p, s->bounds());
        paintScale(p, preamp_->bounds());
    }

private:
    static float lineOf(double db) { return static_cast<float>(kBandsTop + kKnob + (kEqRangeDb - db) / (2 * kEqRangeDb) * (kBandsHeight - 2 * kKnob)); }

    Slider* gain(float x, const std::wstring& name) {
        auto* slider = put<Slider>({x, kBandsTop, kSliderWidth, kBandsHeight}, -kEqRangeDb, kEqRangeDb, 0.0, 1.0, true);
        slider->notch = 0;
        slider->valueText = gainText;
        labels_.push_back(put<Label>({x - 12, 209, 50, 16}, name, TextStyle::Small, theme::textSecondary, Align::Center));
        return slider;
    }
    void paintScale(Painter& p, Rect slider) const {
        const float x = slider.x + slider.w / 2 + 6;
        for (int db = -20; db <= 20; db += 5)
            if (db) p.line({x, bounds_.y + lineOf(db)}, {x + 2, bounds_.y + lineOf(db)}, rgb(0x5A5A5A));
    }
    void apply(const EqPreset& preset) {
        change([&](AudioSettings& a) { a.preampDb = preset.preampDb; a.bandsDb = preset.bandsDb; });
    }
    void change(const std::function<void(AudioSettings&)>& edit) {
        AudioSettings audio = app_.audio();
        edit(audio);
        app_.setAudio(audio);
    }

    App& app_;
    Checkbox* enabled_;
    Dropdown* presets_;
    Slider* preamp_;
    std::array<Slider*, kEqBands> bands_{};
    std::vector<Label*> labels_;
};

}  // namespace

std::unique_ptr<EffectsPage> makeBoostPage(App& app) { return std::make_unique<BoostPage>(app); }
std::unique_ptr<EffectsPage> makeEqualizerPage(App& app) { return std::make_unique<EqualizerPage>(app); }

}  // namespace atom
