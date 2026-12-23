#pragma once
// The cabinet's controls from whatever the player has: the pure arithmetic,
// with no SDL in it, so it can be tested.
//
// APB's wheel is a free-spinning optical encoder read by the LETA chip as a
// count that wraps (MAME's IPT_DIAL): the game sees how far the wheel turned,
// never where it is. The PC wheel for it is a direct-drive base that turns
// freely, with no stop, as the cabinet's does. It reports either a wrapping
// axis, whose reading rolls from one end to the other as the wheel keeps
// turning, or (the MOZA SDK) its physical angle. The dial is driven by how far
// that moves each frame, scaled to counts per turn of the wheel. Wheels that
// stop at a lock (belt or gear driven, a Logitech G920 and the like) aren't
// supported: nothing they report can keep the cabinet's wheel turning.
// Sticks and keys turn the dial at a rate.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace qilin::controls {

inline int dial_counts(double& carry) {
    if (!std::isfinite(carry)) { carry = 0; return 0; }
    const double whole = std::trunc(carry + std::copysign(1e-9, carry));
    carry -= whole;
    return static_cast<int>(std::clamp(whole, static_cast<double>(std::numeric_limits<int>::min()),
                                       static_cast<double>(std::numeric_limits<int>::max())));
}

// A frame's dial counts as the LETA counter can carry them. The game takes
// the turn from the 8-bit counter's change since the last frame, read as
// signed: a move of more than 127 counts in one frame (a mouse flicked fast,
// a spinner or a MOZA base spun hard) wrapped and steered the other way.
// Held at 127 either way instead: the fastest turn the counter can show.
constexpr int max_dial_step = 127;
inline int dial_step(std::int64_t counts) {
    return static_cast<int>(std::clamp<std::int64_t>(counts, -max_dial_step, max_dial_step));
}

struct WheelSettings {
    double rotation = 360;          // degrees the wheel turns in one full cycle of its wrapping axis (-1 to 1)
    double counts_per_turn = 160;   // dial counts for one full turn of the wheel
    bool invert = false;
};

// Tracks signed travel along a wrapping axis, through its seam: a move of more
// than half the axis is the shorter way round, across the seam. Sampling each
// input event avoids losing whole turns between game frames.
class AxisTravel {
public:
    void reset() { last_.reset(); travel_ = 0; }
    double observe(double axis) {
        if (!std::isfinite(axis)) return 0;
        axis = std::clamp(axis, -1.0, 1.0);
        double delta = last_ ? axis - *last_ : 0;
        if (delta > 1) delta -= 2;
        else if (delta < -1) delta += 2;
        last_ = axis;
        travel_ += delta;
        return delta;
    }
    [[nodiscard]] double travel() const { return travel_; }
private:
    std::optional<double> last_;
    double travel_ = 0;
};

// One wheel axis to dial counts, a frame at a time.
class Wheel {
public:
    explicit Wheel(const WheelSettings& settings = {}) { configure(settings); }
    void configure(const WheelSettings& settings) {
        s_ = settings;
        if (!std::isfinite(s_.rotation) || s_.rotation <= 0) s_.rotation = WheelSettings{}.rotation;
        if (!std::isfinite(s_.counts_per_turn) || s_.counts_per_turn <= 0) s_.counts_per_turn = WheelSettings{}.counts_per_turn;
        reset();
    }
    void reset() { motion_.reset(); last_degrees_.reset(); carry_ = 0; }

    // Called for each SDL axis event, not just the last position each frame.
    void observe(double axis) {
        const double delta = motion_.observe(s_.invert ? -axis : axis);
        carry_ += delta * 0.5 * s_.rotation / 360.0 * s_.counts_per_turn;
    }

    // 'axis' is the wrapping axis's reading this frame, -1 to 1.
    // Returns the counts to add to the dial this frame (positive: right).
    int update(double axis) {
        observe(axis);
        return take(0);
    }

