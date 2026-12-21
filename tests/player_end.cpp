// Part of window_preview: main.cpp itself on the pretend App. The order in which it ends matters: first the windows, then
// everything they were drawn with, then OLE. Otherwise the player could crash while it closes. So its last calls are overheard.
#include <windows.h>
#include <shobjidl_core.h>

#include <format>
#include <string>

#include "app/command_line.h"
#include "app/main_window.h"
#include "app/single_instance.h"
#include "check.h"
#include "core/hardening.h"
#include "core/log.h"
#include "core/memory_cap.h"
#include "ui/internal.h"

namespace {

HWND player = nullptr;
ui::ComPtr<ID2D1Factory1> factory;
std::string calls;

struct Overheard : atom::MainWindow {
    using MainWindow::MainWindow;
    ~Overheard() override { calls += "window "; }
};
void drawingEnded() {
    calls += "drawing ";
    CHECK(player && !IsWindow(player));
    REQUIRE(factory);
    CHECK_EQ(factory.Reset(), 0ul);                         // everything drawn with counts there: nothing is left
}
void endOle() {
    calls += "ole ";
    OleUninitialize();
}

}  // namespace

#define wWinMain playersOwnMain
#define MainWindow Overheard
#define shutdownGraphics() shutdownGraphics(), drawingEnded()
#define OleUninitialize() endOle()
#include "app/main.cpp"
#undef MainWindow

// Runs the player for a moment. The answer: its last calls.
static std::string lastCallsOf(std::vector<std::wstring> files) {
    calls.clear();
    player = nullptr;
    SetTimer(nullptr, 0, 300, [](HWND, UINT, UINT_PTR timer, DWORD) {
        KillTimer(nullptr, timer);
        EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM) -> BOOL {
            if (GetPropW(hwnd, MainWindow::kClassTitle)) player = hwnd;
            return TRUE;
        }, 0);
        if (!player) return PostQuitMessage(9);
        factory = ui::direct2d();
        ui::showTooltip(L"A bubble has a window of its own", {80, 80}, false);
        CHECK(ui::tooltipVisible());
        PostMessageW(player, WM_CLOSE, 0, 0);
    });
    CHECK_EQ(runPlayer({.paths = std::move(files)}), 0);
    return calls;
}

TEST(the_player_ends_in_the_right_order) {
    CHECK_EQ(lastCallsOf({}), std::string("window drawing ole "));                                      // the empty list
    CHECK_EQ(lastCallsOf({L"C:\\Videos\\Harbour at dawn.mkv"}), std::string("window drawing ole "));    // the video
}
