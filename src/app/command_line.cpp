#include "app/command_line.h"

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <string_view>

#include "app/incoming_files.h"
#include "core/format.h"
#include "core/release_feed.h"

namespace atom {
namespace {

bool takeValue(std::wstring_view argument, std::wstring_view name, std::wstring& value) {
    if (!argument.starts_with(name)) return false;
    value = argument.substr(name.size());
    return true;
}

bool isTestFeed(const std::wstring& url) { return url.starts_with(L"http://") && allowedUrl(toUtf8(url), true); }

}  // namespace

CommandLine parseCommandLine(const wchar_t* commandLine) {
    CommandLine result;
    int count = 0;
    const std::unique_ptr<wchar_t*, decltype(&LocalFree)> arguments(CommandLineToArgvW(commandLine, &count), &LocalFree);
    std::vector<std::wstring> paths;
    for (int i = 1; arguments && i < count; ++i) {
        const std::wstring_view argument = arguments.get()[i];
        if (argument == L"--new-window") result.newWindow = true;
        else if (takeValue(argument, L"--log=", result.logFile) || takeValue(argument, L"--data-dir=", result.dataDir) ||
                 takeValue(argument, L"--update-feed=", result.updateFeed)) continue;
        else if (!argument.starts_with(L'-')) paths.emplace_back(argument);
    }
    if (!isTestFeed(result.updateFeed)) result.updateFeed.clear();
    result.paths = openablePaths(std::move(paths));
    return result;
}

}  // namespace atom
