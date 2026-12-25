// The small glass sign that says what a key or a click has just done: "+10 s", "Volume 85 %". One at a time, a new one replaces it.
#pragma once
#include "app/message.h"
#include "app/places.h"
#include "ui/layer.h"

namespace atom {

class Sign : public ui::Layer {
public:
    void say(const Message&);                               // there at once, stays message.ms after the last one. The same serial again: nothing
    // overVideo: skips beside the middle of the area, on the side they lead to; all else in its corner under the glass title, or under
    // the menu row while that is shown. Otherwise everything in the middle of the lower edge of the area.
    void place(ui::Rect area, bool overVideo, bool menuRow = false);
    const Message& message() const { return message_; }
    void places(const PlaceSink&) const;

    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override { return false; }        // clicks go to the film
    void onTimer() override;
private:
    bool isSkip() const { return message_.kind <= Message::Kind::End; }
    bool isBack() const { return message_.kind == Message::Kind::Back || message_.kind == Message::Kind::Start; }
    ui::Rect box() const;
    Message message_;
    ui::Rect area_{};
    bool overVideo_ = true, menuRow_ = false;
    float width_ = 0, tail_ = 0;                            // tail: of the words that stay when a long name is cut
    size_t tailAt_ = std::wstring::npos;
};

}  // namespace atom
