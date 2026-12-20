#include "setup/install_steps.h"
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstring>
#include "core/format.h"
#include "core/media_types.h"
#include "core/settings.h"
#include "setup/files.h"
#include "setup/locations.h"
#include "setup/payload_index.h"
#include "setup/protection.h"
#include "setup/registry.h"
#include "setup/shortcut.h"

namespace atom::setup {
namespace {

using Names = std::vector<std::wstring>;

constexpr wchar_t kName[] = L"Atom Player", kExe[] = L"AtomPlayer.exe", kUninstaller[] = L"Uninstall.exe";
constexpr wchar_t kManifest[] = L"install.ini";
constexpr char kManifestTitle[] = "[Atom Player]";
constexpr uint64_t kMaxManifestBytes = 4u << 20;
constexpr wchar_t kProgId[] = L"AtomPlayer.Media";
constexpr wchar_t kMainWindowProperty[] = L"AtomPlayer.Main";                  // MainWindow::kClassTitle

constexpr wchar_t kChoicesKey[] = L"Software\\AtomPlayer";
constexpr wchar_t kCapabilitiesKey[] = L"Software\\AtomPlayer\\Capabilities";
constexpr wchar_t kFileTypesKey[] = L"Software\\AtomPlayer\\Capabilities\\FileAssociations";
constexpr wchar_t kRegisteredKey[] = L"Software\\RegisteredApplications";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AtomPlayer";
constexpr wchar_t kProgIdKey[] = L"Software\\Classes\\AtomPlayer.Media";
constexpr wchar_t kApplicationKey[] = L"Software\\Classes\\Applications\\AtomPlayer.exe";

class ComScope {
public:
    ComScope() : ok_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {}
    ~ComScope() { if (ok_) CoUninitialize(); }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
private:
    bool ok_;                                              // false: the thread already has COM, in another mode
};

class SetupLock {                                          // one install or uninstall at a time
public:
    SetupLock() : mutex_(CreateMutexW(nullptr, TRUE, L"Local\\AtomPlayer.Setup")), taken_(mutex_ && GetLastError() != ERROR_ALREADY_EXISTS) {}
    bool taken(std::wstring& error) const {
        if (!taken_) error = L"Another Atom Player setup is running. Wait until it has finished.";
        return taken_;
    }
private:
    Handle mutex_;
    bool taken_;
};

bool contains(const Names& names, std::wstring_view name) {
    return std::any_of(names.begin(), names.end(), [&](const std::wstring& n) { return samePath(n, name); });
}

bool report(const Progress& progress, double fraction, const std::wstring& what, std::wstring& error) {
    if (!progress || progress(fraction, what)) return true;
    error = L"Cancelled.";
    return false;
}

// --- The manifest: the list of files that belong to Atom Player ---

std::optional<Names> readManifest(const Folder& folder) {
    const auto bytes = folder.read(kManifest, kMaxManifestBytes);
    if (!bytes) return std::nullopt;
    std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    Names files;
    for (bool first = true; !text.empty(); first = false) {
        const size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (first && line != kManifestTitle) return std::nullopt;
        if (!line.starts_with("file=")) continue;
        std::wstring name = fromUtf8(line.substr(5));
        if (isSafeRelativePath(name)) files.push_back(std::move(name));        // never trust a path out of the folder
    }
    return files.empty() ? std::nullopt : std::optional(std::move(files));
}

bool stageManifest(FileTransaction& files, const Names& names, std::wstring& error) {
    std::string text = std::string(kManifestTitle) + "\r\n; Uninstalling removes exactly these files.\r\nversion=" + toString(appVersion()) + "\r\n";
    for (const std::wstring& name : names) text += "file=" + toUtf8(name) + "\r\n";
    const HANDLE file = files.stage(kManifest, error);
    if (!file) return false;
    DWORD written = 0;
    if (WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && FlushFileBuffers(file)) return true;
    error = L"Atom Player cannot write to the folder. " + systemMessage(GetLastError());
    return false;
}

void removeEmptyFolders(const std::wstring& folder, const Names& files) {      // the folders of these files, then the folder itself
    {
        const Folder opened(folder);
        for (const std::wstring& file : files)
            for (std::wstring sub = parentFolder(file); !sub.empty(); sub = parentFolder(sub)) opened.removeIfEmpty(sub);
        if (!opened.isEmpty()) return;                     // removing a link to a folder would succeed all the same
    }
    RemoveDirectoryW(folder.c_str());
}

// --- Where it goes ---

constexpr size_t kRootSize = 3;                            // "C:\"

std::wstring fullPath(const std::wstring& path) {          // "" unless it starts with a drive
    if (path.size() < kRootSize || path[1] != L':' || (path[2] != L'\\' && path[2] != L'/')) return {};
    std::wstring full(GetFullPathNameW(path.c_str(), 0, nullptr, nullptr), L'\0');
    if (full.empty()) return {};
    full.resize(GetFullPathNameW(path.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));
    while (full.size() > kRootSize && full.back() == L'\\') full.pop_back();
    return full.size() == kRootSize || isSafeRelativePath(std::wstring_view(full).substr(kRootSize)) ? full : std::wstring();
}

bool isInside(const std::wstring& path, const std::wstring& folder) {
    return path.size() >= folder.size() && samePath(std::wstring_view(path).substr(0, folder.size()), folder) &&
           (path.size() == folder.size() || path[folder.size()] == L'\\');
}

bool isInWindowsFolder(const std::wstring& path) {
    wchar_t windows[MAX_PATH];
    const UINT length = GetSystemWindowsDirectoryW(windows, ARRAYSIZE(windows));
    return length && isInside(path, std::wstring(windows, length));
}

// Folders that belong to the user or to Windows, even while they are empty.
bool isSharedFolder(const std::wstring& path) {
    if (PathIsRootW(path.c_str())) return true;
    static const KNOWNFOLDERID* const ids[] = {
        &FOLDERID_Profile, &FOLDERID_UserProfiles, &FOLDERID_Public, &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads,
        &FOLDERID_Music, &FOLDERID_Pictures, &FOLDERID_Videos, &FOLDERID_LocalAppData, &FOLDERID_RoamingAppData,
        &FOLDERID_UserProgramFiles, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData};
    return std::any_of(std::begin(ids), std::end(ids), [&](const KNOWNFOLDERID* id) {
        PWSTR known = nullptr;
        const bool same = SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &known)) && samePath(known, path);
        CoTaskMemFree(known);
        return same;
    });
}

