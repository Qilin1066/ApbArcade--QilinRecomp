#pragma once
#include "../audio_band_limit.hpp"
#include "../audio_shape.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdint>
#include <atomic>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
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
//
// A game that runs slower than that (a computer too slow for it) ran the queue
// dry again and again however high its level: a gap every second or less, for
// good. Found so twice in a row, a second or more apart (pushed measures it),
// the sound is played as slowly as it comes, unbroken, and at its own speed
// again as the game is back at its own.
class AudioPacer {
public:
    static constexpr double game_frame = 14318181.0 / 256 * 166400 / 10000000;   // 930.7 frames
    static constexpr double game_frame_ms = 166400 / 10000.0;                    // of 16.64 ms
    static constexpr int max_extra = 4;
    static constexpr double max_correction = 0.02;
    static constexpr double max_slowing = 0.6;   // (slower still is no game any more)
    // A new device: nothing learned.
    void reset() {
        const double more = more_;
        *this = AudioPacer{};
        more_ = more;
    }
    // More to keep queued than that, by the player's choice (SoundSettings::latency_ms).
    void set_more(double frames) { more_ = std::max(0.0, frames); }
    // Frames the device takes at once.
    void set_period(double frames) { period_ = std::max(0.0, frames); }
    [[nodiscard]] double period() const { return period_; }
    // The level to keep, before each push, and to reach before playing.
    [[nodiscard]] double target() const { return std::max(2 * game_frame, period_ + game_frame) + extra_ * game_frame + more_; }
    [[nodiscard]] int extra() const { return extra_; }
    // The device found the queue empty: refill to a higher level. Not after a stall
    // (`stalled`: no sound came for far longer than any late frame, as when the window
    // is dragged on Windows, the system sleeps or a debugger stops the game): the queue
    // ran out because nothing came at all, and a higher level wouldn't have held it,
    // only added latency for the next minute. Refilled to the same level then.
    void starved(bool stalled = false) {
        if (!stalled) { extra_ = std::min(extra_ + 1, max_extra); calm_ = 0; learn_speed(); }
        level_ = -1;
    }
    // Each time sound comes, playing or not: when (ms, any clock), and how much. How fast the game
    // makes it, against the time it stands for.
    void pushed(double now_ms, double frames) {
        if (from_ms_ < 0 || now_ms - last_ms_ > static_cast<double>(stall_ms)) from_ms_ = now_ms, made_ = 0, slow_ = false;
        else made_ += frames;
        last_ms_ = now_ms;
    }
    // Paused: the time until the next sound isn't the game's.
    void paused() { from_ms_ = -1, slow_ = false; }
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
        integral_ = std::clamp(integral_ + error * ki, -slowing_, max_correction);
        if (slowing_ > max_correction) {   // (a slow game's: given up as the queue fills by more than a large period moves it, the game being faster again)
            if (error > 2) integral_ = std::min(integral_ + error * ki_faster, 0.0);
            if (integral_ > -max_correction) slowing_ = max_correction;
        }
        if (extra_ > 0 && ++calm_ >= calm_pushes) { --extra_; calm_ = 0; }
        return 1 + std::clamp(error * kp + integral_, -slowing_, max_correction);
    }
private:
    static constexpr double kp = 0.01, ki = kp * kp / 4, ki_faster = 0.002, smoothing = 0.05;
    static constexpr double least_measured_ms = 1000;
    void learn_speed() {
        const double ms = last_ms_ - from_ms_;
        if (from_ms_ < 0 || ms < least_measured_ms) return;
        const double speed = made_ / (ms * game_frame / game_frame_ms);
        from_ms_ = last_ms_, made_ = 0;
        const bool slow = speed < 1 - max_correction;
        if (slow && slow_) {
            slowing_ = std::clamp(1 - speed + max_correction, max_correction, max_slowing);
            integral_ = std::max(speed - 1, -slowing_);
        }
        slow_ = slow;
    }
    static constexpr int calm_pushes = 3600;   // a minute of game frames
    double period_ = 0, level_ = -1, integral_ = 0, more_ = 0;
    int extra_ = 0, calm_ = 0;
    double from_ms_ = -1, last_ms_ = 0, made_ = 0;   // (pushed)
    double slowing_ = max_correction;                // how far below its own speed the sound may be played
    bool slow_ = false;                              // the last measurement found the game slow
};

