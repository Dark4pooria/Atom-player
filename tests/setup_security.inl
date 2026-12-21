// Attacks on installing and uninstalling, part of setup_tests.cpp. Everything stays in the scratch folder.

namespace {

// A junction needs no administrator rights, so it is what an attacker would use.
bool makeJunction(const fs::path& link, const fs::path& target) {
    struct { ULONG tag; USHORT size, reserved, targetAt, targetSize, shownAt, shownSize; wchar_t text[600]; } data{};
    const std::wstring shown = target.wstring(), full = L"\\??\\" + shown;
    data.tag = IO_REPARSE_TAG_MOUNT_POINT;
    data.targetSize = static_cast<USHORT>(full.size() * 2);
    data.shownAt = static_cast<USHORT>(data.targetSize + 2);
    data.shownSize = static_cast<USHORT>(shown.size() * 2);
    data.size = static_cast<USHORT>(8 + data.shownAt + data.shownSize + 2);
    std::copy(full.begin(), full.end(), data.text);
    std::copy(shown.begin(), shown.end(), data.text + full.size() + 1);
    fs::create_directories(link);
    const Handle folder(CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    DWORD ignored;
    return folder && DeviceIoControl(folder.get(), FSCTL_SET_REPARSE_POINT, &data, data.size + 8, nullptr, 0, &ignored, nullptr);
}

bool isLink(const fs::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

// Somebody's files, with the names Atom Player uses for its own.
fs::path preciousFolder(const Sandbox& box) {
    const fs::path folder = box.root / L"precious";
    for (const wchar_t* name : {L"libmpv-2.dll", L"version.txt", L"libmpv-2.dll.new", L"version.txt.atom-old", L"cache\\mine", L"updates\\mine"})
        put(folder / name, "precious");
    return folder;
}

// Puts a link where the engine folder was. False if Windows does not let the attacker do it.
bool swapEngineForLink(const Sandbox& box, const fs::path& target) {
    const fs::path engine = box.app() / L"engine";
    return MoveFileExW(engine.c_str(), (box.root / L"moved away").c_str(), 0) && makeJunction(engine, target);
}

DWORD run(const fs::path& exe, const std::wstring& arguments) {                 // exit code
    const Handle process(startCopy(exe, arguments));
    DWORD code = 999;
    if (process && WaitForSingleObject(process.get(), 10'000) == WAIT_OBJECT_0) GetExitCodeProcess(process.get(), &code);
    return code;
}

// --- Rights ---

std::wstring rightsOf(const fs::path& path) {              // SDDL: "D:P(A;OICI;FA;;;SY)..."
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &descriptor)) return L"(error)";
    const LocalMemory memory(descriptor);
    LPWSTR text = nullptr;
    ConvertSecurityDescriptorToStringSecurityDescriptorW(descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &text, nullptr);
    const LocalMemory textMemory(text);
    return text;
}

bool othersHaveRights(const fs::path& path) {              // anyone besides SYSTEM, Administrators and this user
    std::wstring rights = rightsOf(path);
    for (const std::wstring& trusted : {std::wstring(L";;;SY)"), std::wstring(L";;;BA)"), L";;;" + currentUser() + L")"})
        for (size_t at; (at = rights.find(trusted)) != rights.npos;) rights.erase(at, trusted.size());
    return rights.find(L";;;") != rights.npos;
}

// Like the root of a second drive: every account may change what is in there, and that goes for new folders too.
bool makeOpenFolder(const fs::path& path) {
    const std::wstring text = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;" + currentUser() + L")(A;OICI;0x1301bf;;;AU)(A;OICI;0x1200a9;;;BU)";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    ConvertStringSecurityDescriptorToSecurityDescriptorW(text.c_str(), SDDL_REVISION_1, &descriptor, nullptr);
    const LocalMemory memory(descriptor);
    SECURITY_ATTRIBUTES attributes{sizeof attributes, descriptor, FALSE};
    return CreateDirectoryW(path.c_str(), &attributes);
}

InstallOptions optionsFor(const fs::path& folder) {
    InstallOptions options;
    options.folder = folder.wstring();
    return options;
}

// Everything that lies in the folder belongs to another account from now on.
void becomeAnotherUser() {
    Locations places = locations();
    places.user = L"S-1-5-21-1-2-3-1001";
    replaceLocations(places);
}

// --- DLLs planted beside a program ---

// Switches /DEPENDENTLOADFLAG off in a copy of this program, to show what would happen without it.
bool removeLoadFlag(const fs::path& exe) {
    Bytes file = get(exe);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data() + dos->e_lfanew);
    const DWORD config = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG].VirtualAddress;
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (config < section->VirtualAddress || config >= section->VirtualAddress + section->SizeOfRawData) continue;
        WORD& flag = reinterpret_cast<IMAGE_LOAD_CONFIG_DIRECTORY64*>(file.data() + config - section->VirtualAddress + section->PointerToRawData)->DependentLoadFlags;
        const bool wasSet = flag == LOAD_LIBRARY_SEARCH_SYSTEM32;
        flag = 0;
        put(exe, file);
        return wasSet;
    }
    return false;
}

