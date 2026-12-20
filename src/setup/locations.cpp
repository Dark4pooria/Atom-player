#include "setup/locations.h"
#include <shlobj.h>
#include <utility>
#include "setup/protection.h"

namespace atom::setup {
namespace {

std::wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path))) folder = path;
    CoTaskMemFree(path);
    return folder;
}

Locations& current() {
    static Locations places{.programs = knownFolder(FOLDERID_UserProgramFiles), .startMenu = knownFolder(FOLDERID_Programs),
                            .desktop = knownFolder(FOLDERID_Desktop), .profile = knownFolder(FOLDERID_Profile), .user = currentUser()};
    return places;
}

}  // namespace

const Locations& locations() { return current(); }
void replaceLocations(Locations places) { current() = std::move(places); }

}  // namespace atom::setup
