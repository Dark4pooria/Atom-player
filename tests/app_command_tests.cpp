// Part of app_tests: what the menus show, what the keys mean and what the commands do.
#include <set>

#include "app/commands.h"
#include "app_stage.h"
#include "check.h"

using namespace atom;
using stage::Stage;

namespace {

struct Host : CommandHost {
    std::string called;
    HWND dialogOwner() override { return nullptr; }
    void toggleFullscreen() override { called += "full "; }
    void toggleLibrary() override { called += "library "; }
    void focusSearch() override { called += "search "; }
    void escape() override { called += "escape "; }
    void toggleVideoEffects() override { called += "video "; }
    void toggleAudioEffects() override { called += "audio "; }
    void showAbout() override { called += "about "; }
    void quit() override { called += "quit "; }
};

std::vector<ui::MenuItem> allItems(const App& app) {
    std::vector<ui::MenuItem> all;
    const std::function<void(const std::vector<ui::MenuItem>&)> take = [&](const std::vector<ui::MenuItem>& items) {
        for (const ui::MenuItem& item : items) {
            if (item.children.empty() && !item.separator) all.push_back(item);
            take(item.children);
        }
    };
    for (const MenuGroup& group : buildMenus(app, false, true)) take(group.items);
    return all;
}

ui::MenuItem itemOf(const App& app, Cmd cmd, int offset = 0) {
    const std::vector<ui::MenuItem> all = allItems(app);
    const auto found = std::ranges::find(all, static_cast<int>(cmd) + offset, &ui::MenuItem::id);
    CHECK(found != all.end());
    return found == all.end() ? ui::MenuItem{} : *found;
}

// The command for "Ctrl+Shift+E".
std::optional<Cmd> commandForText(std::wstring text) {
    const auto modifier = [&text](const std::wstring& name) { return text.starts_with(name) && (text.erase(0, name.size()), true); };
    const bool ctrl = modifier(L"Ctrl+"), shift = modifier(L"Shift+"), alt = modifier(L"Alt+");
    const std::pair<const wchar_t*, WPARAM> names[] = {{L"Left", VK_LEFT}, {L"Right", VK_RIGHT}, {L"Up", VK_UP}, {L"Down", VK_DOWN}, {L"Space", VK_SPACE},
                                                       {L"[", VK_OEM_4}, {L"]", VK_OEM_6}, {L",", VK_OEM_COMMA}, {L".", VK_OEM_PERIOD}};
    for (const auto& [name, vk] : names) if (text == name) return commandForKey(vk, ctrl, shift, alt);
    return text.size() == 1 ? commandForKey(text[0], ctrl, shift, alt) : std::nullopt;
}

}  // namespace

TEST(menus_show_the_state) {
    Stage s;
    for (const Cmd cmd : {Cmd::Stop, Cmd::SkipForward10, Cmd::RotateRight, Cmd::AddSubtitle, Cmd::PlayPause, Cmd::Next}) CHECK(!itemOf(s.app, cmd).enabled);
    REQUIRE(s.play({"subtitles/many tracks.mkv"}));
    CHECK_EQ(itemOf(s.app, Cmd::PlayPause).text, std::wstring(L"Pause"));
    CHECK(itemOf(s.app, Cmd::RepeatOff).checked);
    s.app.setRepeat(RepeatMode::One);
    s.app.selectTrack(TrackType::Subtitle, 2);
    s.app.togglePlay();
    s.app.toggleMute();
    Host host;
    runCommand(Cmd::MirrorH, s.app, host);
    runCommand(Cmd::Aspect4x3, s.app, host);
    s.run(300);
    CHECK_EQ(itemOf(s.app, Cmd::PlayPause).text, std::wstring(L"Play"));
    for (const Cmd cmd : {Cmd::RepeatOne, Cmd::Mute, Cmd::MirrorH, Cmd::Aspect4x3}) CHECK(itemOf(s.app, cmd).checked);
    for (const Cmd cmd : {Cmd::RepeatOff, Cmd::MirrorV, Cmd::AspectDefault}) CHECK(!itemOf(s.app, cmd).checked);
    CHECK(itemOf(s.app, Cmd::SubtitleTrackFirst, 2).checked);
    CHECK(!itemOf(s.app, Cmd::SubtitleTrackFirst, 1).checked);
    CHECK(!itemOf(s.app, Cmd::SubtitleTrackFirst).checked);
    for (const Cmd cmd : {Cmd::Stop, Cmd::SkipForward10, Cmd::RotateRight, Cmd::AddSubtitle}) CHECK(itemOf(s.app, cmd).enabled);
    runCommand(Cmd::SubtitleTrackFirst, s.app, host);           // off
    s.run(200);
    CHECK(itemOf(s.app, Cmd::SubtitleTrackFirst).checked);
    runCommand(Cmd::SubtitleLarger, s.app, host);
    CHECK_NEAR(s.app.effects().subtitleScale, 1.1, 1e-9);
    CHECK(host.called.empty());
}