constexpr const wchar_t* kLinkedDlls[] = {L"version.dll", L"dwmapi.dll", L"cabinet.dll"};
constexpr wchar_t kLaterDll[] = L"msimg32.dll";            // nothing here is linked with it

bool policiesAreOn() {
    PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY extensionPoints{};
    PROCESS_MITIGATION_IMAGE_LOAD_POLICY images{};
    GetProcessMitigationPolicy(GetCurrentProcess(), ProcessExtensionPointDisablePolicy, &extensionPoints, sizeof extensionPoints);
    GetProcessMitigationPolicy(GetCurrentProcess(), ProcessImageLoadPolicy, &images, sizeof images);
    return extensionPoints.DisableExtensionPoints && images.NoRemoteImages && images.NoLowMandatoryLabelImages && images.PreferSystem32Images;
}

// --loaded-dlls [hardened]: bit 0: a linked DLL came from this program's own folder, bit 1: one loaded later did, bit 2: a policy is off.
int reportLoadedDlls(bool hardened) {
    if (hardened) hardenProcess();
    const int policies = policiesAreOn() == hardened ? 0 : 4;
    BOOL composed = FALSE;
    DWORD ignored = 0;
    DwmIsCompositionEnabled(&composed);                    // keeps both DLLs in the import table
    GetFileVersionInfoSizeW(L"", &ignored);
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const auto isPlanted = [&](HMODULE dll) {
        wchar_t path[MAX_PATH] = L"";
        GetModuleFileNameW(dll, path, MAX_PATH);
        return samePath(parentFolder(path), parentFolder(self));
    };
    const bool linked = std::any_of(std::begin(kLinkedDlls), std::end(kLinkedDlls), [&](const wchar_t* name) { return isPlanted(GetModuleHandleW(name)); });
    return (linked ? 1 : 0) | (isPlanted(LoadLibraryW(kLaterDll)) ? 2 : 0) | policies;
}

// --private-copy <event>: tells the test that it runs, then waits for it.
int actAsPrivateCopy(const std::string& name) {
    const Handle running(OpenEventA(EVENT_MODIFY_STATE, FALSE, (name + "-running").c_str())), finish(OpenEventA(SYNCHRONIZE, FALSE, (name + "-finish").c_str()));
    SetEvent(running.get());
    return WaitForSingleObject(finish.get(), 5000) == WAIT_OBJECT_0 ? 0 : 1;
}

}  // namespace

#pragma comment(lib, "dwmapi")
#pragma comment(lib, "version")

