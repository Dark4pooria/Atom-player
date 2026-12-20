// The pages of the two effects panels and what they are made of. Pages show the App's state and change it at once;
// setting a control from code reports nothing back, so a page never answers itself.
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "app/app.h"
#include "app/commands.h"
#include "ui/widgets.h"

namespace atom {

// Every page covers the panel's whole content area; its places are relative to that area, below the tabs.
inline constexpr ui::Size kEffectsPanel{404, 268};

class EffectsPage : public ui::Widget {
public:
    virtual void refresh(uint32_t changes) = 0;
    void layout() final;
protected:
    template <class T, class... A> T* put(ui::Rect place, A&&... args) {
        T* widget = emplace<T>(std::forward<A>(args)...);
        places_.emplace_back(widget, place);
        return widget;
    }
    ui::Label* caption(std::wstring text, float y);        // name of a line, at the left edge
    ui::PushButton* resetButton(std::function<void()>);
    static void enable(std::initializer_list<ui::Widget*>, bool);
private:
    std::vector<std::pair<ui::Widget*, ui::Rect>> places_;
};

// One line: name, slider, value.
class ValueSlider : public ui::Widget {
public:
    struct Range { double min, max, normal, step; };
    static constexpr float kHeight = 22;
    static ui::Rect place(float y) { return {20, y, 364, kHeight}; }
    ValueSlider(std::wstring name, Range, std::wstring (*text)(double));
    std::function<void(double)> onChange;
    void setValue(double);
    void setEnabled(bool) override;
    void layout() override;
private:
    ui::Label* name_; ui::Slider* slider_; ui::Label* value_;
    std::wstring (*text_)(double);
};

class EffectsTabs : public ui::Widget {
public:
    EffectsTabs(std::vector<std::wstring> names, std::vector<std::unique_ptr<EffectsPage>> pages);
    void refresh(uint32_t changes);
    void layout() override;
private:
    void show(int page);
    ui::Tabs* tabs_ = nullptr;
    std::vector<EffectsPage*> pages_;
};

std::unique_ptr<EffectsPage> makePicturePage(App&);
std::unique_ptr<EffectsPage> makeGeometryPage(App&);
std::unique_ptr<EffectsPage> makeSubtitlePage(App&, CommandHost&);
std::unique_ptr<EffectsPage> makeBoostPage(App&);
std::unique_ptr<EffectsPage> makeEqualizerPage(App&);

// "+12", "0", "−12"
std::wstring signedText(long value);
std::wstring percentText(double percent);

}  // namespace atom
