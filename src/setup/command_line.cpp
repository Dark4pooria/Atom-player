#include "setup/command_line.h"
#include <algorithm>
#include "setup/files.h"

namespace atom::setup {
namespace {

constexpr std::wstring_view kSpace = L" \t", kFolder = L"/D=";

std::wstring folderFrom(std::wstring_view rest) {
    std::wstring folder(rest);
    std::erase(folder, L'"');                              // no path contains one
    folder.erase(folder.find_last_not_of(kSpace) + 1);
    return folder;
}

}  // namespace

CommandLine parseCommandLine(std::wstring_view rest) {
    CommandLine line;
    for (;;) {
        rest.remove_prefix(std::min(rest.find_first_not_of(kSpace), rest.size()));
        if (rest.empty()) return line;
        if (samePath(rest.substr(0, kFolder.size()), kFolder)) {
            line.folder = folderFrom(rest.substr(kFolder.size()));
            return line;
        }
        const std::wstring_view word = rest.substr(0, rest.find_first_of(kSpace));
        rest.remove_prefix(word.size());
        if (samePath(word, L"/S")) line.silent = true;
        else if (samePath(word, L"/UPDATE")) line.update = true;
        else if (samePath(word, L"/RELAUNCH")) line.relaunch = true;
    }
}

}  // namespace atom::setup
