#pragma once
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdint>
#include <atomic>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace qilin::app {
// How much sound to keep queued for the playback device, and how fast to
// play it so the queue stays there; in stereo frames at the board's rate.
// The device takes its sound a period at a time (10 ms with WASAPI, 18 to 37
// ms with CoreAudio, PipeWire, PulseAudio or ALSA), so the queue holds a game
// frame more than a period, and never less than two game frames. Each time the
// device ran dry the level grows by a game frame (four at most), so a machine
// whose frames come late settles where they no longer do; a minute without
// running dry gives one back. The rate is a PI controller on the level: the
// proportional part follows the jitter, the integral part learns the steady
// difference between the game's clock and the device's (the game locked to a
// 60 Hz display runs 0.16% slow), so the level settles on the target instead
// of below it. Within 2% either way.
class AudioPacer {
public:
    static constexpr double game_frame = 14318181.0 / 256 * 166400 / 10000000;   // 930.7 frames
    static constexpr int max_extra = 4;
    static constexpr double max_correction = 0.02;
    // A new device: nothing learned.
    void reset() { *this = AudioPacer{}; }
    // Frames the device takes at once.
    void set_period(double frames) { period_ = std::max(0.0, frames); }
    [[nodiscard]] double period() const { return period_; }
    // The level to keep, before each push, and to reach before playing.
    [[nodiscard]] double target() const { return std::max(2 * game_frame, period_ + game_frame) + extra_ * game_frame; }
    [[nodiscard]] int extra() const { return extra_; }
    // The device found the queue empty: refill to a higher level. Not after a stall
    // (`stalled`: no sound came for far longer than any late frame, as when the window
    // is dragged on Windows, the system sleeps or a debugger stops the game): the queue
    // ran out because nothing came at all, and a higher level wouldn't have held it,
    // only added latency for the next minute. Refilled to the same level then.
    void starved(bool stalled = false) {
        if (!stalled) { extra_ = std::min(extra_ + 1, max_extra); calm_ = 0; }
        level_ = -1;
    }
    // Longer than this between two pushes is a stall (starved): a quarter of a second,
    // fifteen game frames, past any frame merely late.
    static constexpr std::uint64_t stall_ms = 250;
    // Playback stopped and starts again (a refill, a pause): the clock
    // difference learned so far stays.
    void restart() { level_ = -1; }
    // The rate to play at while not playing yet: the learned clock difference.
    [[nodiscard]] double resting_rate() const { return 1 + integral_; }
    // Once a push while playing, with the frames still queued before it: the
    // rate to play at (1 is the board's own).
    double update(double queued) {
        level_ = level_ < 0 ? queued : level_ + (queued - level_) * smoothing;
        const double error = (level_ - target()) / game_frame;
        integral_ = std::clamp(integral_ + error * ki, -max_correction, max_correction);
        if (extra_ > 0 && ++calm_ >= calm_pushes) { --extra_; calm_ = 0; }
        return 1 + std::clamp(error * kp + integral_, -max_correction, max_correction);
    }
private:
    static constexpr double kp = 0.01, ki = kp * kp / 4, smoothing = 0.05;
    static constexpr int calm_pushes = 3600;   // a minute of game frames
    double period_ = 0, level_ = -1, integral_ = 0;
    int extra_ = 0, calm_ = 0;
};

// Owned by the audio worker during play. Call pause only after draining
// the worker, and destroy only after joining it.
class AudioOutput {
public:
    explicit AudioOutput(std::string device = {});   // (set_device's)
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;
    enum class State { unavailable, buffering, playing };
    [[nodiscard]] bool ok() const { return state_.load() != State::unavailable; }
    [[nodiscard]] State state() const { return state_.load(); }
    // May be called by the event thread; the worker performs the reopen.
    void request_reopen() { reopen_.store(true); }
    // A device chosen by name isn't there (or refused), and the system's
    // default plays instead: its return (a headset plugged in again) is
    // worth a reopen. From any thread.
    [[nodiscard]] bool standing_in() const { return standing_in_.load(); }
    bool push(std::span<const std::int16_t> samples);
    bool pause();
    // The player's volume, 0 to 100 percent of the board's own level. From
    // any thread; the worker applies it to the stream with the next sound.
    void set_volume(int percent) { volume_.store(std::clamp(percent, 0, 100)); }
    // The playback device by its name (empty: the system's default, followed
    // when it changes). From any thread; reopened on the worker's next sound.
    // A device by name that isn't there (unplugged) plays on the default.
    void set_device(const std::string& name) {
        { const std::lock_guard lock(device_mutex_); if (device_ == name) return; device_ = name; }
        request_reopen();
    }
    // The playback devices' names, as SDL lists them now.
    static std::vector<std::string> playback_devices();
    // Snapshot counters without touching the worker-owned SDL stream.
    [[nodiscard]] std::string diagnostics() const;
    // Why the device was last found unavailable, in SDL's words (SDL keeps
    // its errors per thread, and the worker meets them): from any thread;
    // empty once a device opens.
    [[nodiscard]] std::string unavailable_reason() const {
        const std::lock_guard lock(reason_mutex_);
        return reason_;
    }
private:
    void open();
    void unavailable();
    bool queue(std::span<const std::int16_t> samples);
    std::atomic<State> state_{State::unavailable};
    std::atomic<bool> reopen_{false}, standing_in_{false};
    std::atomic<std::uint64_t> open_attempts_{0}, starvations_{0}, submitted_frames_{0}, queue_peak_{0};
    std::atomic<int> last_queued_{0}, frequency_ppm_{1000000}, period_frames_{0}, target_frames_{0}, extra_frames_{0};
    std::atomic<int> volume_{100};
    std::mutex device_mutex_;
    std::string device_;   // (device_mutex_)
    mutable std::mutex reason_mutex_;
    std::string reason_;   // (reason_mutex_)
    void set_reason(const char* why) {
        const std::lock_guard lock(reason_mutex_);
        reason_ = why && *why ? why : "no reason given";
    }
    int applied_volume_ = 100;   // a new stream starts at full
    Uint64 retry_at_ = 0;
    // Between tries while there's no device (or one that stops taking sound): one second, doubled
    // at each failure to sixteen, so an outage doesn't stall the game for a reopen every second;
    // back to one when a device is added or removed, or once one has played for ten seconds.
    Uint64 retry_delay_ = 1000, playing_since_ = 0;
    Uint64 last_push_ = 0;   // when sound last came (SDL_GetTicks), to tell a stall from late frames
    std::atomic<std::uint64_t> stalls_{0};
    SDL_AudioStream* stream_ = nullptr;
    bool using_named_ = false, fallback_ = false;
    bool started_ = false;
    float ratio_ = 1;
    AudioPacer pacer_;
    // Playback that starts again (a new device, the menu closed, a refill after the queue ran
    // dry) fades in over its first frames: begun mid-waveform, it clicked.
    static constexpr int fade_frames = 256;   // 4.6 ms at the board's rate
    int fade_left_ = 0;
    std::vector<std::int16_t> faded_;
};
} // namespace qilin::app
