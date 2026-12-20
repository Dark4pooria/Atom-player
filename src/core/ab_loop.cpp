#include "core/ab_loop.h"

#include <algorithm>
#include <limits>

namespace atom {

namespace {
double lengthOrInfinity(double duration) { return duration < 0 ? std::numeric_limits<double>::infinity() : duration; }
}  // namespace

AbLoop::Stage AbLoop::stage() const {
    if (!a_) return Stage::Off;
    return b_ ? Stage::Active : Stage::ASet;
}

bool AbLoop::press(double position) {
    position = std::max(position, 0.0);
    switch (stage()) {
        case Stage::Off:
            a_ = position;
            return true;
        case Stage::ASet: {
            const auto [first, last] = std::minmax({*a_, position});
            if (last - first < kMinLength) return false;
            a_ = first;
            b_ = last;
            return true;
        }
        case Stage::Active:
            clear();
            return true;
    }
    return false;
}

void AbLoop::clear() {
    a_.reset();
    b_.reset();
}

void AbLoop::dragA(double seconds, double duration) {
    if (!a_) return;
    const double latest = std::max(0.0, b_.value_or(lengthOrInfinity(duration)) - kMinLength);
    a_ = std::clamp(seconds, 0.0, latest);
}

void AbLoop::dragB(double seconds, double duration) {
    if (!b_) return;
    b_ = std::max(*a_ + kMinLength, std::min(seconds, lengthOrInfinity(duration)));
}

}  // namespace atom
