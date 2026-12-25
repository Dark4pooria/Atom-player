#include <windows.h>
#include <shobjidl_core.h>

#include <format>

#include "app/command_line.h"
#include "app/main_window.h"
#include "app/single_instance.h"
#include "core/hardening.h"
#include "core/log.h"
#include "core/memory_cap.h"
#include "core/test_switches.h"
#include "ui/gfx.h"
#include "ui/glass.h"

using namespace atom;

namespace {

int runMessages(MainWindow& window) {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (window.handleKey(msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

int runPlayer(CommandLine start) {
    ui::initGraphics();                                     // the font is read meanwhile; the parts of the window measure text as soon as they are made
    if (testSwitch("solid")) ui::forceGlass(false);
    if (FAILED(OleInitialize(nullptr))) return 1;
    int code = 1;
    {
        App app;
        MainWindow window(app, {.bare = testSwitch("bare"), .engineWindow = testSwitch("engine-window")});
        window.openAtStart(std::move(start.paths));
        if (window.open(start.updateFeed)) code = runMessages(window);
    }
    ui::shutdownGraphics();
    OleUninitialize();
    return code;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    hardenProcess();
    CommandLine start = parseCommandLine(GetCommandLineW());
    if (!start.dataDir.empty()) setDataRoot(start.dataDir);
    if (!start.logFile.empty()) log::open(start.logFile);
    capMemory();
    int code = 0;
    if (start.newWindow || !handedToRunningInstance(start.paths)) {
        SetCurrentProcessExplicitAppUserModelID(L"AtomPlayer.AtomPlayer");
        code = runPlayer(std::move(start));
    }
    log::write("exit", std::format("code={}", code));
    return code;
}
