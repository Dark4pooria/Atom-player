#include "core/seek.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace atom {

void SeekController::reset() { *this = SeekController{}; }
void SeekController::previewAlways() { previewAlways_ = true; }

void SeekController::setPosition(double seconds, double lag) {
    if (target_ || (landed_ && seconds <= position_ + kRounding && seconds >= position_ - lag)) return;
    position_ = seconds;
    landed_ = false;
}

bool SeekController::pending() const { return target_.has_value(); }
double SeekController::displayPosition() const { return target_.value_or(position_); }

SeekController::Landing SeekController::clampTo(SeekRange range, double seconds) {
    const double last = range.end < 0 ? std::numeric_limits<double>::infinity()
                                      : std::max(range.start, range.end - kEndMargin);
    if (seconds < range.start) return {range.start, true, false};
    if (seconds > last) return {last, false, true};
    return {seconds, false, false};
}

SeekController::Result SeekController::skip(double deltaSeconds, SeekRange range, double nowMs) {
    expireInFlight(nowMs);
    const bool burst = nowMs - lastTapMs_ < kBurstGapMs;
    lastTapMs_ = nowMs;
    dragging_ = false;

    const Landing to = clampTo(range, displayPosition() + deltaSeconds);
    const bool cut = to.hitStart || to.hitEnd;
    // Holding the key at an edge must not restart the seek each time playback has moved on a little.
    const bool heldAtEdge = burst && cut && edge_ == to.seconds;
    edge_ = cut ? std::optional(to.seconds) : std::nullopt;

    const bool alreadyThere = target_ ? *target_ == to.seconds
                                      : cut && (heldAtEdge || std::abs(position_ - to.seconds) <= (to.hitEnd ? kEndTolerance : 0));
    if (!alreadyThere) aim(to.seconds, burst ? std::optional(nowMs + kSettleMs) : std::nullopt);
    return {next(nowMs), to.hitStart, to.hitEnd};
}

SeekController::Result SeekController::seekTo(double seconds, bool dragging, SeekRange range, double nowMs) {
    expireInFlight(nowMs);
    const bool dragEnds = dragging_ && !dragging;
    dragging_ = dragging;
    edge_.reset();

    const Landing to = clampTo(range, seconds);
    if (dragging) {
        if (displayPosition() != to.seconds) aim(to.seconds, nowMs + kSettleMs);
    } else {
        if (target_ != to.seconds) aim(to.seconds, std::nullopt);
        settleAtMs_.reset();
        if (dragEnds) previewed_ = true;   // the drag already showed the neighbourhood
    }
    return {next(nowMs), to.hitStart, to.hitEnd};
}

std::optional<SeekCommand> SeekController::onPlaybackRestart(double nowMs) {
    if (!inFlight_) return std::nullopt;
    finishInFlight(nowMs);
    return next(nowMs);
}

std::optional<SeekCommand> SeekController::onTimer(double nowMs) {
    expireInFlight(nowMs);
    return next(nowMs);
}

std::optional<double> SeekController::nextDeadline() const {
    if (inFlight_) return sentAtMs_ + kRestartTimeoutMs;
    return target_ ? settleAtMs_ : std::nullopt;
}

void SeekController::aim(double seconds, std::optional<double> settleAtMs) {
    target_ = seconds;
    settleAtMs_ = settleAtMs;
    previewed_ = false;
}

void SeekController::expireInFlight(double nowMs) {
    if (inFlight_ && nowMs >= sentAtMs_ + kRestartTimeoutMs) finishInFlight(nowMs);
}

void SeekController::finishInFlight(double nowMs) {
    const SeekCommand done = *inFlight_;
    inFlight_.reset();
    if (done.exact) {
        const double cost = std::min(nowMs - sentAtMs_, kRestartTimeoutMs);
        exactCostMs_ = std::max(cost, 0.7 * exactCostMs_ + 0.3 * cost);
    }
    if (done.target != *target_) return;   // newer taps moved the target on
    if (done.exact) {
        position_ = done.target;
        landed_ = true;
        target_.reset();
        settleAtMs_.reset();
    } else {
        previewed_ = true;
    }
}

std::optional<SeekCommand> SeekController::next(double nowMs) {
    if (!target_) return std::nullopt;
    // The engine drops a running exact seek for a preview, so a tap need not wait for the picture of the one before.
    const bool overtakes = inFlight_ && inFlight_->exact && inFlight_->target != *target_ && !previewed_;
    if (inFlight_ && !overtakes) return std::nullopt;
    const bool quiet = !settleAtMs_ || nowMs >= *settleAtMs_;
    if (previewed_ && !quiet) return std::nullopt;
    if (overtakes) exactCostMs_ = std::max(exactCostMs_, nowMs - sentAtMs_);
    const bool exact = !overtakes && quiet && (previewed_ || !slow());
    inFlight_ = SeekCommand{*target_, exact};
    sentAtMs_ = nowMs;
    return inFlight_;
}

}  // namespace atom
