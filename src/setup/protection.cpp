#include "setup/protection.h"
#include <aclapi.h>
#include <sddl.h>
#include <algorithm>
#include <iterator>
#include "setup/install_steps.h"
#include "setup/locations.h"

namespace atom::setup {
namespace {

constexpr DWORD kChangeRights = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | FILE_DELETE_CHILD | DELETE |
                                WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;

std::wstring sidText(PSID sid) {
    LPWSTR text = nullptr;
    if (!ConvertSidToStringSidW(sid, &text)) return {};
    const LocalMemory memory(text);
    return text;
}

bool isTrusted(PSID sid) {
    static constexpr const wchar_t* const windows[] = {
        L"S-1-5-18", L"S-1-5-32-544",                                                        // SYSTEM, Administrators
        L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464",                   // TrustedInstaller
        L"S-1-3-0", L"S-1-3-4"};                                                             // in a list of rights: the owner
    const std::wstring text = sidText(sid);
    return text == locations().user || std::find(std::begin(windows), std::end(windows), text) != std::end(windows);
}

bool othersMayChange(PACL rights) {
    if (!rights) return true;                                  // no list: everyone may do everything
    for (DWORD i = 0; i < rights->AceCount; ++i) {
        void* entry = nullptr;
        if (!GetAce(rights, i, &entry)) return true;
        auto* allowed = static_cast<ACCESS_ALLOWED_ACE*>(entry);
        if (allowed->Header.AceType == ACCESS_DENIED_ACE_TYPE) continue;
        if (allowed->Header.AceType != ACCESS_ALLOWED_ACE_TYPE) return true;                 // rare: replaced rather than understood
        if ((allowed->Mask & kChangeRights) && !isTrusted(&allowed->SidStart)) return true;
    }
    return false;
}

LocalMemory privateDescriptor() {
    const std::wstring text = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;" + locations().user + L")";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    ConvertStringSecurityDescriptorToSecurityDescriptorW(text.c_str(), SDDL_REVISION_1, &descriptor, nullptr);
    return LocalMemory(descriptor);
}

DWORD setRights(const Folder& folder, PSECURITY_DESCRIPTOR descriptor) {
    BOOL present = FALSE, isDefault = FALSE;
    PACL rights = nullptr;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!descriptor || !GetSecurityDescriptorDacl(descriptor, &present, &rights, &isDefault) ||
        !GetSecurityDescriptorControl(descriptor, &control, &revision)) return GetLastError();
    Handle writable;
    if (const DWORD error = folder.reopen(writable, READ_CONTROL | WRITE_DAC)) return error;
    const DWORD inheritance = control & SE_DACL_PROTECTED ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION;
    return SetSecurityInfo(writable.get(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | inheritance, nullptr, nullptr, rights, nullptr);
}

bool hasPermissions(HANDLE file) {
    DWORD features = 0;
    return !GetVolumeInformationByHandleW(file, nullptr, 0, nullptr, nullptr, &features, nullptr, 0) || (features & FILE_PERSISTENT_ACLS);
}

}  // namespace

std::wstring currentUser() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    const Handle closes(token);
    alignas(TOKEN_USER) BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    return GetTokenInformation(token, TokenUser, buffer, sizeof buffer, &size) ? sidText(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid) : std::wstring();
}

bool driveHasPermissions(const std::wstring& folder) {
    wchar_t volume[MAX_PATH + 1];
    DWORD features = 0;
    return !GetVolumePathNameW(folder.c_str(), volume, ARRAYSIZE(volume)) ||
           !GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, &features, nullptr, 0) || (features & FILE_PERSISTENT_ACLS);
}

bool ownedByOthers(HANDLE file) {
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!hasPermissions(file)) return false;
    if (GetSecurityInfo(file, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &descriptor)) return true;
    const LocalMemory memory(descriptor);
    return !isTrusted(owner);
}

bool isBehindForeignLink(const std::wstring& path) {
    for (std::wstring part = path; !part.empty(); part = parentFolder(part)) {
        const DWORD attributes = GetFileAttributesW(part.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) return true;
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        const Handle link(CreateFileW(part.c_str(), READ_CONTROL | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        FILE_ATTRIBUTE_TAG_INFO info{};
        if (!link || !GetFileInformationByHandleEx(link.get(), FileAttributeTagInfo, &info, sizeof info)) return true;
        const bool leadsElsewhere = IsReparseTagNameSurrogate(info.ReparseTag);              // unlike files kept in the cloud
        if (leadsElsewhere && ownedByOthers(link.get())) return true;
    }
    return false;
}

DWORD createPrivateFolder(const std::wstring& path) {
    const LocalMemory descriptor = privateDescriptor();
    SECURITY_ATTRIBUTES attributes{sizeof attributes, descriptor.get(), FALSE};
    if (!descriptor) return ERROR_INVALID_SECURITY_DESCR;
    return CreateDirectoryW(path.c_str(), &attributes) ? ERROR_SUCCESS : GetLastError();
}

DWORD FolderRights::restrict(const Folder& folder) {
    if (!hasPermissions(folder.handle())) return ERROR_SUCCESS;
    PACL rights = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (const DWORD error = GetSecurityInfo(folder.handle(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &rights, nullptr, &descriptor)) return error;
    LocalMemory before(descriptor);
    if (!othersMayChange(rights)) return ERROR_SUCCESS;
    if (const DWORD error = setRights(folder, privateDescriptor().get())) return error;
    folder_ = &folder;
    before_ = std::move(before);
    return ERROR_SUCCESS;
}

FolderRights::~FolderRights() {
    if (before_) setRights(*folder_, before_.get());
}

}  // namespace atom::setup