TEST(planted_dlls_are_not_loaded) {
    Sandbox box;
    const fs::path exe = box.root / L"downloads" / L"AtomPlayer-Setup.exe";
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    fs::create_directories(exe.parent_path());
    for (const wchar_t* name : {L"version.dll", L"dwmapi.dll", L"cabinet.dll", kLaterDll}) fs::copy_file(fs::path(system) / name, exe.parent_path() / name);
    CHECK_EQ(run(exe, L"--loaded-dlls hardened"), DWORD{0});
    CHECK_EQ(run(exe, L"--loaded-dlls"), DWORD{2});        // the linker flag alone does not cover what is loaded later
    REQUIRE(removeLoadFlag(exe));
    std::wstring command = L"\"" + exe.wstring() + L"\" --loaded-dlls";             // startCopy() would put the original back
    STARTUPINFOW start{.cb = sizeof start};
    PROCESS_INFORMATION process{};
    REQUIRE(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process));
    const Handle unprotected(process.hProcess), thread(process.hThread);
    WaitForSingleObject(unprotected.get(), 10'000);
    DWORD code = 99;
    GetExitCodeProcess(unprotected.get(), &code);
    CHECK_EQ(code, DWORD{3});                              // so the planted files do work, and the protection is what stops them
}

// --- Who may change the install folder ---

TEST(rights_of_a_new_folder_outside_the_profile) {
    Sandbox box;
    const fs::path drive = box.root / L"drive", folder = drive / L"Programs" / L"Atom Player";
    REQUIRE(makeOpenFolder(drive));
    Locations places = locations();
    places.profile = (box.root / L"profile").wstring();
    replaceLocations(places);
    std::wstring error;
    CHECK(install(optionsFor(folder), pack(box, programFiles("1")), kNoProgress, error));
    const std::wstring expected = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;" + currentUser() + L")";
    CHECK_EQ(rightsOf(folder), expected);
    CHECK_EQ(rightsOf(drive / L"Programs"), expected);     // or somebody could move that one away
    for (const wchar_t* name : {L"AtomPlayer.exe", L"install.ini", L"engine", L"engine\\libmpv-2.dll"}) CHECK(!othersHaveRights(folder / name));
    CHECK(othersHaveRights(drive));                        // not ours to change
    CHECK(uninstall(folder.wstring(), false, kNoProgress, error));
    CHECK(!fs::exists(folder));
}

TEST(rights_of_a_folder_that_others_could_change) {
    Sandbox box;
    const fs::path drive = box.root / L"drive", folder = drive / L"new folder";
    REQUIRE(makeOpenFolder(drive));
    fs::create_directories(folder);                        // made in the folder dialog, for example
    const auto entries = [&] { const std::wstring rights = rightsOf(folder); return rights.substr(rights.find(L'(')); };
    const std::wstring before = entries();
    CHECK(othersHaveRights(folder));
    const Bytes payload = pack(box, programFiles("1"));
    std::wstring error;
    for (int stopAt : {2, 5}) {
        int calls = 0;
        CHECK(!install(optionsFor(folder), payload, [&](double, const std::wstring&) { return ++calls < stopAt; }, error));
        CHECK_EQ(error, L"Cancelled.");
        CHECK_EQ(entries(), before);
        CHECK(!rightsOf(folder).starts_with(L"D:P"));
        CHECK(filesIn(folder).empty());
    }
    CHECK(install(optionsFor(folder), payload, kNoProgress, error));
    CHECK(!othersHaveRights(folder) && !othersHaveRights(folder / L"AtomPlayer.exe") && !othersHaveRights(folder / L"engine" / L"libmpv-2.dll"));

    // An older copy there that was open to everyone gets closed as well, with all its files.
    CHECK(uninstall(folder.wstring(), false, kNoProgress, error));
    put(folder / L"install.ini", "[Atom Player]\nfile=AtomPlayer.exe\n");
    put(folder / L"notes.txt", "mine");
    CHECK(othersHaveRights(folder / L"notes.txt"));
    CHECK(install(optionsFor(folder), payload, kNoProgress, error));
    CHECK(!othersHaveRights(folder) && !othersHaveRights(folder / L"notes.txt"));
}

