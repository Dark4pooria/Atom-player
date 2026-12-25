#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include "app/effects_pages.h"

namespace atom {
namespace {

using namespace ui;

struct Side { const wchar_t* name; double CropSettings::*value; };
constexpr std::array<Side, 4> kSides{{{L"Crop left", &CropSettings::left}, {L"Crop top", &CropSettings::top},
                                      {L"Crop right", &CropSettings::right}, {L"Crop bottom", &CropSettings::bottom}}};
constexpr double kMostCrop = 45;                 // percent

struct Aspect { const wchar_t* name; const char* value; };
constexpr Aspect kAspects[] = {{L"Default", ""}, {L"16:9", "16:9"}, {L"4:3", "4:3"}, {L"2.35:1", "2.35:1"}, {L"1:1", "1:1"}};

enum : int { kLeft = 1, kRight, kHalf, kMirrorH, kMirrorV };

class GeometryPage : public EffectsPage {
public:
    explicit GeometryPage(App& app) : app_(app) {
        constexpr float kTop = EffectsTabs::kPageTop, kLast = EffectsTabs::kResetTop;
        captions_[0] = caption(L"Rotate", kTop);
        turn_ = put<ButtonGroup>({kControls, kTop, 100, kLine});
        turn_->setItems({{.id = kLeft, .icon = Icon::RotateLeft, .tooltip = L"Rotate left", .width = 30}, {.id = kRight, .icon = Icon::RotateRight, .tooltip = L"Rotate right", .width = 30},
                         {.id = kHalf, .text = L"180\u00B0", .tooltip = L"Turn upside down", .width = 40}});
        turn_->onClick = [this](int id) { app_.rotateBy(id == kLeft ? -90 : id == kRight ? 90 : 180); };
        angle_ = put<Label>({kControls + 110, kTop, 40, kLine}, L"", TextStyle::Time, theme::textSecondary);
        captions_[1] = put<Label>({kPageRight - 130, kTop, 60, kLine}, L"Mirror", TextStyle::Body, theme::text, Align::Right);
        mirror_ = put<ButtonGroup>({kPageRight - 60, kTop, 60, kLine});
        mirror_->setItems({{.id = kMirrorH, .icon = Icon::MirrorHorizontal, .tooltip = L"Mirror horizontally", .width = 30},
                           {.id = kMirrorV, .icon = Icon::MirrorVertical, .tooltip = L"Mirror vertically", .width = 30}});
        mirror_->onClick = [this](int id) {
            change([id](VideoEffects& e) { bool& side = id == kMirrorH ? e.mirrorH : e.mirrorV; side = !side; });
        };
        float y = kTop + 41;
        for (size_t i = 0; i < kSides.size(); ++i, y += 33) {
            crop_[i] = put<ValueSlider>(ValueSlider::place(y), kSides[i].name, ValueSlider::Range{0, kMostCrop, 0, 1}, percentText);
            crop_[i]->onChange = [this, i](double v) { change([&](VideoEffects& e) { e.crop.*kSides[i].value = std::round(v) / 100; }); };
        }
        captions_[2] = caption(L"Aspect ratio", kLast);
        aspect_ = put<Dropdown>({kControls, kLast, 162, kLine});
        std::vector<std::wstring> names;
        for (const Aspect& a : kAspects) names.push_back(a.name);
        aspect_->setItems(std::move(names), 0);
        aspect_->onSelect = [this](int i) { change([i](VideoEffects& e) { e.aspect = kAspects[i].value; }); };
        reset_ = resetButton(kLast, [this] { app_.resetGeometry(); });
    }

    void refresh(uint32_t changes) override {
        if (!(changes & (kEffects | kPlayback | kCurrent))) return;
        const VideoEffects& e = app_.effects();
        angle_->setText(std::to_wstring(e.rotation) + L"\u00B0");
        mirror_->update(kMirrorH, [&](ButtonGroup::Item& item) { item.on = e.mirrorH; });
        mirror_->update(kMirrorV, [&](ButtonGroup::Item& item) { item.on = e.mirrorV; });
        for (size_t i = 0; i < kSides.size(); ++i) crop_[i]->setValue(e.crop.*kSides[i].value * 100);
        const auto* aspect = std::ranges::find(kAspects, e.aspect, &Aspect::value);
        aspect_->select(aspect == std::end(kAspects) ? -1 : static_cast<int>(aspect - kAspects));

        const bool video = app_.player().hasVideo;       // these belong to the open file
        enable({turn_, angle_, mirror_, aspect_, reset_}, video);
        for (Label* l : captions_) l->setEnabled(video);
        for (ValueSlider* s : crop_) s->setEnabled(video);
    }

private:
    void change(const std::function<void(VideoEffects&)>& edit) {
        VideoEffects effects = app_.effects();
        edit(effects);
        app_.setEffects(effects);
    }
    App& app_;
    std::array<Label*, 3> captions_{};
    ButtonGroup *turn_, *mirror_;
    Label* angle_;
    std::array<ValueSlider*, kSides.size()> crop_{};
    Dropdown* aspect_;
    PushButton* reset_;
};

}  // namespace

std::unique_ptr<EffectsPage> makeGeometryPage(App& app) { return std::make_unique<GeometryPage>(app); }

}  // namespace atom
