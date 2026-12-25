#include <algorithm>
#include <array>
#include <cmath>
#include "app/effects_pages.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kBoost = 0, kLouder = 46, kEqualizer = 96;             // tops of the lines
constexpr float kBandsTop = 138, kBandsHeight = 184, kNames = 327;     // the sliders and what stands below them
constexpr float kKnob = 5;                                             // the knob's centre stops so far before either end
constexpr float kPreamp = 79, kFirstBand = 118, kBandStep = 29, kSliderWidth = 26;

std::wstring frequencyText(int hz) { return hz < 1000 ? std::to_wstring(hz) : std::to_wstring(hz / 1000) + L"K"; }
std::wstring gainText(double db) { return signedText(std::lround(db)) + L" dB"; }

// A value on blue, as wide as it is long, at the right end of its place.
class ValuePill : public Label {
public:
    ValuePill() : Label(L"", TextStyle::Heading, theme::accentPillText, Align::Center) {}
    void paint(Painter& p) override {
        constexpr float kPadding = 7, kHeight = 17, kRadius = 6;
        const float w = std::ceil(measureText(text, style)) + 2 * kPadding;
        const Rect body{bounds_.right() - w, bounds_.y + std::floor((bounds_.h - kHeight) / 2), w, kHeight};
        p.fillRounded(body, kRadius, theme::accentPill);
        p.text(text, body, style, color, align);
    }
};

// Boost above, equalizer below.
class AudioPage : public EffectsPage {
public:
    explicit AudioPage(App& app) : app_(app) {
        put<Label>({kPageLeft, kBoost, 100, 20}, L"Boost");
        value_ = put<ValuePill>({kPageRight - 100, kBoost, 100, 20});
        volume_ = put<Slider>({kPageLeft, kBoost + 18, kPageRight - kPageLeft, 22}, 0, kMaxVolume, 100, 5);
        volume_->notch = 100;
        volume_->onGlass = true;
        volume_->onChange = [this](double v) { app_.setVolume(static_cast<int>(std::lround(v))); };
        louder_ = put<Label>({kPageLeft, kLouder - 1, 296, 30}, L"Above 100 % the sound is made louder than it was recorded. A limiter keeps loud parts from distorting.",
                             TextStyle::Small, theme::textSecondary);
        louder_->wrap = true;
        resetButton(kLouder, [this] { app_.setVolume(100); });

        put<Label>({kPageLeft, kEqualizer, 70, kLine}, L"Equalizer");
        enabled_ = put<Checkbox>({kPageLeft + 74, kEqualizer, 76, kLine}, L"Enable");
        enabled_->onChange = [this](bool on) { change([on](AudioSettings& a) { a.eqEnabled = on; }); };
        presets_ = put<Dropdown>({176, kEqualizer, 136, kLine});
        presets_->placeholder = L"Custom";
        std::vector<std::wstring> names;
        for (const EqPreset& preset : eqPresets()) names.push_back(preset.name);
        presets_->setItems(std::move(names), -1);
        presets_->onSelect = [this](int i) { apply(eqPresets()[i]); };
        resetButton(kEqualizer, [this] { apply(eqPresets().front()); });

        const float scale = std::ceil(std::max(measureText(L"+20 dB", TextStyle::Small), measureText(L"\u221220 dB", TextStyle::Small)));
        for (const auto& [text, db] : {std::pair{L"+20 dB", 20}, std::pair{L"0 dB", 0}, std::pair{L"\u221220 dB", -20}})
            labels_.push_back(put<Label>({kPageLeft, lineOf(db) - 8, scale, 16}, text, TextStyle::Small, theme::textSecondary, Align::Right));
        preamp_ = gain(kPreamp, L"Preamp", 50);
        preamp_->onChange = [this](double v) { change([v](AudioSettings& a) { a.preampDb = std::round(v * 10) / 10; }); };
        for (int i = 0; i < kEqBands; ++i) {
            bands_[i] = gain(kFirstBand + kBandStep * i, frequencyText(kEqFrequencies[i]), kBandStep);
            bands_[i]->onChange = [this, i](double v) { change([&](AudioSettings& a) { a.bandsDb[i] = std::round(v * 10) / 10; }); };
        }
    }

    void refresh(uint32_t changes) override {
        if (!(changes & (kVolume | kEffects))) return;
        const AudioSettings& audio = app_.audio();
        volume_->setValue(audio.volume);
        value_->setText(app_.muted() ? L"Muted" : percentText(audio.volume));
        louder_->setVisible(audio.volume > 100);

        enabled_->setChecked(audio.eqEnabled);
        preamp_->setValue(audio.preampDb);
        for (int i = 0; i < kEqBands; ++i) bands_[i]->setValue(audio.bandsDb[i]);
        const auto same = std::ranges::find_if(eqPresets(), [&](const EqPreset& p) { return p.preampDb == audio.preampDb && p.bandsDb == audio.bandsDb; });
        presets_->select(same == eqPresets().end() ? -1 : static_cast<int>(same - eqPresets().begin()));
        enable({presets_, preamp_}, audio.eqEnabled);
        for (Slider* s : bands_) s->setEnabled(audio.eqEnabled);
        for (Label* l : labels_) l->setEnabled(audio.eqEnabled);
    }

private:
    static float lineOf(double db) { return static_cast<float>(kBandsTop + kKnob + (kEqRangeDb - db) / (2 * kEqRangeDb) * (kBandsHeight - 2 * kKnob)); }

    Slider* gain(float middle, const std::wstring& name, float nameWidth) {
        auto* slider = put<Slider>({middle - kSliderWidth / 2, kBandsTop, kSliderWidth, kBandsHeight}, -kEqRangeDb, kEqRangeDb, 0.0, 1.0, true);
        slider->notch = 0;
        slider->onGlass = true;
        slider->valueText = gainText;
        labels_.push_back(put<Label>({middle - nameWidth / 2, kNames, nameWidth, 16}, name, TextStyle::Small, theme::textSecondary, Align::Center));
        return slider;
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
    ValuePill* value_;
    Slider *volume_, *preamp_;
    Label* louder_;
    Checkbox* enabled_;
    Dropdown* presets_;
    std::array<Slider*, kEqBands> bands_{};
    std::vector<Label*> labels_;                 // of the equalizer
};

}  // namespace

std::unique_ptr<EffectsPage> makeAudioPage(App& app) { return std::make_unique<AudioPage>(app); }

}  // namespace atom
