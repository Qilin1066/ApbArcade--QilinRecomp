#include "audio_output.hpp"
#include "system2_audio.hpp"
#include <algorithm>
#include <limits>
#include <sstream>
#include <utility>

namespace qilin::app {
namespace {
constexpr int sample_rate = 55930;
constexpr float chip_ratio = static_cast<float>(sys2::Audio::sample_rate / sample_rate);
constexpr int frame_size = 4;   // bytes: 16-bit stereo
// SDL keeps a few frames back for its resampler while it waits for more (7
// at most), so a queue the device ran dry still holds them.
constexpr int dry_frames = 16;
}
AudioOutput::AudioOutput(std::string device) : device_(std::move(device)) { open(); }
void AudioOutput::open() {
    ++open_attempts_;
    if (stream_) SDL_DestroyAudioStream(stream_);
    // SDL gives a device opened above 48 kHz, as the board's 55,930 Hz is,
    // periods of 2048 frames (37 ms); 1024 is what it gives one at 48 kHz.
    // The player can still choose with SDL_AUDIO_DEVICE_SAMPLE_FRAMES.
    if (!SDL_GetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)) SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, sample_rate};
    // The device the player chose, by its name, if it is there; else the default.
    SDL_AudioDeviceID device = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    std::string wanted;
    { const std::lock_guard lock(device_mutex_); wanted = device_; }
    if (!wanted.empty() && !fallback_) {
        int count = 0;
        if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&count)) {
            for (int i = 0; i < count; ++i)
                if (const char* name = SDL_GetAudioDeviceName(ids[i]); name && wanted == name) device = ids[i];
            SDL_free(ids);
        }
    }
    stream_ = SDL_OpenAudioDeviceStream(device, &spec, nullptr, nullptr);
    using_named_ = stream_ && device != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    // (A device by name that refuses: the default rather than silence.)
    if (!stream_ && device != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK) stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    standing_in_.store(stream_ && !wanted.empty() && !using_named_);
    if (stream_) {
        const std::lock_guard lock(reason_mutex_);
        reason_.clear();
    } else {
        set_reason(SDL_GetError());
    }
    applied_volume_ = 100;
    pacer_.reset();
    started_ = false; ratio_ = chip_ratio; frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
    last_queued_ = 0;
    period_frames_ = target_frames_ = extra_frames_ = 0;
    fade_left_ = fade_frames;
    state_.store(stream_ ? State::buffering : State::unavailable);
    if (!stream_) retry_delay_ = std::min<Uint64>(retry_delay_ * 2, 16000);
    retry_at_ = SDL_GetTicks() + retry_delay_;
}
void AudioOutput::unavailable() {
    set_reason(SDL_GetError());   // (what failed just now, on this thread)
    if (using_named_) fallback_ = true;
    using_named_ = false;
    standing_in_.store(false);
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr; started_ = false; ratio_ = chip_ratio; frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
    last_queued_ = 0;
    period_frames_ = target_frames_ = extra_frames_ = 0;
    pacer_.reset();
    state_.store(State::unavailable);
    const Uint64 now = SDL_GetTicks();
    // A device that played a good while and then went: tried again soon. One that keeps
    // stopping (a suspended sink) waits longer each time, rather than coming and going every few seconds.
    retry_delay_ = playing_since_ && now - playing_since_ >= 10000 ? 1000 : std::min<Uint64>(retry_delay_ * 2, 16000);
    playing_since_ = 0;
    retry_at_ = now + retry_delay_;
}
std::vector<std::string> AudioOutput::playback_devices() {
    std::vector<std::string> names;
    int count = 0;
    if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&count)) {
        for (int i = 0; i < count; ++i)
            if (const char* name = SDL_GetAudioDeviceName(ids[i]); name && *name) names.emplace_back(name);
        SDL_free(ids);
    }
    return names;
}
AudioOutput::~AudioOutput() { if (stream_) SDL_DestroyAudioStream(stream_); }

