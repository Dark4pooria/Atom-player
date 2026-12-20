// Keeps the other accounts on this PC out of the install folder: whoever can change it could swap the player for a program
// of their own. Trusted are this user, SYSTEM, Administrators and Windows itself.
#pragma once
#include <windows.h>
#include <memory>
#include <string>
#include "setup/files.h"

namespace atom::setup {

struct FreeLocal { void operator()(void* p) const { LocalFree(p); } };
using LocalMemory = std::unique_ptr<void, FreeLocal>;

std::wstring currentUser();                                    // the SID as text
bool ownedByOthers(HANDLE fileOrFolder);
// The path or a folder above it is a junction or symbolic link of another account, who could turn it elsewhere at any time.
bool isBehindForeignLink(const std::wstring& path);

// Full control for this user, SYSTEM and Administrators, nothing for anybody else. Returns a Windows error code, 0 = done.
DWORD createPrivateFolder(const std::wstring& path);

// Does the same to a folder that exists, if others may change it. Gives them their rights back unless keep() is called.
class FolderRights {
public:
    FolderRights() = default;
    ~FolderRights();
    FolderRights(const FolderRights&) = delete;
    FolderRights& operator=(const FolderRights&) = delete;
    DWORD restrict(const Folder& folder);                      // which has to stay open as long as this exists
    void keep() { before_.reset(); }
private:
    const Folder* folder_ = nullptr;
    LocalMemory before_;
};

}  // namespace atom::setup
