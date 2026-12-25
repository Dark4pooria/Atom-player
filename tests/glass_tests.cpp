// Glass: layers and popups above a moving picture, on small windows of our own. Never takes the focus.
//   glass_tests [name]                the checks
//   glass_tests --pictures <folder>   saves pictures of layers and popups at 100, 150 and 200 %
//   glass_tests --measure             what a layer costs
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include "check.h"
#include "ui/internal.h"
#include "ui/layer.h"
#include "ui/region.h"
#include "ui/widgets.h"
#include <dwmapi.h>
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")

using namespace ui;

namespace {

#include "glass_scene.inl"
#include "glass_checks.inl"
#include "glass_pictures.inl"

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const std::string_view mode = argc > 1 ? argv[1] : "";
    int result = 0;
    if (mode == "--pictures" && argc > 2) result = takePictures(argv[2]);
    else if (mode == "--measure") result = measure();
    else {
        forceScale(1);
        result = atom::test::run(argc, argv);
    }
    pretendGlass(std::nullopt);
    shutdownGraphics();
    CoUninitialize();
    return result;
}
