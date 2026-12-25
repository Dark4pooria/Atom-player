#include <array>
#include <cmath>
#include "app/effects_pages.h"

namespace atom {
namespace {

struct Adjustment { const wchar_t* name; int PictureSettings::*value; };
constexpr std::array<Adjustment, 5> kAdjustments{{{L"Brightness", &PictureSettings::brightness}, {L"Contrast", &PictureSettings::contrast},
                                                  {L"Saturation", &PictureSettings::saturation}, {L"Gamma", &PictureSettings::gamma}, {L"Hue", &PictureSettings::hue}}};

class PicturePage : public EffectsPage {
public:
    explicit PicturePage(App& app) : app_(app) {
        float y = EffectsTabs::kPageTop + 1;
        for (size_t i = 0; i < kAdjustments.size(); ++i, y += 34) {
            sliders_[i] = put<ValueSlider>(ValueSlider::place(y), kAdjustments[i].name, ValueSlider::Range{-100, 100, 0, 1},
                                           [](double v) { return signedText(std::lround(v)); });
            sliders_[i]->onChange = [this, i](double v) {
                VideoEffects effects = app_.effects();
                effects.picture.*kAdjustments[i].value = static_cast<int>(std::lround(v));
                app_.setEffects(effects);
            };
        }
        resetButton(EffectsTabs::kResetTop, [this] { app_.resetPicture(); });
    }
    void refresh(uint32_t changes) override {
        if (!(changes & kEffects)) return;
        for (size_t i = 0; i < kAdjustments.size(); ++i) sliders_[i]->setValue(app_.effects().picture.*kAdjustments[i].value);
    }
private:
    App& app_;
    std::array<ValueSlider*, kAdjustments.size()> sliders_{};
};

}  // namespace

std::unique_ptr<EffectsPage> makePicturePage(App& app) { return std::make_unique<PicturePage>(app); }

}  // namespace atom