bool isFreeOrOurs(const Folder& folder) { return folder.isEmpty() || readManifest(folder); }

bool isFreeOrOurs(const std::wstring& path) {
    if (isSharedFolder(path)) return false;
    return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES || isFreeOrOurs(Folder(path));
}

// Windows loads no programs from the network into Atom Player, so the engine would not start there.
bool isOnNetwork(const std::wstring& path) { return GetDriveTypeW(path.substr(0, kRootSize).c_str()) == DRIVE_REMOTE; }

bool othersMaySwap(const Folder& folder, const std::wstring& path) {
    return (folder && ownedByOthers(folder.handle())) || isBehindForeignLink(path);
}

std::wstring notAllowed(const std::wstring& folder) { return L"Atom Player cannot be installed in " + folder + L". Choose another folder."; }
std::wstring notInstalled(const std::wstring& folder) { return L"Atom Player is not installed in " + folder + L"."; }

// From here on only this user can change the folder. What installFolderFor() has checked may have changed since, so it is checked again.
bool claimFolder(const Folder& opened, const std::wstring& path, FolderRights& rights, std::wstring& error) {
    if (othersMaySwap(opened, path) || !opened.isAt(path)) { error = notAllowed(path); return false; }
    if (const DWORD code = rights.restrict(opened)) {
        error = L"Windows did not let Atom Player protect the folder " + path + L". " + systemMessage(code);
        return false;
    }
    if (!isFreeOrOurs(opened)) { error = notAllowed(path); return false; }
    return true;
}