// The same items in all menus: those of the buttons are parts of the menu bar.
TEST(the_buttons_open_parts_of_the_same_menus) {
    Stage s;
    const auto line = [](const ui::MenuItem& item) { return item.text + L"\t" + item.shortcut + (item.enabled ? L"" : L" grey") + (item.checked ? L" ticked" : L"") + (item.separator ? L"---" : L""); };
    const auto lines = [&line](const std::vector<ui::MenuItem>& items) {
        std::wstring all;
        for (const ui::MenuItem& item : items) all += line(item) + L"\n";
        return all;
    };
    CHECK_EQ(lines(subtitleMenu(s.app)), std::wstring(L"Off\t grey ticked\n\t---\nAdd subtitle file\u2026\tCtrl+U grey\n"));
    CHECK_EQ(lines(effectsMenu()), std::wstring(L"Video effects\u2026\tCtrl+E\nAudio effects\u2026\tCtrl+Shift+E\n"));
    REQUIRE(s.play({"subtitles/many tracks.mkv"}));
    s.app.selectTrack(TrackType::Subtitle, 2);
    s.run(200);

    const std::vector<MenuGroup> bar = buildMenus(s.app, true, false);
    const std::vector<ui::MenuItem> whole = wholeMenu(s.app, true, false);
    REQUIRE(whole.size() == 7 && bar.size() == 7);
    for (size_t i = 0; i < bar.size(); ++i) {
        CHECK_EQ(whole[i].text, bar[i].title);
        CHECK(whole[i].enabled && !whole[i].id);
        CHECK_EQ(lines(whole[i].children), lines(bar[i].items));
    }
    const std::vector<ui::MenuItem> menu = subtitleMenu(s.app);
    const auto tracks = std::ranges::find(bar[4].items, std::wstring(L"Subtitle track"), &ui::MenuItem::text);
    REQUIRE(tracks != bar[4].items.end() && tracks->children.size() >= 3 && menu.size() == tracks->children.size() + 2);
    CHECK_EQ(lines({menu.begin(), menu.end() - 2}), lines(tracks->children));
    CHECK(menu[2].checked);
    CHECK_EQ(line(menu.back()), line(bar[4].items.front()));
    for (const std::vector<ui::MenuItem>& items : {menu, effectsMenu()})
        for (const ui::MenuItem& item : items) if (item.id) CHECK_EQ(line(item), line(itemOf(s.app, static_cast<Cmd>(item.id))));
}

TEST(commands_that_belong_to_the_window_go_there) {
    Stage s;
    Host host;
    const bool automatic = s.app.settings().autoUpdate;
    CHECK_EQ(itemOf(s.app, Cmd::AutoUpdate).checked, automatic);
    runCommand(Cmd::AutoUpdate, s.app, host);
    CHECK_EQ(itemOf(s.app, Cmd::AutoUpdate).checked, !automatic);
    runCommand(Cmd::AutoUpdate, s.app, host);
    runCommand(Cmd::InstallUpdate, s.app, host);                // there is none
    runCommand(Cmd::AddSubtitle, s.app, host);                  // without a video there is no dialog
    CHECK(host.called.empty());

    for (const Cmd cmd : {Cmd::FullscreenToggle, Cmd::LibraryToggle, Cmd::Search, Cmd::Escape, Cmd::VideoEffects, Cmd::AudioEffects, Cmd::About, Cmd::Exit})
        runCommand(cmd, s.app, host);
    CHECK_EQ(host.called, std::string("full library search escape video audio about quit "));
}

TEST(only_one_file_dialog_at_a_time) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    {
        Stage s;
        static struct : Host {
            App* app = nullptr;
            HWND owner = nullptr;
            int ticks = 0;
            bool second = false;
            HWND dialogOwner() override { return owner; }
        } host;
        host.app = &s.app;
        host.owner = s.window;
        SetTimer(s.window, 1, 100, [](HWND, UINT, UINT_PTR, DWORD) {    // runs inside the dialogs
            const HWND dialog = GetWindow(host.owner, GW_ENABLEDPOPUP);
            if (!dialog || dialog == host.owner) return;                // not there yet
            if (++host.ticks == 1) {
                runCommand(Cmd::OpenFiles, *host.app, host);
                host.second = host.ticks > 1;                           // time went by: there was one
            }
            PostMessageW(GetWindow(host.owner, GW_ENABLEDPOPUP), WM_COMMAND, IDCANCEL, 0);
        });
        runCommand(Cmd::OpenFolder, s.app, host);
        KillTimer(s.window, 1);
        CHECK(host.ticks > 0);
        CHECK(!host.second);
        CHECK(s.app.stopped());
        CHECK(s.app.notice().empty());
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

TEST(a_failed_check_for_updates_is_answered) {
    Stage s;
    Host host;
    s.mark();
    runCommand(Cmd::CheckForUpdates, s.app, host);              // nobody is there on this PC
    CHECK(s.wait([&] { return (s.all & kNotice) != 0; }));
    std::printf("  it says: %s\n", toUtf8(s.app.notice()).c_str());
    CHECK(!s.app.notice().empty());
}

TEST(shortcuts_in_the_menus_are_the_real_ones) {
    Stage s;
    std::set<int> ids;
    for (const ui::MenuItem& item : allItems(s.app)) {
        if (item.id) CHECK(ids.insert(item.id).second);         // every command once
        if (item.shortcut.empty() || item.shortcut == L"Alt+F4") continue;
        const std::optional<Cmd> cmd = commandForText(item.shortcut);
        CHECK(cmd && static_cast<int>(*cmd) == item.id);
    }
    CHECK(commandForKey(VK_F11, false, false, false) == Cmd::FullscreenToggle);
    CHECK(commandForKey(VK_RETURN, false, false, true) == Cmd::FullscreenToggle);
    CHECK(commandForKey(VK_MEDIA_NEXT_TRACK, false, false, false) == Cmd::Next);
    CHECK(!commandForKey('Q', false, false, false));
    CHECK(!commandForKey('S', true, false, false));
}
