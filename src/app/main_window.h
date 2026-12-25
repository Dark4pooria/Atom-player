// The main window: the playlist view, or the video in the whole window with bars that float over it, also as a full screen. Files
// can be dropped anywhere on it.
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "app/places.h"
#include "ui/window.h"

namespace atom {
class MainWindow : public ui::Window, public CommandHost {
public:
    struct Ways { bool bare = false, engineWindow = false; };       // see test_switches.h
    explicit MainWindow(App&);
    MainWindow(App&, Ways);
    ~MainWindow() override;
    void openAtStart(std::vector<std::wstring> paths); // before open(), which then begins with the video view instead of the library
    bool open(const std::wstring& testFeed);          // creates, paints once, shows, then starts the engine
    bool handleKey(const MSG&);                        // main loop calls this first for keys of every Atom Player window
    void places(const PlaceSink&) const;               // of all parts that are on show
    static constexpr wchar_t kClassTitle[] = L"AtomPlayer.Main";   // window property used to find the running instance
    static constexpr ULONG_PTR kOpenFilesCopyData = 0x41544F4D;    // WM_COPYDATA: UTF-16 paths separated by \0

    HWND dialogOwner() override;  void toggleFullscreen() override;  void toggleLibrary() override;  void focusSearch() override;
    void escape() override;  void toggleVideoEffects() override;  void toggleAudioEffects() override;  void showAbout() override;  void quit() override;
    bool effectsOpen() const override;  int popUp(RECT avoid, const std::vector<ui::MenuItem>&) override;
protected:
    void onLayout(ui::Size) override;
    std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) override;
private:
    struct Impl; std::unique_ptr<Impl> p_;
};
}  // namespace atom
