#pragma once
#include "app/about_panel.h"
#include "app/control_bar.h"
#include "app/drop_target.h"
#include "app/effects_panels.h"
#include "app/hud.h"
#include "app/library_view.h"
#include "app/main_window.h"
#include "app/menu_bar.h"
#include "app/notice_panel.h"
#include "app/title_bar.h"
#include "app/video_host.h"
#include "app/video_view.h"
#include "app/window_frame.h"

namespace atom {

enum MainMessage : UINT { kPlayerNews = WM_APP + 1, kUpdaterNews, kIncomingFiles, kCoverMonitor };

struct MainWindow::Impl {
    Impl(MainWindow&, App&);
    ~Impl();

    // Views (main_window.cpp)
    void changed(uint32_t changes);                         // the App's news
    void refreshControls(uint32_t changes);
    void showTitle();
    void showUpdate();
    void showNotice();
    void showLibrary(bool);
    void showMenuBar(bool);                                 // in the video view
    void setFullscreen(bool);
    void arrange(ui::Size);
    void placeVideo();
    void setActive(bool);
    void useTextInput();
    std::optional<LRESULT> titleMessage(UINT, WPARAM, LPARAM);   // the green button is part of the frame
    template <class P> void togglePanel(P&);
    void armTimer();
    LRESULT close();

    // Input (main_window_input.cpp)
    bool key(const MSG&);
    bool libraryKey(const MSG&, bool ctrl, bool shift, bool alt);
    bool menuBarKey(WPARAM vk);
    void command(Cmd);
    bool appCommand(int);
    void contextMenu(POINT screen);
    LRESULT keyMenu(LPARAM letter);                         // Alt, Alt+Space, Alt+letter
    bool receive(const COPYDATASTRUCT&);
    void playFiles(const std::vector<std::wstring>&);
    void playFromExplorer(const std::vector<std::wstring>&);
    void dropFiles(POINT screen, const std::vector<std::wstring>&);

    MainWindow& window;
    App& app;
    WindowFrame frame;
    VideoHost host;
    DropTarget drop;
    Hud hud;
    VideoEffectsPanel videoEffects;
    AudioEffectsPanel audioEffects;
    AboutPanel about;
    NoticePanel notice;

    TitleBar* title;
    MenuBar* menus;
    LibraryView* library;
    VideoView* video;
    ControlBar* bar;

    int subscription = 0;
    bool closing = false;
    HANDLE loopEnded = nullptr;                             // the last resort against a program that does not end waits for it
    bool libraryShown = true, menuBarShown = false;         // the menu bar also belongs to the library view
    bool stopped = true;
    size_t files = 0;
    bool picked = false;                                    // the last input chose a file: when it starts, the video view comes
    bool ownAccord = false;                                 // the player itself goes on, no input is behind it
    bool altAlone = false;                                  // pressed, and no other key since
    std::vector<std::wstring> atStart, incoming;
    double lastBatch = -1e9;
    std::optional<LONG> previewClicked;                     // message time
    std::optional<double> timerAt;
};

}  // namespace atom
