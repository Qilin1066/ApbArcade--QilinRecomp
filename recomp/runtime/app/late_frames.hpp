// Pictures left out so that the game keeps the board's speed.
//
// Showing a picture can take longer than a frame of the game's 60.1 a second: a display of 50 or 30 Hz whose driver
// offers only a queue that waits for it (AMD's and Intel's on Windows, macOS), a slow graphics chip. The game then
// waited for every picture and ran as slowly as they were shown, and its sound, made as the game runs, had a gap every
// few frames. A frame that comes a whole frame late isn't shown, and the game has caught up.
//
// Where the game's own work is what takes too long (a slow processor), leaving pictures out gains nothing: the game
// stayed as slow and one picture in five was left of it. Two runs of them in a row that caught up nothing, and every
// picture is shown for a while.
#pragma once

#include <cstdint>

namespace qilin::app {

class LateFrames {
public:
    static constexpr int most = 4;        // in a row: something is shown even where nothing helps
    static constexpr int show_all = 600;  // pictures shown (ten seconds) before it is tried again
    static constexpr int most_late = 5;   // frames: later than this (a stall) the game's clock starts again instead
    // Before a frame's picture: how long after its time it comes (negative: before it), and a frame's length.
    // True: leave it out.
    bool leave_out(std::int64_t late_ns, std::int64_t frame_ns) {
        if (in_a_row_ >= most) {
            if (late_ns < late_from_) in_vain_ = 0;
            else if (++in_vain_ >= 2) shown_all_ = show_all;   // (then one more run in vain is enough)
        }
        if (shown_all_ > 0) {
            --shown_all_;
            in_a_row_ = 0;
            return false;
        }
        if (late_ns < frame_ns || late_ns > most_late * frame_ns || in_a_row_ >= most) {
            if (in_a_row_ && late_ns < frame_ns) in_vain_ = 0;   // (caught up)
            in_a_row_ = 0;
            return false;
        }
        if (in_a_row_ == 0) late_from_ = late_ns;
        ++in_a_row_;
        ++left_out_;
        return true;
    }
    [[nodiscard]] std::uint64_t left_out() const { return left_out_; }

private:
    int in_a_row_ = 0, in_vain_ = 0, shown_all_ = 0;
    std::int64_t late_from_ = 0;   // how late the first of these was
    std::uint64_t left_out_ = 0;
};

}  // namespace qilin::app
