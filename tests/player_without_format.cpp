// Part of player_tests: an engine that never names the kind of a file. No real file makes it do that, so the property is
// taken out of its answers. That needs the inside of the player: this file brings its source along, and the linker takes it
// for all of player_tests instead of the one in the library.
#include "engine/player.cpp"

#include "check.h"
#include "player_stage.h"

using stage::Stage;

namespace {

decltype(&mpv_wait_event) waitForReal = nullptr;
int leftOut = 0;

mpv_event* waitWithoutFormat(mpv_handle* mpv, double seconds) {
    static mpv_event event;
    static mpv_event_property nothing;
    event = *waitForReal(mpv, seconds);
    const bool property = event.event_id == MPV_EVENT_PROPERTY_CHANGE || (event.event_id == MPV_EVENT_GET_PROPERTY_REPLY && event.error >= 0);
    if (property && std::string_view(static_cast<const mpv_event_property*>(event.data)->name) == "file-format") {
        nothing = {"file-format", MPV_FORMAT_NONE, nullptr};
        event.data = &nothing;
        ++leftOut;
    }
    return &event;
}

template <auto Member> struct Inside {                          // private members may be named here only
    friend void leaveOutTheFormat(atom::Player& player) { waitForReal = std::exchange((player.*Member)->engine->api.wait_event, &waitWithoutFormat); }
};
void leaveOutTheFormat(atom::Player&);
template struct Inside<&atom::Player::impl_>;

}  // namespace

TEST(a_jump_arrives_even_if_the_kind_of_file_stays_unknown) {
    const std::wstring path = stage::clip(L"twenty seconds.mp4", L"-f lavfi -i testsrc=s=320x180:r=25:d=20 -c:v libx264 -preset veryfast -pix_fmt yuv420p");
    Stage s;
    REQUIRE(s.waitFor(atom::PlayerEvent::Ready));
    leaveOutTheFormat(s.player());
    s.player().load(path);
    s.player().seek(10, true);                                  // while it opens
    REQUIRE(s.wait([&] { return s.state().position >= 9.9; }, 5000));
    CHECK(leftOut > 0);
    s.player().setPaused(true);
    REQUIRE(s.seek(5));                                         // and later ones
    s.run(200);
    CHECK_NEAR(s.state().position, 5, 0.04);
}
