#pragma once
#include <array>
#include <functional>

#include "app/about_panel.h"
#include "app/bars_life.h"
#include "app/control_bar.h"
#include "app/curtain.h"
#include "app/drop_target.h"
#include "app/effects_panels.h"
#include "app/glass_title.h"
#include "app/library_view.h"
#include "app/main_window.h"
#include "app/menu_bar.h"
#include "app/notice_panel.h"
#include "app/picture_watch.h"
#include "app/sign.h"
#include "app/video_host.h"
#include "app/video_view.h"
#include "app/window_frame.h"

namespace atom {

enum MainMessage : UINT { kPlayerNews = WM_APP + 1, kUpdaterNews, kIncomingFiles, kCoverMonitor, kSizePicture, kFrameShown };

struct MainWindow::Impl {
    Impl(MainWindow&, App&, Ways);
    ~Impl();

    // The App's news and the window's life (main_window.cpp)
    void changed(uint32_t changes);
    void showTitle();
    void showUpdate();
    void showNotice();
    template <class P> void togglePanel(P&);
    std::array<ui::Panel*, 4> panels() { return {&notice, &about, &audioEffects, &videoEffects}; }     // in the order in which Esc closes them
    void checkMonitor();
    void armTimer();
    LRESULT close();

    // The two views, the picture and the bars over it (main_window_views.cpp)
    void showLibrary(bool);
    void changeView(bool toLibrary);                         // without a word to the engine
    void showMenuBar(bool);
    void setFullscreen(bool);
    void coverScreen(bool);                                 // only the window itself
    void closeCurtain();
    void arrange(ui::Size);
    void placeSign();
    void showPicture();                                     // where it belongs now, in the way it is drawn
    void frameShown();                                      // what `watch` has waited for, or it has given up
    void sizePicture();                                     // tells the engine
    void refreshControls(uint32_t changes);                 // of the bar on show
    void showBars(bool come, int ms);
    BarsLife::Stay whatKeepsBars();
    void setActive(bool);
    bool pointerHidden() const { return !libraryShown && life.resting() && inFront; }
    void showPointer();                                     // or hides it, at once
    void say();
    void logPlaces();
    ui::Rect sheet() const;                                 // of the playlist view
    Drawing drawing() const { return started ? app.drawing() : wantedDrawing; }

    // Input (main_window_input.cpp)
    std::optional<LRESULT> frameMessage(UINT, WPARAM, LPARAM);   // the parts of the window that Windows treats as its frame
    std::optional<LRESULT> mouseMessage(UINT, WPARAM, LPARAM);
    bool tooEarly(POINT screen) const;
    LRESULT hitTest(POINT screen) const;
    void captionButton(ui::CaptionButtons::Button);
    ui::CaptionButtons* captionsOnShow() const;             // none while the bars are away
    ui::Point dips(POINT screen) const;
    bool onGlass(ui::Point) const;
    bool key(const MSG&);
    bool libraryKey(WPARAM vk, bool ctrl, bool shift);
    bool menuBarKey(WPARAM vk);
    void command(Cmd);
    bool appCommand(int);
    int runMenu(const std::function<int()>& menu);          // the bars stay as long as it is open
    void contextMenu(POINT screen);                         // the whole menu
    void menuBeside(RECT avoid);                            // the same from a button
    LRESULT keyMenu(LPARAM letter);                         // Alt, Alt+Space, Alt+letter
    void systemMenu(POINT screen);
    bool receive(const COPYDATASTRUCT&);
    void playFiles(const std::vector<std::wstring>&);
    void playFromExplorer(const std::vector<std::wstring>&);
    void dropFiles(POINT screen, const std::vector<std::wstring>&);

    MainWindow& window;
    App& app;
    const Ways ways;
    const Drawing wantedDrawing;
    WindowFrame frame;
    VideoHost host;
    DropTarget drop;
    BarsLife life;
    VideoEffectsPanel videoEffects;
    AudioEffectsPanel audioEffects;
    AboutPanel about;
    NoticePanel notice;

    VideoView* video;
    LibraryView* library;
    ControlBar* footer;                                     // of the playlist view
    GlassTitle* title;                                      // these four float
    GlassBar* bar;
    MenuBar* menus;
    Sign* sign;

    int subscription = 0;
    bool started = false, closing = false;
    HANDLE loopEnded = nullptr;                             // the last resort against a program that does not end waits for it
    bool libraryShown = true;
    bool inFront = true;                                    // the program
    bool stopped = true;
    size_t files = 0;
    bool picked = false;                                    // the last input chose a file: when it starts, the video view comes
    bool ownAccord = false;                                 // the player itself goes on, no input is behind it
    bool altAlone = false;                                  // pressed, and no other key since
    bool filesOver = false;                                 // dragged, not dropped yet
    int menusOpen = 0;
    bool libraryAtPress = true;                             // the view in which the left button went down
    bool onFrame = false;                                   // the mouse was last reported on the title, not on the content
    std::vector<std::wstring> atStart, incoming;
    double lastBatch = -1e9;
    std::optional<double> timerAt;
    // The size that the engine shall have, was last told to have, and has last reported.
    SIZE wantedPicture{}, askedPicture{}, reportedPicture{};
    PictureWatch::Frame shownFrame;                         // on the screen
    bool pictureLags = false;                               // that frame is still for the other view, or for the window before full screen
    IDXGISwapChain* shownChain = nullptr;                   // only to be compared
    FilmPlace filmPlace;
    ui::Fit placed;                                         // the scale of our own tree. With the matrix of the frame it makes what is seen
    PictureWatch watch;
    Curtain curtain;
    bool sizeWaits = false;                                 // kSizePicture is on its way
    bool baseShown = true, engineDraws = false;             // the window's own pixels; the engine in its own window
    HMONITOR monitor = nullptr;
    std::string loggedPlaces;
};

}  // namespace atom