// The player's volume on the samples: a change takes 10 ms from the old level to the new one. The
// slider moved by whole steps between two batches of sound, each a click ("zipper noise").
class VolumeRamp {
public:
    static constexpr float per_frame = 1.0f / 559;   // full to silent in 10 ms at the board's rate
    void set(float level) { now_ = to_ = level; }    // at once (nothing is playing)
    void towards(float level) { to_ = level; }
    // At the board's own level, with nothing to do: the samples go out as the chips made them.
    [[nodiscard]] bool plain() const { return now_ == 1.0f && to_ == 1.0f; }
    float next() {
        if (now_ < to_) now_ = std::min(now_ + per_frame, to_);
        else if (now_ > to_) now_ = std::max(now_ - per_frame, to_);
        return now_;
    }
private:
    float now_ = 1.0f, to_ = 1.0f;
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
    // The worker's: a device is being opened aside, or will be at the next push.
    [[nodiscard]] bool opening() const { return opening_ || reopen_.load(); }
    bool pause();
    // The player's volume, 0 to 100 percent of the board's own level. From
    // any thread; the worker applies it to the stream with the next sound.
    void set_volume(int percent) { volume_.store(std::clamp(percent, 0, 100)); }
    // This many milliseconds of sound more kept queued (0 to 200). From any thread; with the next sound.
    void set_latency(int ms) { latency_ms_.store(std::clamp(ms, 0, 200)); }
    // Both sides the same, for one ear or one loudspeaker. From any thread; with the next sound.
    void set_mono(bool mono) { mono_.store(mono); }
    // The night mode, and the balance: -100 (left only) to 100 (right only).
    void set_shape(bool night, int balance) { night_.store(night), balance_.store(balance); }
    // The playback device by its name (empty: the system's default, followed
    // when it changes). From any thread; reopened on the worker's next sound.
    // A device by name that isn't there (unplugged) plays on the default.
    void set_device(const std::string& name) {
        { const std::lock_guard lock(device_mutex_); if (device_ == name) return; device_ = name; }
        request_reopen();
    }
    // Two devices of one name (two of the same headset) are listed apart as "Name", "Name (2)", ...:
    // the k-th of that name in the system's order.
    static std::vector<std::string> numbered_names(const std::vector<std::string>& system_names);
    // The device listed by that name now, or 0.
    static SDL_AudioDeviceID find_device(const std::string& name);
    // Held while a device is opened aside, and by whoever starts SDL's audio meanwhile.
    static std::mutex& subsystem_mutex();
    // The playback devices' names, as SDL lists them now, numbered.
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
    // Opening a device can take the system half a second and more (a Bluetooth headset, a driver
    // waking up): on the worker, the game stood still once four frames of sound waited for it. A
    // thread of its own opens it; push takes it once it is there, and drops the sound meanwhile
    // (or plays on with the device it has).
    struct Opened {
        SDL_AudioStream* stream = nullptr;
        bool named = false;      // the device chosen by name, not the default
        std::string wanted, error;
    };
    struct Opening : Opened {
        std::atomic<bool> done{false};
        std::thread thread;
    };
    static Opened open_device(std::string wanted, bool try_named);
    void open();                 // here and now (the start)
    void open_aside();
    void take(Opened opened);
    std::unique_ptr<Opening> opening_;
    void unavailable();
    bool queue(std::span<const std::int16_t> samples);
    void read_period();
    static void SDLCALL device_takes(void* self, SDL_AudioStream* stream, int additional, int total);
    void follow_period();
    std::atomic<std::uint32_t> takes_{0};   // how often the device asked
    std::uint32_t takes_seen_ = 0;
    Uint64 still_since_ = 0;                // since when it hasn't
    std::atomic<int> taken_{0};   // the most the device took at once since last looked, in the board's frames
    std::atomic<State> state_{State::unavailable};
    std::atomic<bool> reopen_{false}, standing_in_{false};
    std::atomic<std::uint64_t> open_attempts_{0}, starvations_{0}, submitted_frames_{0}, queue_peak_{0};
    std::atomic<int> last_queued_{0}, frequency_ppm_{1000000}, period_frames_{0}, target_frames_{0}, extra_frames_{0};
    std::atomic<int> volume_{100}, latency_ms_{0};
    std::atomic<bool> mono_{false}, night_{false};
    std::atomic<int> balance_{0};
    host::AudioShaper shaper_;   // (push's thread)
    std::mutex device_mutex_;
    std::string device_;   // (device_mutex_)
    mutable std::mutex reason_mutex_;
    std::string reason_;   // (reason_mutex_)
    void set_reason(const char* why) {
        const std::lock_guard lock(reason_mutex_);
        reason_ = why && *why ? why : "no reason given";
    }
    VolumeRamp volume_ramp_;
    Uint64 retry_at_ = 0;
    // Between tries while there's no device (or one that stops taking sound): one second, doubled
    // at each failure to sixteen, so an outage doesn't stall the game for a reopen every second;
    // back to one when a device is added or removed, or once one has played for ten seconds.
    Uint64 retry_delay_ = 1000, playing_since_ = 0;
    Uint64 last_push_ = 0;   // when sound last came (SDL_GetTicks), to tell a stall from late frames
    std::atomic<std::uint64_t> stalls_{0};
    SDL_AudioStream* stream_ = nullptr;
    bool using_named_ = false, fallback_ = false;
    bool started_ = false;   // the sound plays (else it gathers)
    bool running_ = false;   // the device runs: it does so while the sound gathers again after it ran dry
    float ratio_ = 1;
    Uint64 period_look_ = 0;   // when the device's period is next read while playing
    AudioPacer pacer_;
    // Playback that starts again (a new device, the menu closed, a refill after the queue ran
    // dry) fades in over its first frames: begun mid-waveform, it clicked.
    static constexpr int fade_frames = 256;   // 4.6 ms at the board's rate
    int fade_left_ = 0;
    std::vector<std::int16_t> waiting_;   // what gathers until there is enough to play
    std::vector<std::int16_t> faded_;   // the samples with the fade, the volume and the mix to one channel in them
    AudioBandLimit band_limit_;         // for a device of a low rate, on the samples as they are queued
};
} // namespace qilin::app
