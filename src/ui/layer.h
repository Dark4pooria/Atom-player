// A part of the widget tree with pixels of its own: it lies on glass above the window's other pixels and fades by itself.
#pragma once
#include "ui/glass.h"
#include "ui/window.h"

namespace ui {

// Its bounds are the glass box. Hidden at first. Shown or not is its visible(): a layer that is not shown takes no click, has no
// buffers and only remembers that it is out of date. A layer does not hold another layer.
class Layer : public Widget {
public:
    explicit Layer(float shadow = glass::barShadow);
    ~Layer() override;
    void show(int ms = 0);                        // fades in, 0: is there at once
    void hide(int ms);                            // takes no click from now on, gives its buffers back when it has gone
    bool shown() const { return visible(); }

    void setBounds(Rect) override;
    void paint(Painter&) override;                // glass, edge and shadow; the children come on top
    Layer* asLayer() final { return this; }

private:
    struct Impl;
    friend class Window;
    friend class Widget;
    std::unique_ptr<Impl> impl_;
    const float shadow_;
};

}  // namespace ui