TEST(rights_in_the_profile_stay_as_they_are) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    CHECK(!rightsOf(box.app()).starts_with(L"D:P"));       // inherited from the profile
    CHECK(!othersHaveRights(box.app()));
}

TEST(rights_foreign_folders_and_links_are_refused) {
    Sandbox box;
    const fs::path real = box.root / L"real", link = box.root / L"link", theirs = box.root / L"theirs";
    fs::create_directories(real);
    fs::create_directories(theirs);
    REQUIRE(makeJunction(link, real));
    const Bytes payload = pack(box, programFiles("1"));
    const auto at = [](const fs::path& p) { return installFolderFor(p.wstring()); };
    CHECK_EQ(at(link), link.wstring());                    // the user's own links are fine
    CHECK_EQ(at(link / L"deeper" / L"Atom Player"), (link / L"deeper" / L"Atom Player").wstring());
    std::wstring error;
    CHECK(install(optionsFor(link / L"Atom Player"), payload, kNoProgress, error));
    CHECK(get(real / L"Atom Player" / L"AtomPlayer.exe") == bytesOf("player 1"));
    CHECK(uninstall((link / L"Atom Player").wstring(), false, kNoProgress, error));
    CHECK(filesIn(real).empty() && isLink(link));
    CHECK(install(optionsFor(link / L"Atom Player"), payload, kNoProgress, error));

    becomeAnotherUser();
    CHECK_EQ(at(link / L"deeper"), L"");
    CHECK_EQ(at(link / L"Atom Player"), L"");
    CHECK_EQ(at(theirs), L"");
    CHECK(!install(optionsFor(link / L"deeper"), payload, kNoProgress, error));
    CHECK(error.find(L"cannot be installed in") != error.npos);
    CHECK(!uninstall((link / L"Atom Player").wstring(), false, kNoProgress, error));
    CHECK(fs::exists(real / L"Atom Player" / L"AtomPlayer.exe") && !fs::exists(real / L"deeper"));
    CHECK_EQ(at(L"C:\\ProgramData\\Atom Player test"), L"C:\\ProgramData\\Atom Player test");            // below folders of Windows
}

TEST(rights_changes_do_not_go_through_a_link) {
    Sandbox box;
    const fs::path drive = box.root / L"drive", folder = drive / L"Atom Player", elsewhere = drive / L"elsewhere";
    REQUIRE(makeOpenFolder(drive));
    fs::create_directories(folder);
    put(elsewhere / L"mine.txt", "mine");
    put(folder / L"install.ini", "[Atom Player]\nfile=AtomPlayer.exe\n");
    REQUIRE(makeJunction(folder / L"shortcut", elsewhere));
    const std::wstring before = rightsOf(elsewhere), fileBefore = rightsOf(elsewhere / L"mine.txt");
    std::wstring error;
    CHECK(install(optionsFor(folder), pack(box, programFiles("1")), kNoProgress, error));
    CHECK(!othersHaveRights(folder));
    CHECK_EQ(rightsOf(elsewhere), before);
    CHECK_EQ(rightsOf(elsewhere / L"mine.txt"), fileBefore);
}

TEST(rights_a_subfolder_of_another_account_is_refused) {
    Sandbox box;
    fs::create_directories(box.root / L"app" / L"engine");
    FileTransaction files((box.root / L"app").wstring());
    std::wstring error;
    CHECK(files.stage(L"engine\\a.dll", error) != nullptr);
    becomeAnotherUser();
    CHECK(files.stage(L"engine\\b.dll", error) == nullptr);
    CHECK(error.find(L"belongs to another user") != error.npos);
}

TEST(rights_are_known_per_drive) {
    wchar_t windows[MAX_PATH];
    GetWindowsDirectoryW(windows, MAX_PATH);
    CHECK(driveHasPermissions(windows));
    CHECK(driveHasPermissions(std::wstring(windows) + L"\\not\\there"));
}

// --- Damaged payloads, names, and the uninstaller's copy ---

