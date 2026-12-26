// Pausing, skipping, speed and the A-B section. The arrow keys end up in App::skip().
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "app/app_impl.h"
#include "core/format.h"
#include "core/log.h"

namespace atom {
namespace {

constexpr double kEndZone = 0.25;               // seconds: less than this is not playing up to the end
constexpr double kLastFrame = 0.1;
constexpr double kSilentBuffer = 0.25;          // seconds of sound: the engine's has 0.2
constexpr double kRestartAfter = 3;             // "previous" first goes to the start of the file
constexpr double kMinSpeed = 0.25, kMaxSpeed = 4, kSpeedStep = 0.1;
constexpr wchar_t kNoJumps[] = L"This file cannot be skipped in";
constexpr int kNoJumpsMs = 3000;

}  // namespace

// ---- moving ------------------------------------------------------------------------------------------------------

SeekRange App::Impl::range() const {
    if (loop.active()) return {*loop.a(), *loop.b()};
    const PlayerState& s = state();
    return {0, s.duration < 0 ? -1 : std::max(s.duration, s.position)};
}

void App::Impl::send(const std::optional<SeekCommand>& command) {
    if (!command) return;
    log::write("seek", std::format("target={} exact={}", seconds(command->target), command->exact ? 1 : 0));
    player->seek(command->target, command->exact);
}

// Without a sound device, and without a picture to go by, the engine is behind by what its buffer holds once it has jumped in pause.
double App::Impl::lag() const { return paused && !state().hasVideo ? kSilentBuffer * speed : 0; }

// A bare stream of pictures has no times, so the engine cannot jump in it. Saying "+10 s" there would be a lie.
bool App::Impl::refusesJumps() {
    if (state().seekable) return false;
    if (!std::exchange(saidUnskippable, true)) {
        log::write("cannot-skip");
        say(Message::Kind::Warning, kNoJumps, kNoJumpsMs);
    }
    return true;
}

void App::Impl::moveTo(double to, bool dragging) {
    if (refusesJumps()) return;
    send(seeker.seekTo(to, dragging, range(), log::nowMs()).command);
    lastJump = seeker.displayPosition();
    notify(kPosition);
}

void App::skip(double delta) { impl_->skip(delta); }

void App::Impl::skip(double delta) {
    if (stopped()) return;
    if (file != File::Open) {                   // its length is not known yet
        earlySkip = std::max(0.0, earlySkip + delta);
        return notify(kPosition);
    }
    if (refusesJumps()) return;
    const double now = log::nowMs();
    const SeekRange limits = range();
    const SeekController::Result result = seeker.skip(delta, limits, now);
    const double target = result.hitStart ? limits.start : seeker.displayPosition();       // it may be a frame away and stay there
    lastJump = target;
    const std::string_view hit = result.hitStart ? " hit=start" : result.hitEnd ? " hit=end" : "";
    log::write("skip", std::format("delta={:g} target={}{}", delta, seconds(target), hit));
    send(result.command);

    if (now - burst.atMs > kSayMs || burst.sum * delta < 0) burst.sum = 0;
    burst = {burst.sum + delta, now};
    using Kind = Message::Kind;
    const Kind kind = result.hitStart ? Kind::Start : result.hitEnd ? Kind::End : burst.sum < 0 ? Kind::Back : Kind::Forward;
    std::wstring detail = formatTime(target);
    if (state().duration >= 0) detail += L" / " + formatTime(state().duration);
    setMessage(kind, kind == Kind::Start ? L"Start" : kind == Kind::End ? L"End" : withSign(std::lround(burst.sum)) + L" s", std::move(detail));
    notify(kPosition | kMessage);               // together: the window has a short way for this
}

void App::seekFraction(double fraction, bool dragging) {
    Impl& d = *impl_;
    const double duration = d.state().duration;
    if (d.file == Impl::File::Open && duration > 0) d.moveTo(std::clamp(fraction, 0.0, 1.0) * duration, dragging);
}

bool App::Impl::jumpedToEnd() const { return lastJump && state().position <= *lastJump + kEndZone; }

void App::Impl::forgetRepeatedJump() {
    if (lastJump && !seeker.pending() && state().position + kEndZone < *lastJump) lastJump.reset();
}

bool App::Impl::atLastFrame() const {
    if (file != File::Open || loop.active()) return false;
    const double duration = state().duration;
    const bool there = duration > 0 && seeker.displayPosition() >= duration - kLastFrame;
    return seeker.pending() ? there : state().atEnd || (paused && there);
}

// ---- playing -----------------------------------------------------------------------------------------------------

void App::togglePlay() {
    Impl& d = *impl_;
    if (d.stopped()) return d.startPlaylist();
    if (d.file == Impl::File::None) return;     // what was chosen is still being looked up
    if (d.atLastFrame()) return d.playOrStop(d.playlist.nextAfterEnd());
    d.paused = !d.paused;
    d.player->setPaused(d.paused);
}

void App::previous() {
    Impl& d = *impl_;
    const std::optional<size_t> before = d.playlist.previousForUser();
    if (d.file == Impl::File::Open && (!before || (d.state().seekable && d.seeker.displayPosition() > kRestartAfter))) d.moveTo(0);
    else if (before) d.choose(*before);
}

void App::frameStep(bool forward) {
    Impl& d = *impl_;
    if (d.file != Impl::File::Open || !d.state().hasVideo) return;
    d.paused = true;                            // the engine does the same, but not for sound
    d.player->frameStep(forward);
}

void App::changeSpeed(int direction) { setSpeed(std::round((impl_->speed + direction * kSpeedStep) * 10) / 10); }

void App::setSpeed(double speed) {
    Impl& d = *impl_;
    if (d.file == Impl::File::None) return;
    d.speed = std::clamp(speed, kMinSpeed, kMaxSpeed);
    d.player->setSpeed(d.speed);
    d.say(Message::Kind::Speed, std::format(L"Speed {:g}\u00D7", d.speed));
}

// ---- A-B section -------------------------------------------------------------------------------------------------

void App::pressAb() {
    Impl& d = *impl_;
    if (d.file != Impl::File::Open) return;
    if (!d.state().seekable) return d.say(Message::Kind::Warning, kNoJumps, kNoJumpsMs);        // at B it would have to jump
    if (!d.loop.press(d.seeker.displayPosition())) return d.say(Message::Kind::Loop, L"A-B repeat: this section is too short");
    d.applyLoop();
    const std::wstring a = formatTime(d.loop.a().value_or(0));
    d.say(Message::Kind::Loop, d.loop.active() ? L"A-B repeat: " + a + L" \u2013 " + formatTime(*d.loop.b()) : d.loop.a() ? L"A-B repeat from " + a : L"A-B repeat: off");
    if (d.loop.active()) d.enterLoop(false);
}

void App::clearAb() {
    Impl& d = *impl_;
    if (d.loop.stage() == AbLoop::Stage::Off) return;
    d.loop.clear();
    d.applyLoop();
    d.say(Message::Kind::Loop, L"A-B repeat: off");
}

void App::dragMarker(bool isA, double fraction) {
    Impl& d = *impl_;
    const double duration = d.state().duration, at = std::clamp(fraction, 0.0, 1.0) * duration;
    if (d.file != Impl::File::Open || duration <= 0 || d.loop.stage() == AbLoop::Stage::Off) return;
    isA ? d.loop.dragA(at, duration) : d.loop.dragB(at, duration);
    d.applyLoop();
    if (d.loop.active()) d.enterLoop(true);
}

void App::Impl::applyLoop() {
    const bool active = loop.active();          // the engine would already take A alone for a loop up to the end
    if (!active) forgetRepeatedJump();
    player->setAbLoop(active ? loop.a() : std::nullopt, active ? loop.b() : std::nullopt);
    if (log::enabled()) {
        std::string fields = active ? "stage=active" : loop.a() ? "stage=a" : "stage=off";
        if (loop.a()) fields += " a=" + seconds(*loop.a());
        if (loop.b()) fields += " b=" + seconds(*loop.b());
        log::write("loop", fields);
    }
    notify(kLoop);
}

// From behind B the engine would play on to the end of the file.
void App::Impl::enterLoop(bool dragging) {
    const double at = seeker.displayPosition();
    if (at < *loop.a() || at > *loop.b() - SeekController::kEndMargin) moveTo(*loop.a(), dragging);
}

}  // namespace atom
