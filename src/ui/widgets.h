// VLC-for-macOS style controls. Callbacks run on the UI thread after the widget has updated itself.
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

// Grey joined buttons, as in the transport group.
class ButtonGroup : public Widget {
public:
    struct Item { int id = 0; std::optional<Icon> icon; std::wstring text; std::wstring tooltip; bool on = false; bool enabled = true; float width = 30; };
    std::function<void(int id)> onClick;
    void setItems(std::vector<Item>);
    void update(int id, std::function<void(Item&)>);   // repaints only on change
    float preferredWidth() const;
    bool flat = false;                                 // HUD look: no body until hovered
    void paint(Painter&) override;
    std::wstring tooltipAt(Point) const override;
    bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override;
    void onMouseUp(const MouseEvent&) override; void onMouseLeave() override; void onCaptureLost() override;
private:
    int indexAt(Point) const;
    std::vector<Item> items_; int hot_ = -1, down_ = -1;
};

class PushButton : public Widget {
public:
    std::wstring text; std::function<void()> onClick; bool isDefault = false;   // default = lighter fill
    explicit PushButton(std::wstring t) : text(std::move(t)) {}
    void setText(std::wstring);
    float preferredWidth() const;
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override; void onMouseMove(const MouseEvent&) override;
    void onMouseUp(const MouseEvent&) override; void onMouseEnter() override; void onMouseLeave() override; void onCaptureLost() override;
private: bool down_ = false;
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
    void paint(Painter&) override; std::wstring tooltipAt(Point) const override; std::optional<Point> bubbleAt(Point) const override;
    bool onMouseDown(const MouseEvent&) override;   // double click = default
    void onMouseMove(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override; bool onWheel(const MouseEvent&) override;
    void onMouseEnter() override; void onMouseLeave() override; void onCaptureLost() override;
private: double min_, max_, def_, step_, value_, wheelRest_ = 0; bool vertical_, dragging_ = false; void setFrom(Point); void change(double); Point knobCenter() const;
};

class Checkbox : public Widget {
public:
    std::wstring text; std::function<void(bool)> onChange;
    Checkbox(std::wstring t, bool on = false) : text(std::move(t)), on_(on) {}
    bool checked() const { return on_; } void setChecked(bool);
    void paint(Painter&) override; bool onMouseDown(const MouseEvent&) override; void onMouseUp(const MouseEvent&) override;
private: bool on_, down_ = false;
};

// Outlined tabs, as in VLC's Audio Effects panel.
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

// Search field. Text is typed at the end; Backspace deletes, Ctrl+Backspace and Esc clear, Ctrl+V pastes one line.
// The window routes WM_CHAR and keys to it while focused(); Left/Right are never consumed. Input methods are on only then.
class SearchField : public Widget {
public:
    std::function<void(const std::wstring&)> onChange;
    const std::wstring& text() const { return text_; } void setText(std::wstring);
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
        virtual void paintRow(Painter&, size_t row, Rect, bool selected, bool hovered) = 0;   // content only, background is done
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
