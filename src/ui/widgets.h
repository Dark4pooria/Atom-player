// The controls. Callbacks run on the UI thread after the widget has updated itself.
#pragma once
#include <span>
#include "ui/window.h"

namespace ui {

class Label : public Widget {
public:
    std::wstring text; TextStyle style = TextStyle::Body; Color color = theme::text; Align align = Align::Left; bool wrap = false;
    explicit Label(std::wstring t = L"", TextStyle s = TextStyle::Body, Color c = theme::text, Align a = Align::Left)
        : text(std::move(t)), style(s), color(c), align(a) {}
    void setText(std::wstring t);                // repaints only on change
    void paint(Painter&) override;
    bool hitTest(Point) const override { return false; }
};

// Joined buttons on one body.
class ButtonGroup : public Widget {
public:
    struct Item { int id = 0; std::optional<Icon> icon; std::wstring text; std::wstring tooltip; bool on = false; bool enabled = true; float width = 30; };
    std::function<void(int id)> onClick;
    void setItems(std::vector<Item>);
    void update(int id, std::function<void(Item&)>);   // repaints only on change
    float preferredWidth() const;
    bool flat = false;                                 // HUD look: no body until hovered
    void setEnabled(bool) override;
    void paint(Painter&) override;
    std::wstring tooltipAt(Point) const override;
    bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override;
    void onMouseUp(const MouseEvent&) override; void onMouseLeave() override; void onCaptureLost() override;
private:
    int indexAt(Point) const;
    std::vector<Item> items_; int hot_ = -1, down_ = -1;
};

// One button. Everything it shows is painted by a child that is larger than the button by the reach of its shadow, so that the window
// repaints the shadow too when only something beside the button has changed.
class Button : public Widget {
public:
    std::function<void()> onClick;
    explicit Button(bool withShadow);
    void setVisible(bool);
    void setEnabled(bool) override;
    void layout() override;
    bool onMouseDown(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override;
    void onMouseEnter() override; void onMouseLeave() override; void onCaptureLost() override;
protected:
    virtual void paintButton(Painter&, bool hovered, bool down) = 0;
    void repaint();                               // with the shadow
private:
    struct Body;
    void paintBody(Painter&);
    Body* body_; float reach_; bool down_ = false;
};

class PushButton : public Button {
public:
    std::wstring text; bool isDefault = false;    // default = the blue one, with a shadow
    std::optional<Icon> icon;                     // before the text
    explicit PushButton(std::wstring t) : Button(true), text(std::move(t)) {}
    void setText(std::wstring);
    float preferredWidth() const;
protected:
    void paintButton(Painter&, bool hovered, bool down) override;
};

// Play or pause: round, blue, 34 wide.
class PlayButton : public Button {
public:
    static constexpr float kSize = 34;
    PlayButton() : Button(true) {}
    void setPlaying(bool);
    bool hitTest(Point) const override;           // round
protected:
    void paintButton(Painter&, bool hovered, bool down) override;
private:
    bool playing_ = false;
};

// An icon alone. The bounds are the body, which shows while hovered.
class IconButton : public Button {
public:
    explicit IconButton(Icon icon, float iconSize = 16) : Button(false), icon_(icon), size_(iconSize) {}
    void setIcon(Icon);
    void setOn(bool);                             // blue ink
    bool on() const { return on_; }
    float hitInset = 6;                           // clickable that much around the drawing, also outside the bounds
    float preferredWidth() const { return size_ + 2 * hitInset; }
    bool hitTest(Point) const override;
protected:
    void paintButton(Painter&, bool hovered, bool down) override;
private:
    Icon icon_; float size_; bool on_ = false;
};

// One of a few words. Changes on release.
class Segments : public Widget {
public:
    std::function<void(int)> onSelect;
    explicit Segments(std::vector<std::wstring> names) : names_(std::move(names)) {}
    int selected() const { return selected_; } void select(int);
    float preferredWidth() const;
    static constexpr float kHeight = 27;
    Rect segmentBounds(int) const;
    void setEnabled(bool) override;
    void paint(Painter&) override;
    bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override;
    void onMouseLeave() override; void onCaptureLost() override;
private:
    int indexAt(Point) const;
    std::vector<std::wstring> names_; int selected_ = 0, hot_ = -1, down_ = -1;
};

// Minimise, maximise and close, 36 x 28 each, from the lower left of the bounds. Room to the right and above belongs to the button
// next to it: in a maximised window the bounds go into the corner of the screen.
class CaptionButtons : public Widget {
public:
    enum class Button { None, Minimize, Maximize, Close };
    static constexpr float kWidth = 36, kHeight = 28;
    std::function<void(Button)> onButton;
    explicit CaptionButtons(bool withMaximize = true);
    float preferredWidth() const { return kWidth * buttons_.size(); }
    Button buttonAt(Point) const;
    Rect buttonBounds(Button) const;              // where it is drawn
    void setMaximized(bool);                      // the middle one restores
    void setActive(bool);                         // of the window; quiet if not
    // Windows treats the middle button as part of the frame, so that it can offer its snap layouts there. The window passes on
    // what the pointer does to it.
    void maximizeHover(bool);
    void maximizePress(bool down);                // up while still hovered: a click
    void paint(Painter&) override;
    bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override;
    void onMouseLeave() override; void onCaptureLost() override;
private:
    void setHot(Button hot, Button down);
    std::vector<Button> buttons_; Button hot_ = Button::None, down_ = Button::None; bool maximized_ = false, active_ = true;
};

class Timeline : public Widget {
public:
    enum class Phase { Begin, Drag, End };
    std::function<void(double fraction, Phase)> onSeek;
    std::function<void(bool isA, double fraction, Phase)> onMarker;       // A or B dragged
    std::function<std::wstring(double fraction)> timeText;                // hover bubble text
    void setValue(double fraction);                                       // repaints only if the knob moves by half a pixel
    void setMarkers(std::optional<double> a, std::optional<double> b);
    void setSeekable(bool);
    bool onGlass = false;                                                 // a little lighter track
    Point pointAt(double fraction) const;                                 // on the track
    Rect gripBounds(bool isA) const;                                      // empty without this marker
    void paint(Painter&) override; std::wstring tooltipAt(Point) const override; std::optional<Point> bubbleAt(Point) const override;
    bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override;
    void onMouseEnter() override; void onMouseLeave() override; void onCaptureLost() override;
private:
    double fractionAt(Point) const;
    double value_ = 0; std::optional<double> a_, b_; bool seekable_ = false; int drag_ = 0; std::optional<float> hoverX_;
};

class Slider : public Widget {
public:
    std::function<void(double)> onChange;         // while dragging, on wheel, on click, on reset
    Slider(double min, double max, double def, double wheelStep, bool vertical = false);
    void setValue(double); double value() const { return value_; }
    std::optional<double> notch;                  // tick mark that the knob snaps to (100 % volume, 0 dB)
    std::function<std::wstring(double)> valueText; // tooltip while dragging
    bool quiet = false;                           // grey instead of blue, the knob only while hovered: volume
    bool onGlass = false;                         // a little lighter
    Point pointAt(double value) const;            // where the knob is at this value
    void setEnabled(bool) override;
    void paint(Painter&) override; std::wstring tooltipAt(Point) const override; std::optional<Point> bubbleAt(Point) const override;
    bool onMouseDown(const MouseEvent&) override;   // double click = default
    void onMouseMove(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override; bool onWheel(const MouseEvent&) override;
    void onMouseEnter() override; void onMouseLeave() override; void onCaptureLost() override;
private: double min_, max_, def_, step_, value_, wheelRest_ = 0; bool vertical_, dragging_ = false; void setFrom(Point); void change(double);
};

class Checkbox : public Widget {
public:
    std::wstring text; std::function<void(bool)> onChange;
    Checkbox(std::wstring t, bool on = false) : text(std::move(t)), on_(on) {}
    bool checked() const { return on_; } void setChecked(bool);
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override;
private: bool on_, down_ = false;
};

// Outlined tabs. Segments replace them.
class Tabs : public Widget {
public:
    std::function<void(int)> onSelect;
    explicit Tabs(std::vector<std::wstring> names) : names_(std::move(names)) {}
    int selected() const { return selected_; } void select(int);
    float preferredWidth() const;
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override;
private: std::vector<std::wstring> names_; int selected_ = 0;
};

class Dropdown : public Widget {
public:
    std::function<void(int)> onSelect;
    void setItems(std::vector<std::wstring>, int selected);   // selected -1 = shows placeholder; closes a menu with other lines
    std::wstring placeholder; int selected() const { return selected_; } void select(int);
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override;   // opens a ui::Menu
private: std::vector<std::wstring> items_; int selected_ = -1; bool open_ = false;
};

class ProgressBar : public Widget { public: void setValue(double fraction); void paint(Painter&) override; private: double value_ = 0; };

// Text is typed at the end; Backspace deletes, Ctrl+Backspace and Esc clear, Ctrl+V pastes one line.
// The window routes WM_CHAR and keys to it while focused(); Left/Right are never consumed. Input methods are on only then.
class SearchField : public Widget {
public:
    std::function<void(const std::wstring&)> onChange;
    const std::wstring& text() const { return text_; } void setText(std::wstring);
    std::wstring shortcut = L"Ctrl F";            // shown as a key at the right while there is no text
    Rect clearBounds() const;
    bool focused() const { return focused_; } void setFocused(bool);
    bool onChar(wchar_t); bool onKey(WPARAM vk, bool ctrl);
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override; HCURSOR cursorAt(Point) const override;
    void onTimer() override;                      // caret
private: std::wstring text_; bool focused_ = false, caret_ = true; void edit(std::wstring);
};

// Virtual list: fixed row height, multi-select, drag reorder, scroll bar that shows on hover or scroll.
class ListView : public Widget {
public:
    struct Model {
        virtual ~Model() = default;
        virtual size_t count() const = 0;
        virtual void paintRow(Painter&, size_t row, Rect, bool selected, bool hovered) = 0;   // content only, the body is done; the Rect is that body
    };
    Model* model = nullptr;
    bool reorderable = false;
    std::function<void(size_t row)> onActivate;                              // double click or Enter
    std::function<void(std::vector<size_t> rows, size_t before)> onReorder;
    std::function<void(std::vector<size_t> rows)> onDelete;
    std::function<void(std::vector<size_t> rows, POINT screen)> onContextMenu;
    std::function<void()> onSelectionChanged;
    void modelChanged();                          // keeps the scroll position, drops out-of-range selection
    void setSelection(std::vector<size_t>); std::vector<size_t> selection() const;
    void scrollTo(size_t row);
    Rect rowBounds(size_t row) const;             // where it is now, also outside the view
    std::optional<size_t> dropIndexAt(Point) const;            // for files dragged in from Explorer
    void setDropMarker(std::optional<size_t> before);
    bool onKey(WPARAM vk, bool ctrl, bool shift);              // Up, Down, Home, End, PgUp, PgDn, Enter, Delete, Ctrl+A
    bool windowActive = true;                                  // selection colour
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override;
    void onMouseUp(const MouseEvent&) override; bool onWheel(const MouseEvent&) override; void onMouseLeave() override; void onCaptureLost() override;
    void layout() override; void onTimer() override;
    ListView(); ~ListView() override;
private: struct Impl; std::unique_ptr<Impl> impl_;
};

}  // namespace ui