TEST(a_wrong_file_hash_changes_nothing) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const auto state = [&] { return std::pair(filesIn(box.root / L"programs"), box.registryEntries()); };
    const auto before = state();
    const Bytes good = pack(box, programFiles("2"));
    const auto files = listPayload(good);
    size_t at = 52;                                        // the first file: size 8, hash 32, name length 2, name
    for (const PayloadFile& file : files) {
        Bytes bad = good;
        bad[at + 8] ^= 1;
        rehash(bad);                                       // the list of files looks genuine
        CHECK_EQ(listPayload(bad).size(), files.size());
        std::wstring error;
        CHECK(!install(defaultOptions(), bad, kNoProgress, error));
        CHECK(error.find(L"damaged") != error.npos);
        CHECK(state() == before);
        at += 42 + file.relativePath.size() * 2;
    }
}

TEST(a_staged_file_cannot_be_changed_before_it_is_placed) {
    Sandbox box;
    const fs::path out = box.root / L"out";
    const Bytes payload = pack(box, programFiles("1"));
    std::wstring error;
    int tried = 0, opened = 0;
    CHECK(extractPayload(payload, out.wstring(), [&](double f, const std::wstring&) {
        if (f < 1) return true;                            // everything is unpacked and checked now
        for (const wchar_t* name : {L"AtomPlayer.exe.new", L"engine\\libmpv-2.dll.new"}) {
            ++tried;
            const Handle file(CreateFileW((out / name).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
            opened += file ? 1 : 0;
            opened += MoveFileW((out / name).c_str(), (box.root / L"stolen").c_str()) ? 1 : 0;
        }
        return true;
    }, error));
    CHECK(tried >= 2);
    CHECK_EQ(opened, 0);
    CHECK(get(out / L"AtomPlayer.exe") == bytesOf("player 1"));
}

TEST(random_names_differ) {
    CHECK_EQ(randomName().size(), size_t{32});
    CHECK(randomName() != randomName());
}

TEST(the_uninstaller_continues_from_a_private_copy) {
    Sandbox box;
    const std::wstring event = L"Local\\atom-copy-" + randomName();
    const Handle running(CreateEventW(nullptr, TRUE, FALSE, (event + L"-running").c_str())), finish(CreateEventW(nullptr, TRUE, FALSE, (event + L"-finish").c_str()));
    const fs::path temp = scratchRoot() / L"temp";
    const auto copies = [&] {
        std::vector<fs::path> found;
        for (const auto& entry : fs::directory_iterator(temp)) if (entry.path().filename().wstring().starts_with(L"Atom Player ")) found.push_back(entry.path());
        return found;
    };
    CHECK(copies().empty());
    std::wstring error;
    REQUIRE(startPrivateCopy(L"--private-copy " + event, error));
    CHECK_EQ(WaitForSingleObject(running.get(), 5000), DWORD{WAIT_OBJECT_0});
    const auto found = copies();
    REQUIRE(found.size() == 1);
    CHECK(!othersHaveRights(found[0]));
    CHECK_EQ(rightsOf(found[0]).substr(0, 3), L"D:P");
    CHECK(fs::exists(found[0] / L"setup_tests.exe"));
    SetEvent(finish.get());
    std::error_code busy;
    for (int i = 0; i < 50 && (fs::remove_all(found[0], busy), busy); ++i) Sleep(50);
    CHECK(copies().empty());
    CHECK(needsPrivateCopy() == (fs::path(ATOM_ROOT).root_name() != temp.root_name()));       // the tests run from the project's drive
}

TEST(uninstalling_waits_for_the_program_that_started_the_copy) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Handle uninstaller(startPlayer(box.app() / L"Uninstall.exe", L"leaving"));
    std::wstring error;
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(!isRunning(uninstaller));
    CHECK(!fs::exists(box.app()));
}

// --- Junctions and links ---

TEST(link_unpacking_does_not_follow_one) {
    Sandbox box;
    const fs::path precious = preciousFolder(box), out = box.root / L"out";
    put(out / L"AtomPlayer.exe", "old player");
    REQUIRE(makeJunction(out / L"engine", precious));
    const Snapshot before = filesIn(precious);
    std::wstring error;
    CHECK(!extractPayload(pack(box, programFiles("2")), out.wstring(), {}, error));
    CHECK(error.find(L"link") != error.npos);
    CHECK(filesIn(precious) == before);
    CHECK(get(out / L"AtomPlayer.exe") == bytesOf("old player"));
    CHECK(isLink(out / L"engine"));
}

TEST(link_an_update_does_not_follow_one) {
    Sandbox box;
    const fs::path precious = preciousFolder(box);
    CHECK(installDefault(pack(box, programFiles("1"))));
    REQUIRE(swapEngineForLink(box, precious));
    const Snapshot before = filesIn(precious);
    std::wstring error;
    CHECK(!install(defaultOptions(), pack(box, programFiles("2")), kNoProgress, error));
    CHECK(error.find(L"link") != error.npos);
    CHECK(filesIn(precious) == before);
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 1"));
}

TEST(link_uninstalling_does_not_follow_one) {
    Sandbox box;
    const fs::path precious = preciousFolder(box);
    CHECK(installDefault(pack(box, programFiles("1"))));
    REQUIRE(swapEngineForLink(box, precious));
    const Snapshot before = filesIn(precious);
    std::wstring error;
    CHECK(uninstall(box.app().wstring(), true, kNoProgress, error));
    CHECK(filesIn(precious) == before);
    CHECK(!fs::exists(box.app() / L"AtomPlayer.exe"));
    CHECK(isLink(box.app() / L"engine"));                  // not ours, so it stays
}

TEST(link_in_the_data_folder_is_not_followed) {
    Sandbox box;
    const fs::path precious = preciousFolder(box), data = localDataFolder();
    const Snapshot before = filesIn(precious);
    CHECK(installDefault(pack(box, programFiles("1"))));
    put(data / L"updates" / L"setup.exe", "update");
    REQUIRE(makeJunction(data / L"cache", precious));
    REQUIRE(makeJunction(data / L"updates" / L"deeper", precious));
    std::wstring error;
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(filesIn(precious) == before);
    CHECK(!isLink(data / L"cache") && !fs::exists(data / L"updates"));

    CHECK(installDefault(pack(box, programFiles("1"))));
    fs::remove_all(data);
    REQUIRE(makeJunction(data, precious));                 // the data folder itself
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(filesIn(precious) == before);
}

// Changes the engine folder into a link at every single step in turn.
TEST(link_swapped_in_during_an_update) {
    Sandbox box;
    const fs::path precious = preciousFolder(box);
    const Snapshot before = filesIn(precious);
    int swaps = 0;
    for (int swapAt = 1; swapAt < 30; ++swapAt) {
        fs::remove_all(box.app());
        fs::remove_all(box.root / L"moved away");
        CHECK(installDefault(pack(box, programFiles("1"))));
        int calls = 0;
        std::wstring error;
        install(defaultOptions(), pack(box, programFiles("2")), [&](double, const std::wstring&) {
            if (++calls == swapAt) swaps += swapEngineForLink(box, precious);
            return true;
        }, error);
        if (filesIn(precious) != before) { test::fail(__FILE__, __LINE__, "changed through a link put there at step " + std::to_string(swapAt)); break; }
        if (calls < swapAt) break;
    }
    CHECK(swaps > 0);                                      // or this test proves nothing
}

TEST(link_swapped_in_while_uninstalling) {
    Sandbox box;
    const fs::path precious = preciousFolder(box);
    const Snapshot before = filesIn(precious);
    int swaps = 0;
    for (int swapAt = 1; swapAt < 30; ++swapAt) {
        for (const bool cancel : {false, true}) {
            fs::remove_all(box.app());
            fs::remove_all(box.root / L"moved away");
            CHECK(installDefault(pack(box, programFiles("1"))));
            int calls = 0;
            std::wstring error;
            uninstall(box.app().wstring(), false, [&](double, const std::wstring&) {
                if (++calls == swapAt) swaps += swapEngineForLink(box, precious);
                return !cancel || calls <= swapAt;
            }, error);
            if (filesIn(precious) != before) { test::fail(__FILE__, __LINE__, "changed through a link put there at step " + std::to_string(swapAt)); return; }
            if (calls < swapAt) swapAt = 30;
        }
    }
    CHECK(swaps > 0);
}

TEST(hard_links_protect_nothing_but_lose_nothing) {        // another name of a file must not lead to its content
    Sandbox box;
    const fs::path precious = preciousFolder(box) / L"version.txt";
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(installDefault(payload));
    const auto relink = [&](const fs::path& name) { fs::remove(name); return CreateHardLinkW(name.c_str(), precious.c_str(), nullptr) != 0; };
    for (const wchar_t* name : {L"engine\\version.txt", L"engine\\version.txt.new", L"AtomPlayer.exe.atom-old"}) CHECK(relink(box.app() / name));
    CHECK(relink(box.desktopLink()));
    CHECK(installDefault(pack(box, programFiles("2"))));
    CHECK(get(precious) == bytesOf("precious"));
    CHECK(get(box.app() / L"engine" / L"version.txt") == bytesOf("engine 2"));
    CHECK(relink(box.app() / L"engine" / L"version.txt") && relink(box.desktopLink()));
    InstallOptions options = defaultOptions();
    options.desktopShortcut = true;
    std::wstring error;
    CHECK(!install(options, payload, [](double f, const std::wstring&) { return f < 1; }, error));       // puts the shortcuts back
    CHECK(get(precious) == bytesOf("precious"));
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(get(precious) == bytesOf("precious"));
}

// The list of files and the files themselves have to come from one and the same folder.
TEST(link_to_the_whole_folder_swapped_while_uninstalling) {
    Sandbox box;
    const fs::path app = box.root / L"real", link = box.root / L"link", precious = box.root / L"precious";
    const Bytes payload = pack(box, programFiles("1"));
    std::wstring error;
    CHECK(install(optionsFor(app), payload, kNoProgress, error));
    for (const auto& [name, content] : filesIn(app)) if (content != "/" && name != L"install.ini") put(precious / name, "mine");
    const auto before = filesIn(precious);
    for (const wchar_t* swapAt : {L"Closing", L"Removing"}) {
        fs::remove_all(app);
        fs::remove(link);
        CHECK(install(optionsFor(app), payload, kNoProgress, error));
        REQUIRE(makeJunction(link, app));
        const Handle player(startPlayer(app / L"AtomPlayer.exe", L"leaving"));
        bool swapped = false;
        uninstall(link.wstring(), false, [&](double, const std::wstring& step) {
            std::error_code busy;
            if (!swapped && step.starts_with(swapAt)) swapped = fs::remove(link, busy) && makeJunction(link, precious);
            return true;
        }, error);
        CHECK(swapped);
        CHECK(filesIn(precious) == before);
    }
}

TEST(link_in_place_of_a_shortcut_is_replaced) {
    Sandbox box;
    const fs::path shortcut = box.root / L"desktop" / L"Atom Player.lnk", precious = box.root / L"precious.txt";
    put(precious, "mine");
    fs::create_directories(shortcut.parent_path());
    if (!CreateSymbolicLinkW(shortcut.c_str(), precious.c_str(), SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
        std::printf("  symbolic links need developer mode here\n");
        throw test::Skip{};
    }
    InstallOptions options = defaultOptions();
    options.desktopShortcut = true;
    std::wstring error;
    CHECK(install(options, pack(box, programFiles("1")), kNoProgress, error));
    CHECK(get(precious) == bytesOf("mine"));
    CHECK(fs::is_regular_file(fs::symlink_status(shortcut)));
}
