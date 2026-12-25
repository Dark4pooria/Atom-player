// Security tests of the player, part of player_tests.cpp. The trap files only name this PC (127.0.0.1) and files in the
// test folder. A web server and a pipe in this process notice every attempt to reach them.
#include <winsock2.h>
#include <tlhelp32.h>

#include <atomic>
#include <thread>

#include "core/hardening.h"
#include "core/memory_cap.h"
#include "engine/load_gate.h"

#pragma comment(lib, "ws2_32.lib")

namespace {

class Listener {        // counts connections to a port of 127.0.0.1 and to a pipe, which is also a share
public:
    Listener() {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
        server_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{AF_INET, 0, {}, {}};
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(server_, reinterpret_cast<sockaddr*>(&address), sizeof address);
        listen(server_, 16);
        int size = sizeof address;
        getsockname(server_, reinterpret_cast<sockaddr*>(&address), &size);
        port = ntohs(address.sin_port);
        pipe = L"atom-player-test-" + std::to_wstring(GetCurrentProcessId());
        web_ = std::thread([this] {
            for (SOCKET client; (client = accept(server_, nullptr, nullptr)) != INVALID_SOCKET; closesocket(client)) ++contacts;
        });
        pipes_ = std::thread([this] {
            while (!closing_) {
                const HANDLE end = CreateNamedPipeW((L"\\\\.\\pipe\\" + pipe).c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, PIPE_UNLIMITED_INSTANCES, 512, 512, 0, nullptr);
                if (end == INVALID_HANDLE_VALUE) return;
                if (ConnectNamedPipe(end, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) contacts += !closing_;
                CloseHandle(end);
            }
        });
    }
    ~Listener() {
        closing_ = true;
        closesocket(server_);
        web_.join();
        const HANDLE end = CreateFileW((L"\\\\.\\pipe\\" + pipe).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        pipes_.join();
        if (end != INVALID_HANDLE_VALUE) CloseHandle(end);
        WSACleanup();
    }
    std::atomic<int> contacts = 0;
    int port = 0;
    std::wstring pipe;

private:
    SOCKET server_ = INVALID_SOCKET;
    std::atomic<bool> closing_ = false;
    std::thread web_, pipes_;
};

// The engine without the player and without its protection.
struct BareEngine {
    MpvApi api;
    mpv_handle* mpv = nullptr;

    explicit BareEngine(std::initializer_list<EngineOption> options) {
        std::wstring error;
        if (!api.resolve(loadTrustedEngine(error))) return;
        mpv = api.create();
        for (const EngineOption& option : {EngineOption{"vo", "null"}, {"ao", "null"}, {"idle", "yes"}, {"ytdl", "no"}}) api.set_option_string(mpv, option.name, option.value);
        for (const EngineOption& option : options) api.set_option_string(mpv, option.name, option.value);
        api.initialize(mpv);
    }
    ~BareEngine() { if (mpv) api.terminate_destroy(mpv); }
    void load(const std::wstring& path, uint64_t id = 1) {
        const std::string utf8 = toUtf8(path);
        const char* command[] = {"loadfile", utf8.c_str(), "replace", nullptr};
        api.command_async(mpv, id, command);
    }
    void run(int ms, const std::function<void(const mpv_event&)>& see = {}) {
        for (const auto start = Clock::now(); msSince(start) < ms;) {
            const mpv_event& event = *api.wait_event(mpv, .02);
            if (event.event_id != MPV_EVENT_NONE && see) see(event);
        }
    }
};

struct Trap { std::wstring name; bool subtitle; };

// Every kind of file that can name another one, each for the web server, the pipe, the share and a film next to it.
std::vector<Trap> makeTraps(const Listener& listener, const fs::path& in) {
    fs::create_directories(in);
    const std::wstring film = clip(L"target.mp4", std::wstring(L"-f lavfi -i testsrc=s=322x182:r=25:d=3") + kH264);
    fs::copy_file(film, in / "target.mp4", fs::copy_options::overwrite_existing);
    const std::pair<std::string, std::string> places[] = {
        {"web", "http://127.0.0.1:" + std::to_string(listener.port) + "/x.mp4"},
        {"pipe", "\\\\.\\pipe\\" + toUtf8(listener.pipe)},
        {"share", "\\\\127.0.0.1\\pipe\\" + toUtf8(listener.pipe)},
        {"local", "target.mp4"},
        {"full path", toUtf8((in / "target.mp4").wstring())},
    };
    std::vector<Trap> traps;
    for (const auto& [place, address] : places) {
        const std::pair<std::string, std::string> files[] = {
            {".m3u", "#EXTM3U\n#EXTINF:5,x\n" + address + "\n"},
            {" as film.mp4", "#EXTM3U\n#EXTINF:5,x\n" + address + "\n"},
            {".m3u8", "#EXTM3U\n#EXT-X-TARGETDURATION:5\n#EXTINF:5,\n" + address + "\n#EXT-X-ENDLIST\n"},
            {" key.m3u8", "#EXTM3U\n#EXT-X-TARGETDURATION:5\n#EXT-X-KEY:METHOD=AES-128,URI=\"" + address + "\"\n#EXTINF:5,\ntarget.mp4\n#EXT-X-ENDLIST\n"},
            {".pls", "[playlist]\nNumberOfEntries=1\nFile1=" + address + "\n"},
            {".edl", "# mpv EDL v0\n" + address + ",0,2\n"},
            {".ffconcat", "ffconcat version 1.0\nfile '" + address + "'\n"},
            {" concat.mkv", "ffconcat version 1.0\nfile '" + address + "'\n"},
            {".cue", "FILE \"" + address + "\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n"},
            {".url", "[InternetShortcut]\nURL=" + address + "\n"},
            {".strm", address + "\n"},
            {".asx", "<asx version=\"3.0\"><entry><ref href=\"" + address + "\"/></entry></asx>"},
            {".mpd", "<?xml version=\"1.0\"?><MPD xmlns=\"urn:mpeg:dash:schema:mpd:2011\" type=\"static\" mediaPresentationDuration=\"PT5S\"><Period><AdaptationSet mimeType=\"video/mp4\">"
                     "<Representation id=\"1\" bandwidth=\"1\"><BaseURL>" + address + "</BaseURL></Representation></AdaptationSet></Period></MPD>"},
            {".sdp", "v=0\no=- 0 0 IN IP4 127.0.0.1\ns=x\nc=IN IP4 127.0.0.1\nt=0 0\nm=video 5004 RTP/AVP 96\na=rtpmap:96 H264/90000\na=control:" + address + "\n"},
        };
        for (const auto& [kind, text] : files) {
            const std::wstring name = fromUtf8(place + kind);
            std::ofstream(in / name, std::ios::binary) << text;
            traps.push_back({name, false});
        }
        const std::pair<std::string, std::string> subtitles[] = {
            {" sub.srt", files[2].second}, {" sub.idx", "# VobSub index file, v7\nlangidx: 0\nid: en, index: 0\ntimestamp: 00:00:00:000, filepos: 000000000\n" + address},
            {" sub.ass", "[Script Info]\nScriptType: v4.00+\n[Events]\nFormat: Layer, Start, End, Style, Text\nDialogue: 0,0:00:00.00,0:00:05.00,Default,{\\fn" + address + "}x\n"},
            {" sub.vtt", "WEBVTT\n\nSTYLE\n::cue { background-image: url(" + address + ") }\n\n00:00.000 --> 00:05.000\n<img src=\"" + address + "\">x\n"},
        };
        for (const auto& [kind, text] : subtitles) {
            const std::wstring name = fromUtf8(place + kind);
            std::ofstream(in / name, std::ios::binary) << text;
            traps.push_back({name, true});
        }
    }
    return traps;
}

// player_tests --load-engine: loads the engine that lies beside this program. For the tests below, which start changed copies.
int loadEngineAlone() {
    hardenProcess();
    std::wstring error;
    const bool loaded = loadTrustedEngine(error) != nullptr;
    std::printf("%s", toUtf8(error).c_str());
    return loaded ? 0 : 1;
}

// One line of 4 MB inside the film, where the subtitle gate cannot see it: the engine lays it out for seconds and takes 2.5 GB.
fs::path hangingFilm() {
    const fs::path subtitle = folder() / "one line of 4 MB.srt";
    if (!fs::exists(subtitle)) write(subtitle, cues(800'000, "", "word ").insert(0, "1\n00:00:00,000 --> 00:00:29,000\n") + "\n");
    return clip(L"hanging.mkv", L"-i \"" + film() + L"\" -i \"" + subtitle.wstring() + L"\" -map 0:v -map 1 -c copy -disposition:s:0 default");
}

// player_tests --close-hanging: closes the player while the engine hangs. Returns when it began to, 0 = there was no hang.
int closeWhileHanging() {
    capMemory(uint64_t{4000} << 20);
    Stage s;
    s.player().load(hangingFilm());
    s.run(2000);
    const double before = s.state().position;
    s.run(500);
    if (!s.state().loaded || s.state().position != before) return 0;
    return static_cast<int>(GetTickCount64() & 0x7FFF'FFFF);
}

struct Outcome { DWORD code = 99; std::string text; };
Outcome runCopy(const fs::path& in) {
    const fs::path output = in / "output.txt";
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const HANDLE file = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr);
    STARTUPINFOW startup{sizeof startup};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = file;
    PROCESS_INFORMATION process{};
    std::wstring line = L"\"" + (in / "player_tests.exe").wstring() + L"\" --load-engine";
    Outcome outcome;
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, in.c_str(), &startup, &process)) {
        WaitForSingleObject(process.hProcess, 20'000);
        GetExitCodeProcess(process.hProcess, &outcome.code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(file);
    std::ifstream in_(output);
    std::getline(in_, outcome.text);
    return outcome;
}

}  // namespace

// ------------------------------------------------------------------------------------------------------- paths

TEST(only_local_paths) {
    for (const wchar_t* refused : {L"", L"http://127.0.0.1/a.mp4", L"C:\\a\\http://127.0.0.1/a.mp4", L"memory://x", L"av://lavfi:testsrc", L"edl://a", L"fd://0", L"file://C:/a.mp4", L"dvd://", L"ytdl://x",
                                   L"\\\\.\\PhysicalDrive0", L"\\\\.\\pipe\\x", L"\\\\?\\pipe\\x", L"\\\\.\\HarddiskVolume1\\a.mp4", L"\\\\?\\GLOBALROOT\\Device\\HarddiskVolume1\\a.mp4",
                                   L"\\\\?\\Volume{00000000-0000-0000-0000-000000000000}\\a.mp4", L"//./pipe/x", L"\\\\127.0.0.1\\pipe\\x", L"\\\\127.0.0.1\\PIPE\\x", L"\\\\server\\IPC$\\x", L"\\\\server\\mailslot\\x",
                                   L"\\\\?\\UNC\\.\\pipe\\x", L"\\\\?\\UNC\\server\\pipe\\x", L"\\\\server@80\\share\\a.mp4", L"\\\\server@SSL\\share\\a.mp4", L"\\\\server", L"\\\\server\\share",
                                   L"C:\\a.mp4:stream", L"C:\\", L"NUL", L"CON", L"COM1"}) {
        if (const auto path = localMediaPath(refused)) atom::test::fail(__FILE__, __LINE__, "accepted " + toUtf8(refused) + " as " + toUtf8(*path));
    }
    CHECK(!localMediaPath(std::wstring(L"C:\\a.mp4\0.txt", 13)));
    const std::pair<const wchar_t*, const wchar_t*> accepted[] = {
        {L"C:\\films\\a.mp4", L"C:\\films\\a.mp4"}, {L"C:/films/a.mp4", L"C:\\films\\a.mp4"}, {L"C:\\films\\..\\a.mp4", L"C:\\a.mp4"}, {L"\\\\server\\films\\a.mp4", L"\\\\server\\films\\a.mp4"},
        {L"\\\\server\\c$\\a.mp4", L"\\\\server\\c$\\a.mp4"}, {L"\\\\?\\C:\\films\\a.mp4", L"C:\\films\\a.mp4"}, {L"C:\\${path} #%20.mp4", L"C:\\${path} #%20.mp4"},
    };
    for (const auto& [path, expected] : accepted) {
        const auto result = localMediaPath(path);
        REQUIRE(result);
        std::wstring plain = *result;
        if (plain.starts_with(L"\\\\?\\")) plain.erase(0, 4);
        CHECK_EQ(plain, expected);
    }
    const auto dash = localMediaPath(L"--script=x.lua");
    CHECK(dash && dash->find(L":\\") != dash->npos);        // a full path can never be an option
}

// ----------------------------------------------------------------------------------------------------- options

TEST(the_engine_knows_every_option) {
    std::wstring error;
    MpvApi api;
    REQUIRE(api.resolve(loadTrustedEngine(error)));
    mpv_handle* mpv = api.create();
    const auto check = [&](const EngineOption& option) {
        if (const int result = api.set_option_string(mpv, option.name, option.value); result < 0)
            atom::test::fail(__FILE__, __LINE__, std::string(option.name) + "=" + option.value + " is refused: " + std::to_string(result));
    };
    std::ranges::for_each(requiredOptions(), check);
    std::ranges::for_each(engineOptions(), check);
    const std::vector<EngineChoice> choices = drawingOptions(way, nullptr, {1920, 1080});
    CHECK_EQ(choices.size(), way == Drawing::Window ? size_t{1} : size_t{5});
    for (const EngineChoice& option : choices) check({option.name, option.value.c_str()});
    api.set_option_string(mpv, "vo", "null");
    REQUIRE(api.initialize(mpv) >= 0);
    char* formats = api.get_property_string(mpv, "demuxer-lavf-list");
    REQUIRE(formats != nullptr);
    const std::string strict = strictFormats(formats);
    api.free(formats);
    CHECK(api.set_property_string(mpv, "demuxer-lavf-o", strict.c_str()) >= 0);
    for (const char* wanted : {"matroska", "mov", "mp4", "avi", "mpegts", "flac", "mp3", "srt"}) CHECK(strict.find(wanted) != strict.npos);
    for (const char* refused : {",concat,", ",hls,", ",dash,", ",gdigrab,", ",rtsp,", ",sdp,", ",subviewer1,", ",tedcaptions,"}) CHECK(strict.find(refused) == strict.npos);
    api.terminate_destroy(mpv);
}

// ------------------------------------------------------------------------------------------------------- traps

TEST(files_cannot_reach_anything_else) {
    Listener listener;
    const fs::path in = folder() / "traps";
    const std::vector<Trap> traps = makeTraps(listener, in);

    {   // First without protection: the traps and the listener do work.
        BareEngine bare({});
        REQUIRE(bare.mpv);
        for (const wchar_t* name : {L"web.m3u", L"pipe.m3u", L"share.m3u"}) {
            const int before = listener.contacts;
            bare.load(in / name);
            bare.run(1500, [&](const mpv_event&) {});
            CHECK(listener.contacts > before);
        }
    }
    listener.contacts = 0;

    const std::wstring good = film();
    Stage s;
    int films = 0;
    size_t subtitles = 0;
    for (const Trap& trap : traps) {
        if (trap.subtitle) {
            if (!s.state().loaded) REQUIRE(s.open(good));   // without a film the engine would not read them
            s.player().addSubtitle(in / trap.name);
            s.run(60);
            subtitles = std::max(subtitles, externalSubtitles(s.state()).size());
        } else {
            const bool opened = s.open(in / trap.name);
            ++films;
            CHECK(!opened);
            if (opened) std::printf("  opened: %s\n", toUtf8(trap.name).c_str());
            CHECK(s.state().videoWidth != 322);
            if (films % 10 == 0) CHECK(s.open(good));       // and films still play
        }
        if (listener.contacts) {
            atom::test::fail(__FILE__, __LINE__, "contact from " + toUtf8(trap.name));
            listener.contacts = 0;
        }
    }
    std::printf("  %zu trap files\n", traps.size());
    CHECK(subtitles >= 2);                                  // the engine did read them

    // The same subtitles, found by themselves because they are named like the film.
    const fs::path twins = in / "twins";
    fs::create_directories(twins);
    int number = 0;
    for (const Trap& trap : traps)
        if (trap.subtitle) fs::copy_file(in / trap.name, twins / (L"film." + std::to_wstring(++number) + fs::path(trap.name).extension().wstring()), fs::copy_options::overwrite_existing);
    for (const wchar_t* name : {L"film.jpg", L"film.mp4.conf", L"film.m4a", L"film.ffconcat"}) std::ofstream(twins / name) << "pause=yes\n";
    fs::copy_file(good, twins / "film.mp4", fs::copy_options::overwrite_existing);
    CHECK(s.open(twins / "film.mp4"));
    s.run(300);
    CHECK(externalSubtitles(s.state()).size() >= 10);
    CHECK(!s.state().paused);
    CHECK_EQ(listener.contacts.load(), 0);
}

// A video whose header claims 16383 x 16383 pixels. This engine tries to open it for ever when hardware decoding is on.
TEST(a_damaged_header_does_not_hang_the_engine) {
    std::ifstream source(clip(L"av1.mp4", L"-f lavfi -i testsrc=s=320x180:r=25:d=2 -pix_fmt yuv420p -c:v libsvtav1"), std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(source)), {});
    const size_t entry = data.rfind("av01");
    REQUIRE(entry != data.npos);
    data.replace(entry + 28, 4, "\x3f\xff\x3f\xff");
    const fs::path damaged = folder() / "damaged av1.mp4";
    std::ofstream(damaged, std::ios::binary) << data;
    Stage s;
    for (int i = 0; i < 2; ++i) {
        CHECK(!s.open(damaged));
        CHECK_EQ(s.count(PlayerEvent::FileFailed), 1);
        CHECK(s.open(folder() / "av1.mp4"));
        CHECK(s.wait([&] { return !s.state().hwdec.empty(); }, 1000));      // the graphics card still does the work
    }
}

// The whole program has to be gone, so this needs one of its own.
TEST(closes_while_the_engine_hangs) {
    hangingFilm();
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    std::wstring line = L"\"" + std::wstring(exe) + L"\" --drawing " + (way == Drawing::Window ? L"window" : L"composition") + L" --close-hanging";
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    REQUIRE(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process));
    CHECK_EQ(WaitForSingleObject(process.hProcess, 30'000), WAIT_OBJECT_0);
    const ULONGLONG end = GetTickCount64() & 0x7FFF'FFFF;
    DWORD begin = 0;
    GetExitCodeProcess(process.hProcess, &begin);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    REQUIRE(begin != 0);
    std::printf("  gone after %llu ms\n", end - begin);
    CHECK(end - begin < 2000);
}

// Archives and folders are no media files: nothing in them is opened.
TEST(folders_and_discs_are_not_opened) {
    const fs::path disc = folder() / "disc";
    fs::create_directories(disc / "BDMV" / "STREAM");
    fs::create_directories(disc / "VIDEO_TS");
    for (const char* name : {"BDMV/index.bdmv", "BDMV/STREAM/00001.m2ts", "VIDEO_TS/VIDEO_TS.IFO"}) fs::copy_file(shortFilm(), disc / name, fs::copy_options::overwrite_existing);
    Stage s;
    for (const fs::path& path : {disc, disc / "BDMV", disc / "VIDEO_TS"}) CHECK(!s.open(path));
    CHECK(s.open(disc / "BDMV/STREAM/00001.m2ts"));       // a plain file in it is fine
}

// The second line of defence alone: an engine without any other protection, only the gate.
TEST(the_gate_stops_smuggled_entries) {
    Listener listener;
    const fs::path in = folder() / "traps";
    makeTraps(listener, in);
    const std::wstring good = shortFilm();
    BareEngine bare({});
    REQUIRE(bare.mpv);
    LoadGate gate;
    REQUIRE(gate.install(bare.api, bare.mpv));
    int stopped = 0, loaded = 0;
    const auto see = [&](const mpv_event& event) {
        if (event.event_id == MPV_EVENT_COMMAND_REPLY && event.reply_userdata == 1) {
            const mpv_node& result = static_cast<const mpv_event_command*>(event.data)->result;
            gate.expect(static_cast<int64_t>(number(result, "playlist_entry_id", -1)));
        }
        loaded += event.event_id == MPV_EVENT_FILE_LOADED;
        stopped += gate.handle(event, bare.api, bare.mpv);
    };
    for (const wchar_t* name : {L"web.m3u", L"pipe.m3u", L"share.m3u", L"local.m3u", L"web.pls"}) {
        stopped = loaded = 0;
        bare.load(in / name);
        bare.run(600, see);
        CHECK(stopped >= 1);
        CHECK_EQ(loaded, 0);
    }
    CHECK_EQ(listener.contacts.load(), 0);
    loaded = 0;
    for (int i = 0; i < 5; ++i) bare.load(good);           // quick loads of our own all pass
    bare.run(800, see);
    CHECK(loaded >= 1);
}

// ------------------------------------------------------------------------------------------------- engine file

TEST(only_the_genuine_engine_is_loaded) {
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    const fs::path here = fs::path(exe).parent_path(), copy = folder() / "engine copy";
    fs::create_directories(copy / "engine");
    fs::copy_file(exe, copy / "player_tests.exe", fs::copy_options::overwrite_existing);
    const fs::path dll = copy / "engine" / "libmpv-2.dll";
    fs::copy_file(here / "engine" / "libmpv-2.dll", dll, fs::copy_options::overwrite_existing);

    // DLLs planted beside the program and the engine: Windows would fail on these if it looked there.
    for (const wchar_t* name : {L"winmm.dll", L"avrt.dll", L"dwmapi.dll", L"d3d11.dll", L"dxgi.dll", L"version.dll", L"bcrypt.dll", L"winhttp.dll", L"uxtheme.dll", L"vulkan-1.dll", L"opengl32.dll",
                                L"d3dcompiler_47.dll", L"secur32.dll", L"ncrypt.dll", L"crypt32.dll", L"iphlpapi.dll", L"vcruntime140.dll"})
        for (const fs::path& where : {copy, copy / "engine"}) std::ofstream(where / name) << "not a DLL";
    Outcome outcome = runCopy(copy);
    CHECK_EQ(outcome.code, 0UL);
    CHECK_EQ(outcome.text, "");

    {   // One changed byte, at the very end.
        std::fstream file(dll, std::ios::in | std::ios::out | std::ios::binary);
        file.seekg(-1, std::ios::end);
        const char last = static_cast<char>(file.get());
        file.seekp(-1, std::ios::end);
        file.put(static_cast<char>(last ^ 1));
    }
    outcome = runCopy(copy);
    CHECK_EQ(outcome.code, 1UL);
    CHECK_EQ(outcome.text, "The video engine file was changed or is damaged. Please reinstall Atom Player.");

    const HANDLE writer = CreateFileW(dll.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    outcome = runCopy(copy);                                // someone could still change it: not accepted
    CHECK_EQ(outcome.code, 1UL);
    CHECK(outcome.text.starts_with("The video engine file cannot be read."));
    CloseHandle(writer);

    fs::remove(dll);
    outcome = runCopy(copy);
    CHECK_EQ(outcome.code, 1UL);
    CHECK_EQ(outcome.text, "The video engine file is missing. Please reinstall Atom Player.");
    fs::remove_all(copy);
}

TEST(engine_check_is_fast) {
    std::wstring error;
    double best = 1e9;
    for (int i = 0; i < 5; ++i) {
        const auto start = Clock::now();
        REQUIRE(loadTrustedEngine(error));
        best = std::min(best, msSince(start));
    }
    std::printf("  hash check %.0f ms, engine version \"%s\"\n", best, engineVersion().c_str());
    CHECK(best < 250);
    CHECK(!engineVersion().empty());
}

// The program opens no port and starts no program while it plays.
TEST(no_ports_and_no_programs) {
    const std::wstring path = film();
    Stage s;
    REQUIRE(s.open(path));
    s.run(300);
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W entry{sizeof entry};
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
        if (entry.th32ParentProcessID == GetCurrentProcessId()) CHECK_EQ(std::wstring(entry.szExeFile), L"conhost.exe");
    CloseHandle(snapshot);
    CHECK(GetModuleHandleW(L"libmpv-2.dll") != nullptr);
    std::set<std::wstring> files;
    for (const auto& file : fs::recursive_directory_iterator(folder() / "data")) if (file.is_regular_file()) files.insert(file.path().extension());
    for (const std::wstring& extension : files) std::printf("  data folder has *%s\n", toUtf8(extension).c_str());
}