    // A physical angle in degrees (MOZA SDK), independent of a clipped SDL
    // axis: it has no range to wrap in.
    int update_degrees(double degrees) {
        if (!std::isfinite(degrees)) { reset(); return 0; }
        degrees = s_.invert ? -degrees : degrees;
        const double delta = last_degrees_ ? degrees - *last_degrees_ : 0;
        last_degrees_ = degrees;
        // Recentring/reconnecting a driver can reset its turn counter.
        // Ten turns in one game frame is beyond a physical player's input;
        // rebase that discontinuity rather than injecting it into the game.
        if (!std::isfinite(delta) || std::abs(delta) > 3600) { carry_ = 0; return 0; }
        return take(delta / 360.0 * s_.counts_per_turn);
    }

private:
    int take(double counts) {
        carry_ += counts;
        return dial_counts(carry_);
    }
    WheelSettings s_;
    AxisTravel motion_;
    std::optional<double> last_degrees_;
    double carry_ = 0;   // fractions of a count, kept so slow turns aren't lost
};

// A stick or keys: a rate, counts a frame at full deflection. Past the
// dead zone, a stick's deflection is raised to the power 'curve' (1:
// straight; 2, the default: a quarter of the speed at half way), so small
// pushes make fine corrections and a full push still turns fast. Keys,
// which are only ever on or off, ask for a fraction of the speed directly.
class Rate {
public:
    void reset() { carry_ = 0; }
    double deadzone = 0.15;
    double counts_at_full = 3;
    double curve = 2;
    // A stick's deflection, -1..1.
    int update(double x) {
        if (!std::isfinite(x)) return 0;
        x = std::clamp(x, -1.0, 1.0);
        const double a = std::abs(x);
        const double zone = std::isfinite(deadzone) ? std::clamp(deadzone, 0.0, 1.0) : 0.15;
        const double exponent = std::isfinite(curve) && curve > 0 ? curve : 2;
        return add(a > zone ? std::copysign(std::pow((a - zone) / (1 - zone), exponent), x) : 0.0);
    }
    // A fraction of the full speed, -1..1, as it is (keys).
    int update_linear(double fraction) {
        return std::isfinite(fraction) ? add(std::clamp(fraction, -1.0, 1.0)) : 0;
    }

private:
    int add(double fraction) {
        if (!std::isfinite(counts_at_full) || counts_at_full < 0) return 0;
        carry_ += fraction * counts_at_full;
        // A whole count less a rounding error (0.6 x 3 is 1.7999...) counts as whole.
        return dial_counts(carry_);
    }

private:
    double carry_ = 0;
};

// A pedal axis, calibrated by the two readings it gives released and
// floored (pedals differ: some rest at -1, some at 0 or 1, some reversed).
struct PedalSettings {
    double released = -1;
    double floored = 1;
    double deadzone = 0.04;   // of the travel, at each end
};

// How far down the pedal is, 0 to 1.
inline double pedal_travel(double axis, const PedalSettings& p) {
    if (!std::isfinite(axis) || !std::isfinite(p.released) || !std::isfinite(p.floored)) return 0;
    const double released = std::clamp(p.released, -1.0, 1.0), floored = std::clamp(p.floored, -1.0, 1.0);
    if (floored == released) return 0;
    const double zone = std::isfinite(p.deadzone) ? std::clamp(p.deadzone, 0.0, 0.5) : PedalSettings{}.deadzone;
    const double t = std::clamp((std::clamp(axis, -1.0, 1.0) - released) / (floored - released), 0.0, 1.0);
    if (t <= zone) return 0;
    if (t >= 1 - zone) return 1;
    return (t - zone) / (1 - 2 * zone);
}

// APB's gas pedal on ADC1: 0x3F released, 0 floored (MAME's PORT_INVERT).
inline std::uint8_t pedal_adc(double travel) {
    if (!std::isfinite(travel)) return 0x3f;
    return static_cast<std::uint8_t>(0x3f - std::lround(std::clamp(travel, 0.0, 1.0) * 0x3f));
}

} // namespace qilin::controls
