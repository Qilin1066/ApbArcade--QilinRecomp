#pragma once
// Whether the computer slept: a clock that goes on through its sleep against
// one that stands still in it. The same everywhere, with nothing to register
// for and no thread; asked once a frame.

#include <cstdint>

namespace qilin::app {

// The two clocks' difference, in milliseconds: how long the computer has slept since it started
// (plus a constant). 0 where there is no such pair.
[[nodiscard]] std::int64_t asleep_ms();

// The screens went dark since last asked (Windows; false elsewhere). A laptop with "modern standby"
// turns its screen off and goes on running programs for a while before it sleeps, if it does at
// all: the game played on, unseen. Told by the system on a thread of its own, from
// watch_screen_dark on. (After GBTGhoulies--QilinRecomp's.)
void watch_screen_dark();
[[nodiscard]] bool screen_went_dark();

class SleepWatch {
public:
    static constexpr std::int64_t least_ms = 2000;   // (the clocks tick apart by some milliseconds)
    // True once after each sleep. `asleep`: asleep_ms().
    bool slept(std::int64_t asleep) {
        const bool more = known_ && asleep - last_ >= least_ms;
        if (!known_ || more) last_ = asleep;
        known_ = true;
        return more;
    }

private:
    bool known_ = false;
    std::int64_t last_ = 0;
};

}  // namespace qilin::app