bool hasSpace(std::wstring folder, uint64_t needed, std::wstring& error) {
    while (!folderExists(folder) && !parentFolder(folder).empty()) folder = parentFolder(folder);
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(folder.c_str(), &available, nullptr, nullptr) || available.QuadPart >= needed) return true;
    error = L"There is not enough free space. Atom Player needs " + std::to_wstring((needed >> 20) + 1) + L" MB.";
    return false;
}

// --- The running player ---

bool sameFile(const std::wstring& a, const std::wstring& b) {                  // also through links and short names
    const auto id = [](const std::wstring& path, FILE_ID_INFO& info) {
        const Handle file(CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
        return file && GetFileInformationByHandleEx(file.get(), FileIdInfo, &info, sizeof info);
    };
    FILE_ID_INFO first{}, second{};
    return samePath(a, b) || (id(a, first) && id(b, second) && std::memcmp(&first, &second, sizeof first) == 0);
}

struct Program { DWORD id; Handle process; };

std::vector<Program> runningPrograms(const Names& folders, const wchar_t* name) {
    std::vector<Program> programs;
    const Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W entry{.dwSize = sizeof entry};
    for (BOOL more = snapshot && Process32FirstW(snapshot.get(), &entry); more; more = Process32NextW(snapshot.get(), &entry)) {
        if (!samePath(entry.szExeFile, name) || entry.th32ProcessID == GetCurrentProcessId()) continue;
        Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID));
        wchar_t path[1024];
        DWORD length = ARRAYSIZE(path);
        if (!process || !QueryFullProcessImageNameW(process.get(), 0, path, &length)) continue;
        const bool ours = std::any_of(folders.begin(), folders.end(), [&](const std::wstring& f) { return sameFile(path, joinPath(f, name)); });
        if (ours) programs.push_back({entry.th32ProcessID, std::move(process)});
    }
    return programs;
}

