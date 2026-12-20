// Windows' own dialogs for choosing files and folders. They close by themselves when their owner has to close.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace atom {

// Empty: nothing was chosen, or another of these dialogs is still open.
std::vector<std::wstring> chooseMedia(HWND owner);
std::vector<std::wstring> chooseFolder(HWND owner);
std::vector<std::wstring> chooseSubtitles(HWND owner, const std::wstring& videoFile);     // starts in the folder of the video

}  // namespace atom
