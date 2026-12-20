// A-B repeat points. Pure logic.
#pragma once
#include <optional>

namespace atom {

class AbLoop {
public:
    static constexpr double kMinLength = 0.25;   // seconds
    enum class Stage { Off, ASet, Active };

    Stage stage() const;
    // Button / key B. Off: sets A. ASet: sets B (swaps if the position is before A;
    // refuses and returns false if closer than kMinLength). Active: clears.
    bool press(double position);
    void clear();
    // Marker drags. Clamped so that 0 <= A, A + kMinLength <= B <= duration (duration < 0 = unknown).
    void dragA(double seconds, double duration);
    void dragB(double seconds, double duration);

    std::optional<double> a() const { return a_; }
    std::optional<double> b() const { return b_; }
    bool active() const { return a_ && b_; }

private:
    std::optional<double> a_, b_;
};

}  // namespace atom
