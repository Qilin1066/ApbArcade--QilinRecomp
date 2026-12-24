// How long a window's lost surface is asked for again before the game gives
// up: half a minute of trying. A display driver that restarts, a monitor that
// wakes or an Android app on its way back can take many tries; the time the
// computer slept, or nothing was drawn, isn't trying. No Vulkan here, so the
// tests need no card.
#pragma once

#include <chrono>

namespace qilin::gfx {

class SurfaceTries {
public:
    using Time = std::chrono::steady_clock::time_point;
    static constexpr std::chrono::seconds kGiveUp{30}, kBreak{5};
    static constexpr std::chrono::milliseconds kPause{100};
    // The surface was lost, or couldn't be made. False once half a minute of tries was in vain.
    bool lost(Time now) {
        if (!losing_ || now - last_ > kBreak) since_ = now;
        losing_ = true, last_ = now;
        return now - since_ < kGiveUp;
    }
    // Whether it's time for the next try: ten a second, not one straight after another.
    [[nodiscard]] bool due(Time now) const { return !losing_ || now - last_ >= kPause; }
    void shown() { losing_ = false; }   // a frame reached the window
    [[nodiscard]] bool losing() const { return losing_; }

private:
    bool losing_ = false;
    Time since_{}, last_{};
};

}  // namespace qilin::gfx