std::vector<HWND> mainWindows(const std::vector<Program>& players) {
    struct Search { const std::vector<Program>& players; std::vector<HWND> found; } search{players, {}};
    EnumWindows([](HWND window, LPARAM param) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(param);
        DWORD id = 0;
        GetWindowThreadProcessId(window, &id);
        if (std::any_of(s.players.begin(), s.players.end(), [&](const Program& p) { return p.id == id; }) && GetPropW(window, kMainWindowProperty))
            s.found.push_back(window);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

// Without permission to close them it only waits for players that are ending anyway.
bool closePlayers(const Names& folders, bool mayClose, const Progress& progress, std::wstring& error) {
    const std::vector<Program> players = runningPrograms(folders, kExe);
    if (mayClose)
        for (HWND window : mainWindows(players)) PostMessageW(window, WM_CLOSE, 0, 0);
    const ULONGLONG deadline = GetTickCount64() + locations().closeTimeoutMs;
    for (const Program& player : players) {
        while (WaitForSingleObject(player.process.get(), 50) == WAIT_TIMEOUT && GetTickCount64() < deadline)
            if (!report(progress, 0, L"Closing Atom Player", error)) return false;
    }
    // A process without a window is a helper; its files can be moved aside while it runs.
    if (mainWindows(players).empty()) return true;
    error = L"Atom Player is still open. Close it and try again.";
    return false;
}

void waitForUninstaller(const std::wstring& folder) {      // it has started this copy of itself and is about to end
    for (const Program& program : runningPrograms({folder}, kUninstaller)) WaitForSingleObject(program.process.get(), locations().closeTimeoutMs);
}

// --- Registry ---

std::wstring openWithKey(const std::wstring& extension) { return L"Software\\Classes\\" + extension + L"\\OpenWithProgids"; }

Names currentFileTypes() {
    const auto extensions = mediaExtensions();
    return Names(extensions.begin(), extensions.end());
}

Names registeredFileTypes() {                              // by this or an earlier version
    Names names = valueNames(kFileTypesKey);
    std::erase_if(names, [](const std::wstring& n) { return !n.starts_with(L'.') || !isSafeRelativePath(n) || n.find(L'\\') != n.npos; });
    return names;
}

void forgetFileType(const std::wstring& extension) {
    deleteValue(openWithKey(extension), kProgId);
    deleteValue(kFileTypesKey, extension);
}

void unregisterFileTypes() {
    for (const std::wstring& extension : registeredFileTypes()) forgetFileType(extension);
    for (const std::wstring& extension : currentFileTypes()) forgetFileType(extension);
    for (const wchar_t* tree : {kProgIdKey, kApplicationKey, kCapabilitiesKey}) deleteTree(tree);
    deleteValue(kRegisteredKey, kName);
}

void remember(RegistryUndo& undo) {
    for (const wchar_t* tree : {kChoicesKey, kUninstallKey, kProgIdKey, kApplicationKey}) undo.rememberTree(tree);
    undo.rememberValue(kRegisteredKey, kName);
    Names extensions = currentFileTypes();
    for (const std::wstring& extension : registeredFileTypes())
        if (!contains(extensions, extension)) extensions.push_back(extension);
    for (const std::wstring& extension : extensions) undo.rememberValue(openWithKey(extension), kProgId);
}

std::vector<RegistryValue> installedValues(const std::wstring& folder, const InstallOptions& options, uint64_t bytes) {
    const std::wstring exe = joinPath(folder, kExe), uninstaller = L"\"" + joinPath(folder, kUninstaller) + L"\"";
    const std::wstring version = fromUtf8(toString(appVersion()));
    return {
        {kChoicesKey, L"InstallFolder", folder},
        {kChoicesKey, L"Version", version},
        {kChoicesKey, L"DesktopShortcut", DWORD{options.desktopShortcut}},
        {kChoicesKey, L"StartMenuShortcut", DWORD{options.startMenuShortcut}},
        {kChoicesKey, L"OpenWith", DWORD{options.openWith}},
        {kUninstallKey, L"DisplayName", kName},
        {kUninstallKey, L"DisplayVersion", version},
        {kUninstallKey, L"DisplayIcon", exe + L",0"},
        {kUninstallKey, L"Publisher", L"Dark4pooria"},
        {kUninstallKey, L"InstallLocation", folder},
        {kUninstallKey, L"EstimatedSize", static_cast<DWORD>(bytes >> 10)},
        {kUninstallKey, L"UninstallString", uninstaller},
        {kUninstallKey, L"QuietUninstallString", uninstaller + L" /S"},
        {kUninstallKey, L"NoModify", DWORD{1}},
        {kUninstallKey, L"NoRepair", DWORD{1}},
    };
}

// Adds Atom Player to "Open with" and Default apps. Which program opens a file by default stays the user's decision.
std::vector<RegistryValue> fileTypeValues(const std::wstring& folder) {
    const std::wstring exe = joinPath(folder, kExe), open = L"\"" + exe + L"\" \"%1\"";
    std::vector<RegistryValue> values{
        {kProgIdKey, L"", L"Media file"},
        {std::wstring(kProgIdKey) + L"\\DefaultIcon", L"", L"\"" + exe + L"\",-2"},
        {std::wstring(kProgIdKey) + L"\\shell\\open\\command", L"", open},
        {kApplicationKey, L"FriendlyAppName", kName},
        {std::wstring(kApplicationKey) + L"\\DefaultIcon", L"", L"\"" + exe + L"\",-2"},
        {std::wstring(kApplicationKey) + L"\\shell\\open\\command", L"", open},
        {kCapabilitiesKey, L"ApplicationName", kName},
        {kCapabilitiesKey, L"ApplicationDescription", L"Plays videos and music"},
        {kCapabilitiesKey, L"ApplicationIcon", exe + L",0"},
        {kRegisteredKey, kName, kCapabilitiesKey},
    };
    for (const std::wstring& extension : currentFileTypes()) {
        values.push_back({std::wstring(kApplicationKey) + L"\\SupportedTypes", extension, L""});
        values.push_back({openWithKey(extension), kProgId, L""});
        values.push_back({kFileTypesKey, extension, kProgId});
    }
    return values;
}

bool writeRegistry(const std::wstring& folder, const InstallOptions& options, uint64_t bytes, bool& typesChanged, std::wstring& error) {
    const auto write = [&](const std::vector<RegistryValue>& values, bool& changed) {
        for (const RegistryValue& value : values)
            if (const LSTATUS status = writeValue(value, changed)) {
                error = L"Windows did not let Atom Player register itself. " + systemMessage(static_cast<DWORD>(status));
                return false;
            }
        return true;
    };
    if (!options.openWith) {
        typesChanged = !registeredFileTypes().empty();
        unregisterFileTypes();
    } else {
        const Names current = currentFileTypes();
        for (const std::wstring& extension : registeredFileTypes())
            if (!contains(current, extension)) forgetFileType(extension);
        if (!write(fileTypeValues(folder), typesChanged)) return false;
    }
    bool ignored = false;
    return write(installedValues(folder, options, bytes), ignored);
}

// --- Shortcuts ---

std::wstring desktopLink() { return joinPath(locations().desktop, L"Atom Player.lnk"); }
std::wstring startMenuLink() { return joinPath(locations().startMenu, L"Atom Player.lnk"); }

// Leaves a good shortcut alone, with whatever the user changed in it. False if it could not be created.
bool setShortcut(const std::wstring& link, bool wanted, const std::wstring& exe, const std::wstring& oldExe, FileUndo& undo) {
    const std::wstring target = shortcutTarget(link);
    if (wanted ? samePath(target, exe) : !samePath(target, exe) && !samePath(target, oldExe)) return true;
    undo.remember(link);
    if (!discardFile(link)) return false;
    if (!wanted) return true;
    SHCreateDirectoryExW(nullptr, parentFolder(link).c_str(), nullptr);
    return writeShortcut(link, exe);
}

void removeShortcut(const std::wstring& link, const std::wstring& exe) {
    if (samePath(shortcutTarget(link), exe)) discardFile(link);
}

void tellExplorer() {
    if (locations().tellExplorer) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

// The list comes out of the folder that is held open, so swapping this folder for another one deletes nothing there.
bool removeProgramFiles(const std::wstring& folder, const Progress& progress, std::wstring& error) {
    Names files;
    {
        FileTransaction program(folder);
        files = isBehindForeignLink(folder) ? Names() : readManifest(program.folder()).value_or(Names());
        if (files.empty()) { error = notInstalled(folder); return false; }
        files.push_back(kManifest);
        recoverLeftovers(program.folder(), files);
        for (size_t i = 0; i < files.size(); ++i) {
            if (!report(progress, 0.8 * i / files.size(), L"Removing " + files[i], error)) return false;
            if (!program.retire(files[i], error)) return false;
        }
        if (!report(progress, 0.8, L"Finishing", error)) return false;
        program.commit();
    }
    removeEmptyFolders(folder, files);
    return true;
}

}  // namespace

ExistingInstall findExisting() {
    const ComScope com;
    ExistingInstall existing;
    const std::wstring folder = fullPath(readText(kChoicesKey, L"InstallFolder").value_or(L""));
    const std::wstring exe = joinPath(folder, kExe);
    if (folder.empty() || !readManifest(Folder(folder))) return existing;
    const auto chosen = [](const wchar_t* name) { return readNumber(kChoicesKey, name).value_or(1) != 0; };
    existing.found = true;
    existing.folder = existing.options.folder = folder;
    existing.version = parseVersion(toUtf8(readText(kChoicesKey, L"Version").value_or(L""))).value_or(Version{});
    existing.options.desktopShortcut = chosen(L"DesktopShortcut") && samePath(shortcutTarget(desktopLink()), exe);       // deleted by the user: stays away
    existing.options.startMenuShortcut = chosen(L"StartMenuShortcut") && samePath(shortcutTarget(startMenuLink()), exe);
    existing.options.openWith = chosen(L"OpenWith");
    return existing;
}

InstallOptions defaultOptions() {
    const ExistingInstall existing = findExisting();
    if (existing.found) return existing.options;
    InstallOptions options;
    options.folder = joinPath(locations().programs, kName);
    return options;
}

std::wstring installFolderFor(const std::wstring& chosen) {
    std::wstring folder = fullPath(chosen);
    if (folder.empty() || isInWindowsFolder(folder) || isOnNetwork(folder)) return {};
    if (folder.find(L'%') != folder.npos) return {};       // Explorer would read it as a placeholder in the "Open with" command
    if (!isFreeOrOurs(folder)) folder = fullPath(joinPath(folder, kName));
    return !folder.empty() && isFreeOrOurs(folder) && !othersMaySwap(Folder(folder), folder) ? folder : std::wstring();
}

uint64_t requiredBytes(std::span<const uint8_t> payload) {
    uint64_t bytes = 0;
    for (const PayloadFile& file : listPayload(payload)) bytes += (file.size + 4095) / 4096 * 4096;
    return bytes;
}

bool install(const InstallOptions& wanted, std::span<const uint8_t> payload, const Progress& progress, std::wstring& error) {
    error.clear();
    const SetupLock lock;
    if (!lock.taken(error)) return false;
    const ComScope com;
    const auto index = readPayloadIndex(payload);
    Names newFiles;
    if (index) for (const auto& file : index->files) newFiles.push_back(file.path);
    if (!contains(newFiles, kExe) || contains(newFiles, kManifest)) { error = L"The installer is damaged. Download it again."; return false; }

    const ExistingInstall before = findExisting();
    const bool updating = wanted.update;
    if (updating && !before.found) { error = L"Atom Player is not installed, so there is nothing to update."; return false; }
    if (updating && before.version > appVersion()) { error = L"A newer version of Atom Player is already installed."; return false; }
    const InstallOptions options = updating ? before.options : wanted;
    const std::wstring folder = installFolderFor(options.folder);
    if (folder.empty()) { error = notAllowed(options.folder); return false; }
    if (!hasSpace(folder, requiredBytes(payload), error)) return false;
    if (!closePlayers({folder, before.found ? before.folder : folder}, wanted.closePlayer, progress, error)) return false;

    FileTransaction files(folder, !isInside(folder, locations().profile));
    FolderRights rights;
    if (!files.open(error) || !claimFolder(files.folder(), folder, rights, error)) return false;
    const auto oldFiles = readManifest(files.folder());
    Names known = newFiles;
    known.push_back(kManifest);
    if (oldFiles) known.insert(known.end(), oldFiles->begin(), oldFiles->end());
    recoverLeftovers(files.folder(), known);

    if (!stageManifest(files, newFiles, error)) return false;
    // In a new folder the manifest goes first: should this run be cut off, the next one still knows the folder as its own.
    if (!oldFiles && !files.placeStaged(error)) return false;
    const auto unpacking = [&](double fraction, const std::wstring& file) {
        return !progress || progress(fraction * 0.95, L"Unpacking " + file.substr(file.find_last_of(L'\\') + 1));
    };
    if (!stagePayload(*index, files, unpacking, error)) return false;
    if (!report(progress, 0.95, L"Finishing", error)) return false;
    for (const std::wstring& file : oldFiles.value_or(Names()))
        if (!contains(newFiles, file) && !files.retire(file, error)) return false;
    if (!files.placeStaged(error, kExe)) return false;     // the old player can still repair this; a new one with the old engine cannot

    const std::wstring exe = joinPath(folder, kExe), oldExe = before.found ? joinPath(before.folder, kExe) : exe;
    FileUndo links;
    const bool desktopDone = updating || setShortcut(desktopLink(), options.desktopShortcut, exe, oldExe, links);
    const bool startMenuDone = updating || setShortcut(startMenuLink(), options.startMenuShortcut, exe, oldExe, links);
    RegistryUndo registry;
    remember(registry);
    bool typesChanged = false;
    if (!writeRegistry(folder, options, index->totalSize, typesChanged, error)) return false;
    if (!report(progress, 1, L"Finishing", error)) return false;

    registry.keep();
    links.keep();
    rights.keep();
    files.commit();
    if (oldFiles) removeEmptyFolders(folder, *oldFiles);
    if (before.found && !sameFile(exe, oldExe)) {
        std::wstring ignored;                              // the new copy is in place; a rest of the old one does no harm
        removeProgramFiles(before.folder, nullptr, ignored);
    }
    if (typesChanged) tellExplorer();
    if (!desktopDone || !startMenuDone)
        error = std::wstring(L"Windows did not allow the shortcut ") + (desktopDone ? L"in the Start menu." : L"on the desktop.");
    return true;
}

bool uninstall(const std::wstring& chosen, bool removeSettings, const Progress& progress, std::wstring& error) {
    error.clear();
    const SetupLock lock;
    if (!lock.taken(error)) return false;
    const ComScope com;
    const std::wstring folder = fullPath(chosen);
    if (folder.empty() || isBehindForeignLink(folder) || !readManifest(Folder(folder))) { error = notInstalled(chosen); return false; }
    if (!closePlayers({folder}, true, progress, error)) return false;
    waitForUninstaller(folder);

    wchar_t windows[MAX_PATH];                             // a folder that is the current one cannot be removed
    if (GetSystemWindowsDirectoryW(windows, ARRAYSIZE(windows))) SetCurrentDirectoryW(windows);
    const std::wstring exe = joinPath(folder, kExe), registered = readText(kChoicesKey, L"InstallFolder").value_or(folder);
    const bool isInstalledCopy = !fileExists(joinPath(registered, kExe)) || sameFile(joinPath(registered, kExe), exe);
    if (!removeProgramFiles(folder, progress, error)) return false;

    if (!isInstalledCopy) return true;                     // the entries, the data and the settings belong to another copy
    removeShortcut(desktopLink(), exe);
    removeShortcut(startMenuLink(), exe);
    unregisterFileTypes();
    deleteTree(kUninstallKey);
    deleteTree(kChoicesKey);
    tellExplorer();

    const std::wstring data = localDataFolder(), dataName = lastName(data);
    const Folder aboveData(parentFolder(data));            // opened above, so that a link in place of the data folder is noticed
    for (const wchar_t* sub : {L"updates", L"cache"}) aboveData.removeTree(joinPath(dataName, sub));
    if (removeSettings) {
        const std::wstring settings = settingsFile(), home = parentFolder(settings), homeName = lastName(home);
        const Folder aboveHome(parentFolder(home));
        aboveHome.discard(joinPath(homeName, lastName(settings)));
        aboveHome.removeIfEmpty(homeName);
    }
    aboveData.removeIfEmpty(dataName);
    report(progress, 1, L"Finishing", error);
    error.clear();
    return true;
}

bool waitForPlayers(const std::wstring& folder) {
    for (bool waited = false;; waited = true) {
        const std::vector<Program> players = runningPrograms({folder}, kExe);
        const std::vector<HWND> windows = mainWindows(players);
        if (windows.empty()) return waited;
        DWORD id = 0;
        GetWindowThreadProcessId(windows.front(), &id);
        for (const Program& player : players)
            if (player.id == id) WaitForSingleObject(player.process.get(), INFINITE);
    }
}

bool launch(const std::wstring& folder) {
    const std::wstring exe = joinPath(folder, kExe);
    std::wstring command = L"\"" + exe + L"\"";
    STARTUPINFOW start{.cb = sizeof start};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &start, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

}  // namespace atom::setup
