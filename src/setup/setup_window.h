// The window that installing and removing share: a strip to drag it by, a card with icon, two texts, options or progress, two buttons
// below it, full keyboard use.
#pragma once
#include "app/places.h"
#include "setup/setup_controls.h"
#include "setup/worker.h"

namespace atom::setup {

class SetupWindow : public ui::Window {
public:
    bool open(int show);                                   // SW_..., in the middle of the screen with the pointer
    void run();                                            // until the window is closed
    // For tests: where everything on show is, and what is written there. Names: minimize close card icon headline message progress
    // status primary secondary, and those of the options.
    virtual void places(const PlaceSink&) const;
    virtual std::vector<Words> texts() const;
protected:
    enum class Page { Options, Progress, Result };
    struct Action { std::wstring text; std::function<void()> press; };       // no text: no button

    SetupWindow(std::wstring title, ui::Size size) : title_(std::move(title)), size_(size) {}

    // For the two kinds of setup
    virtual void addOptions() = 0;                         // once; adds widgets with addStop() where the keyboard can go
    virtual float optionsHeight() const = 0;
    virtual void placeOptions(ui::Rect) = 0;               // at the lower end of the card
    virtual void showOptions(bool) = 0;
    virtual void begin() = 0;                              // shows the first page, or starts working at once
    virtual void onSucceeded(const std::wstring& remark) = 0;
    virtual void onFailed(const std::wstring& reason) = 0;
    virtual void onCancelled() = 0;

    void addStop(ui::Widget*, std::function<void()> press);
    void show(Page, std::wstring headline, std::wstring message, Action primary, Action secondary = {});
    void work(std::wstring headline, Worker::Work);        // the progress page with a Cancel button
    void enablePrimary(bool);
    void close();                                          // while working: cancels first
    static std::wstring withShortPath(std::wstring text, std::wstring folder);       // for a reason that names this folder or one above it

    void onPaint(ui::Painter&, ui::Size) override;
    void onLayout(ui::Size) override;
    std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) override;
private:
    struct Stop { ui::Widget* widget; std::function<void()> press; };
    void build();
    void dressFrame();
    void setAction(ui::PushButton&, Action);
    void cancel();
    void followWorker();
    void finish(const Worker::State&);
    bool onKey(WPARAM key);
    void press(const ui::Widget*);
    void focus(ui::Widget*, bool ring);
    void focusNext(bool back);

    const std::wstring title_;
    const ui::Size size_;
    Page page_ = Page::Options;
    bool active_ = true, working_ = false, closing_ = false;
    bool keyboard_ = false;                                // Tab was used after the last click
    ui::Rect card_;
    ui::CaptionButtons* captions_ = nullptr;
    AppIcon* icon_ = nullptr;
    ui::Label *headline_ = nullptr, *message_ = nullptr, *status_ = nullptr;
    SmoothProgress* progress_ = nullptr;
    ui::PushButton *primary_ = nullptr, *secondary_ = nullptr;
    FocusRing* ring_ = nullptr;
    std::vector<Stop> stops_;                              // in the order of the Tab key
    ui::Widget* focused_ = nullptr;
    Worker worker_;                                        // last: it ends before the rest goes away
};

}  // namespace atom::setup