bool AudioOutput::push(std::span<const std::int16_t> samples) {
    if (samples.size() % 2 || samples.size() > static_cast<size_t>(std::numeric_limits<int>::max()) / sizeof(std::int16_t))
        return false;
    if (reopen_.exchange(false)) {
        fallback_ = false;
        retry_delay_ = 500;   // (a device came or went: at once, and soon again if it isn't ready; open doubles it)
        open();
    } else if (!stream_ && SDL_GetTicks() >= retry_at_) open();
    if (stream_ && !samples.empty() && !queue(samples)) unavailable();
    // Keep advancing the chips during an outage, so restored playback is
    // current gameplay rather than seconds of stale buffered sound.
    return true;
}
bool AudioOutput::queue(std::span<const std::int16_t> samples) {
    if (!stream_) return false;
    if (const int volume = volume_.load(); volume != applied_volume_) {
        if (!SDL_SetAudioStreamGain(stream_, static_cast<float>(volume) / 100.0f)) return false;
        applied_volume_ = volume;
    }
    const int queued = SDL_GetAudioStreamQueued(stream_);
    if (queued < 0) return false;
    last_queued_ = queued;
    queue_peak_ = std::max(queue_peak_.load(), static_cast<std::uint64_t>(queued));
    const Uint64 now = SDL_GetTicks();
    const bool stalled = last_push_ && now - last_push_ > AudioPacer::stall_ms;
    last_push_ = now;
    if (started_ && queued < dry_frames * frame_size) {
        ++starvations_;
        if (stalled) ++stalls_;
        // Refill, to a higher level (unless nothing came for a while: a stall), rather than starving on single frames.
        if (!SDL_PauseAudioStreamDevice(stream_)) return false;
        pacer_.starved(stalled);
        started_ = false;
        fade_left_ = fade_frames;
        state_.store(State::buffering);
    }
    // A disconnected/stalled device must not accumulate unlimited memory.
    // Report failure to the player instead of silently dropping game audio.
    if (queued > sample_rate * frame_size * 2) { SDL_SetError("Audio device stopped consuming samples"); return false; }
    if (fade_left_ > 0) {
        faded_.assign(samples.begin(), samples.end());
        for (std::size_t i = 0; i + 1 < faded_.size() && fade_left_ > 0; i += 2, --fade_left_) {
            const float gain = static_cast<float>(fade_frames - fade_left_) / fade_frames;
            faded_[i] = static_cast<std::int16_t>(faded_[i] * gain);
            faded_[i + 1] = static_cast<std::int16_t>(faded_[i + 1] * gain);
        }
        samples = faded_;
    }
    if (!SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size_bytes()))) return false;
    submitted_frames_ += samples.size() / 2;
    if (!started_) {
        // The device's period, in the board's frames (the device may have
        // changed since the last start: a new default one).
        SDL_AudioSpec device{};
        int device_frames = 0;
        if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &device, &device_frames) && device.freq > 0 && device_frames > 0)
            pacer_.set_period(device_frames * sys2::Audio::sample_rate / device.freq);
        pacer_.restart();
        ratio_ = chip_ratio * static_cast<float>(pacer_.resting_rate());
        if (!SDL_SetAudioStreamFrequencyRatio(stream_, ratio_)) return false;
        // Play once the target is queued before a push, as it is kept from then on.
        if (queued >= pacer_.target() * frame_size) {
            if (!SDL_ResumeAudioStreamDevice(stream_)) return false;
            started_ = true;
            if (!playing_since_) playing_since_ = SDL_GetTicks();
            state_.store(State::playing);
        }
    } else {
        // Correct device/display clock drift smoothly instead of discarding
        // complete frames of PCM. The exact chip mix remains unchanged.
        ratio_ = chip_ratio * static_cast<float>(pacer_.update(static_cast<double>(queued) / frame_size));
        if (!SDL_SetAudioStreamFrequencyRatio(stream_, ratio_)) return false;
    }
    frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
    period_frames_ = static_cast<int>(pacer_.period());
    target_frames_ = static_cast<int>(pacer_.target());
    extra_frames_ = pacer_.extra();
    return true;
}
bool AudioOutput::pause() {
    if (!stream_) return true;
    started_ = false; ratio_ = chip_ratio * static_cast<float>(pacer_.resting_rate()); frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
    if (!SDL_PauseAudioStreamDevice(stream_) || !SDL_ClearAudioStream(stream_) || !SDL_SetAudioStreamFrequencyRatio(stream_, ratio_)) {
        unavailable(); return false;
    }
    last_queued_ = 0;
    fade_left_ = fade_frames;
    state_.store(State::buffering);
    return true;
}

std::string AudioOutput::diagnostics() const {
    const auto current = state();
    std::ostringstream out;
    out << "Audio state: " << (current == State::playing ? "playing" : current == State::buffering ? "buffering" : "unavailable")
        << "\nAudio open attempts: " << open_attempts_.load()
        << "\nAudio observed queue starvations: " << starvations_.load()
        << "\nAudio starvations after a stall (no sound for over " << AudioPacer::stall_ms << " ms; the level not raised): " << stalls_.load()
        << "\nAudio submitted stereo frames: " << submitted_frames_.load()
        << "\nAudio last/peak queued source bytes: " << last_queued_.load() << " / " << queue_peak_.load()
        << "\nAudio frequency ratio ppm: " << frequency_ppm_.load()
        << "\nAudio device period / queue target source frames: " << period_frames_.load() << " / " << target_frames_.load()
        << "\nAudio target raised after starvation by game frames: " << extra_frames_.load()
        << "\nStarvations count the source queue found run dry (down to the resampler's few frames) when the next sound came, after playback started; each refills before playing again.\n";
    return out.str();
}
} // namespace qilin::app
