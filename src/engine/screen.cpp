#include "engine/screen.h"

#include <d3d11.h>

#include <atomic>
#include <cwchar>
#include <vector>

namespace atom {

namespace {

enum class Pretended { Nothing, No, Yes };
std::atomic<Pretended> pretended = Pretended::Nothing;
std::atomic<HMONITOR> pretendedMonitor = nullptr;
std::atomic<bool> pretendedLoss = false;

std::vector<DISPLAYCONFIG_PATH_INFO> activePaths() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG result = ERROR_INSUFFICIENT_BUFFER;
    for (int tries = 0; result == ERROR_INSUFFICIENT_BUFFER && tries < 3; ++tries) {        // monitors may come in between
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) return {};
        paths.resize(pathCount);
        modes.resize(modeCount);
        result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        paths.resize(pathCount);
    }
    return result == ERROR_SUCCESS ? paths : std::vector<DISPLAYCONFIG_PATH_INFO>{};
}

bool leadsTo(const DISPLAYCONFIG_PATH_INFO& path, const wchar_t* monitor) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
    source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof source, path.sourceInfo.adapterId, path.sourceInfo.id};
    return DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS && !std::wcscmp(source.viewGdiDeviceName, monitor);
}

// "Advanced colour" is also on for an SDR monitor with managed colours. Then Windows calls the wide colours "enforced".
bool runsInHdr(const DISPLAYCONFIG_PATH_INFO& path) {
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color{};
    color.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof color, path.targetInfo.adapterId, path.targetInfo.id};
    return DisplayConfigGetDeviceInfo(&color.header) == ERROR_SUCCESS && color.advancedColorEnabled && !color.wideColorEnforced;
}

}  // namespace

bool shownInHdr(HWND window) {
    const HMONITOR shows = MonitorFromWindow(GetAncestor(window, GA_ROOT), MONITOR_DEFAULTTONEAREST);
    if (const Pretended answer = pretended; answer != Pretended::Nothing) return answer == Pretended::Yes && (!pretendedMonitor || pretendedMonitor == shows);
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof monitor;
    if (!GetMonitorInfoW(shows, &monitor)) return false;
    for (const DISPLAYCONFIG_PATH_INFO& path : activePaths())       // several, if monitors show the same
        if (leadsTo(path, monitor.szDevice) && runsInHdr(path)) return true;
    return false;
}

void pretendHdr(std::optional<bool> answer, HMONITOR only) {
    pretendedMonitor = only;
    pretended = !answer ? Pretended::Nothing : *answer ? Pretended::Yes : Pretended::No;
}

bool deviceLost(ID3D11Device* device) { return pretendedLoss || device->GetDeviceRemovedReason() != S_OK; }
void pretendDeviceLost(bool lost) { pretendedLoss = lost; }

}  // namespace atom
