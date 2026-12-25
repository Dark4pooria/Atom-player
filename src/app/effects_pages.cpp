#include "app/effects_pages.h"

#include <cmath>

namespace atom {

using namespace ui;

std::wstring signedText(long value) { return (value > 0 ? L"+" : value < 0 ? L"\u2212" : L"") + std::to_wstring(std::abs(value)); }
std::wstring percentText(double percent) { return std::to_wstring(std::lround(percent)) + L" %"; }

// ---- EffectsPage -----------------------------------------------------------------------------------------------

void EffectsPage::layout() {
    for (const auto& [widget, r] : places_) widget->setBounds({bounds_.x + r.x, bounds_.y + r.y, r.w, r.h});
}

Label* EffectsPage::caption(std::wstring text, float y) { return put<Label>({kPageLeft, y, kControls - kPageLeft, kLine}, std::move(text)); }

PushButton* EffectsPage::resetButton(float y, std::function<void()> reset) {
    constexpr float kWidth = 68;
    auto* button = put<PushButton>({kPageRight - kWidth, y, kWidth, kLine}, L"Reset");
    button->onClick = std::move(reset);
    return button;
}

void EffectsPage::enable(std::initializer_list<Widget*> widgets, bool on) {
    for (Widget* w : widgets) w->setEnabled(on);
}

// ---- ValueSlider -----------------------------------------------------------------------------------------------

ValueSlider::ValueSlider(std::wstring name, Range range, std::wstring (*text)(double))
    : name_(emplace<Label>(std::move(name))), slider_(emplace<Slider>(range.min, range.max, range.normal, range.step)),
      value_(emplace<Label>(text(range.normal), TextStyle::Time, theme::textSecondary, Align::Right)), text_(text) {
    slider_->onGlass = true;
    if (range.normal > range.min) slider_->notch = range.normal;
    slider_->onChange = [this](double v) {
        value_->setText(text_(v));
        if (onChange) onChange(v);
    };
}

void ValueSlider::setValue(double v) {
    slider_->setValue(v);                        // keeps its own value while it is dragged
    value_->setText(text_(slider_->value()));
}

void ValueSlider::setEnabled(bool on) {
    Widget::setEnabled(on);
    for (Widget* w : {static_cast<Widget*>(name_), static_cast<Widget*>(slider_), static_cast<Widget*>(value_)}) w->setEnabled(on);
}

void ValueSlider::layout() {
    constexpr float kName = kControls - kPageLeft, kValue = 48;
    name_->setBounds({bounds_.x, bounds_.y, kName, bounds_.h});
    slider_->setBounds({bounds_.x + kName, bounds_.y, bounds_.w - kName - kValue, bounds_.h});
    value_->setBounds({bounds_.right() - kValue, bounds_.y, kValue, bounds_.h});
}

// ---- EffectsTabs -----------------------------------------------------------------------------------------------

EffectsTabs::EffectsTabs(std::vector<std::wstring> names, std::vector<std::unique_ptr<EffectsPage>> pages) {
    for (auto& page : pages) {
        pages_.push_back(page.get());
        adopt(std::move(page));
    }
    tabs_ = emplace<Segments>(std::move(names));     // last: the pages lie below it
    tabs_->onSelect = [this](int page) { show(page); };
    show(0);
}

void EffectsTabs::show(int page) {
    for (int i = 0; i < static_cast<int>(pages_.size()); ++i) pages_[i]->setVisible(i == page);
}

void EffectsTabs::refresh(uint32_t changes) {
    for (EffectsPage* page : pages_) page->refresh(changes);
}

void EffectsTabs::layout() {
    for (EffectsPage* page : pages_) page->setBounds(bounds_);
    tabs_->setBounds({bounds_.x + kPageLeft, bounds_.y + 2, kPageRight - kPageLeft, Segments::kHeight});
}

}  // namespace atom
