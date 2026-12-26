// Turns key taps and timeline drags into engine seeks. Pure logic: the caller passes the clock in.
// The user's most important feature (exact 10 s skips that add up) lives here.
#pragma once
#include <optional>

namespace atom {

struct SeekCommand {
    double target = 0;      // seconds
    bool exact = true;      // false = nearest keyframe (fast preview)
};

struct SeekRange {          // where a seek may land
    double start = 0;
    double end = -1;        // < 0 = unknown length: no upper clamp
};

class SeekController {
public:
    static constexpr double kBurstGapMs = 220;      // taps closer than this are one burst: preview, then settle
    static constexpr double kSettleMs = 160;        // quiet time after a burst before the exact seek
    static constexpr double kSlowExactMs = 300;     // exact seeks slower than this get a keyframe preview first
                                                    // ... and so does a tap that comes while an exact one is still running
    static constexpr double kEndMargin = 0.04;      // "end" lands this far before the range end

    void reset();                                   // new file or stop
    void previewAlways();                           // for this file: an exact seek may take long, whatever the last ones took

    // Latest engine position. Ignored for display while a seek is pending.
    // lag: so many seconds the report may be behind. Where an exact seek went then stays the position, or the error would add up.
    void setPosition(double seconds, double lag = 0);

    struct Result {
        std::optional<SeekCommand> command;         // send this now
        bool hitStart = false;
        bool hitEnd = false;                        // target was cut at range.end
    };
    // Adds delta to the pending target (or to the position when nothing is pending), clamps, and decides how to seek.
    Result skip(double deltaSeconds, SeekRange range, double nowMs);
    // Timeline. dragging = fast previews; the final call passes dragging=false and is exact.
    Result seekTo(double seconds, bool dragging, SeekRange range, double nowMs);

    // The engine shows a frame for the last command sent, not for one that it has overtaken.
    std::optional<SeekCommand> onPlaybackRestart(double nowMs);
    // Call when nextDeadline() has passed.
    std::optional<SeekCommand> onTimer(double nowMs);
    std::optional<double> nextDeadline() const;     // absolute ms on the caller's clock

    bool pending() const;                           // a target exists that is not exactly reached yet
    double displayPosition() const;                 // pending target, else the engine position

private:
    static constexpr double kRestartTimeoutMs = 3000;   // a missing restart must not block for ever
    static constexpr double kEndTolerance = 0.1;        // seconds: this close to the end a skip towards it does nothing
    static constexpr double kRounding = 1e-6;           // the engine gets targets with six decimals, so a report may be this far ahead

    struct Landing { double seconds = 0; bool hitStart = false, hitEnd = false; };
    static Landing clampTo(SeekRange range, double seconds);
    bool slow() const { return previewAlways_ || exactCostMs_ > kSlowExactMs; }
    void aim(double seconds, std::optional<double> settleAtMs);
    void expireInFlight(double nowMs);
    void finishInFlight(double nowMs);
    std::optional<SeekCommand> next(double nowMs);      // sends the next command if one is due

    double position_ = 0;
    bool landed_ = false;                               // position_ is where the last exact seek went, not a report
    std::optional<double> target_;
    std::optional<SeekCommand> inFlight_;               // only while target_ is set
    double sentAtMs_ = 0;
    double lastTapMs_ = -1e12;
    std::optional<double> settleAtMs_;                  // no exact seek before this time
    std::optional<double> edge_;                        // where the last skip was cut
    double exactCostMs_ = 0;                            // cost of exact seeks in this file: rises at once, falls slowly
    bool previewAlways_ = false;
    bool previewed_ = false;                            // the picture on screen is already near target_
    bool dragging_ = false;
};

}  // namespace atom
