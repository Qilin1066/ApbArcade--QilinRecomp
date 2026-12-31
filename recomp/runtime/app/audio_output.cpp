#include "audio_output.hpp"
#include "system2_audio.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>

namespace qilin::app {
namespace {
constexpr int sample_rate = 55930;
constexpr float chip_ratio = static_cast<float>(sys2::Audio::sample_rate / sample_rate);
constexpr int frame_size = 4;   // bytes: 16-bit stereo
// SDL keeps a few frames back for its resampler while it waits for more (7
// at most), so a queue the device ran dry still holds them.
constexpr int dry_frames = 16;
constexpr Uint64 held_ms = 250;   // a device that has asked for nothing for this long is held or gone
}
AudioOutput::AudioOutput(std::string device) : device_(std::move(device)) { open(); }
std::mutex& AudioOutput::subsystem_mutex() {
    static std::mutex mutex;
    return mutex;
}
AudioOutput::Opened AudioOutput::open_device(std::string wanted, bool try_named) {
    Opened opened;
    const std::lock_guard lock(subsystem_mutex());
    // SDL gives a device opened above 48 kHz, as the board's 55,930 Hz is,
    // periods of 2048 frames (37 ms); 1024 is what it gives one at 48 kHz.
    // The player can still choose with SDL_AUDIO_DEVICE_SAMPLE_FRAMES.
    if (!SDL_GetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES)) SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, sample_rate};
    // The device the player chose, by its name, if it is there; else the default.
    if (const SDL_AudioDeviceID device = !wanted.empty() && try_named ? find_device(wanted) : 0) {
        opened.stream = SDL_OpenAudioDeviceStream(device, &spec, nullptr, nullptr);
        opened.named = opened.stream != nullptr;
    }
    // (A device by name that refuses: the default rather than silence.)
    if (!opened.stream) opened.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!opened.stream) opened.error = SDL_GetError();   // (SDL keeps its errors per thread)
    opened.wanted = std::move(wanted);
    return opened;
}
void AudioOutput::open() {
    ++open_attempts_;
    std::string wanted;
    { const std::lock_guard lock(device_mutex_); wanted = device_; }
    take(open_device(std::move(wanted), !fallback_));
}
void AudioOutput::open_aside() {
    std::string wanted;
    { const std::lock_guard lock(device_mutex_); wanted = device_; }
    auto job = std::make_unique<Opening>();
    try {
        job->thread = std::thread([o = job.get(), wanted, named = !fallback_] {
            static_cast<Opened&>(*o) = open_device(wanted, named);
            o->done.store(true, std::memory_order_release);
        });
    } catch (const std::system_error&) {   // no thread to be had: here, as it was
        return open();
    }
    ++open_attempts_;
    opening_ = std::move(job);
}
void AudioOutput::take(Opened opened) {
    // (The stream there was plays on until its replacement is open.)
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = opened.stream;
    using_named_ = opened.named;
    standing_in_.store(stream_ && !opened.wanted.empty() && !using_named_);
    taken_ = 0;
    if (stream_) {
        (void)SDL_SetAudioStreamGetCallback(stream_, device_takes, this);
        const std::lock_guard lock(reason_mutex_);
        reason_.clear();
    } else {
        set_reason(opened.error.c_str());
    }
    volume_ramp_.set(static_cast<float>(volume_.load()) / 100.0f);
    pacer_.reset();
    started_ = running_ = false; waiting_.clear(); ratio_ = chip_ratio; frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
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
    stream_ = nullptr; started_ = running_ = false; waiting_.clear(); ratio_ = chip_ratio; frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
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
    return numbered_names(names);
}
std::vector<std::string> AudioOutput::numbered_names(const std::vector<std::string>& system_names) {
    std::vector<std::string> listed;
    for (std::size_t i = 0; i < system_names.size(); ++i) {
        const auto k = std::count(system_names.begin(), system_names.begin() + static_cast<std::ptrdiff_t>(i) + 1, system_names[i]);
        listed.push_back(k == 1 ? system_names[i] : system_names[i] + " (" + std::to_string(k) + ")");
    }
    return listed;
}
SDL_AudioDeviceID AudioOutput::find_device(const std::string& wanted) {
    int count = 0;
    SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&count);
    std::vector<std::string> names;
    std::vector<SDL_AudioDeviceID> devices;
    for (int i = 0; ids && i < count; ++i)
        if (const char* name = SDL_GetAudioDeviceName(ids[i]); name && *name) names.emplace_back(name), devices.push_back(ids[i]);
    SDL_free(ids);
    const auto listed = numbered_names(names);
    const auto at = std::ranges::find(listed, wanted);
    return at == listed.end() ? 0 : devices[static_cast<std::size_t>(at - listed.begin())];
}
AudioOutput::~AudioOutput() {
    if (opening_) {
        opening_->thread.join();
        if (opening_->stream) SDL_DestroyAudioStream(opening_->stream);
    }
    if (stream_) SDL_DestroyAudioStream(stream_);
}

bool AudioOutput::push(std::span<const std::int16_t> samples) {
    if (samples.size() % 2 || samples.size() > static_cast<size_t>(std::numeric_limits<int>::max()) / sizeof(std::int16_t))
        return false;
    if (opening_ && opening_->done.load(std::memory_order_acquire)) {
        const auto job = std::move(opening_);
        job->thread.join();
        take(std::move(static_cast<Opened&>(*job)));
    }
    if (!opening_) {   // (asked for again while one is being opened: after it)
        if (reopen_.exchange(false)) {
            fallback_ = false;
            retry_delay_ = 500;   // (a device came or went: at once, and soon again if it isn't ready; take doubles it)
            open_aside();
        } else if (!stream_ && SDL_GetTicks() >= retry_at_) open_aside();
    }
    if (stream_ && !samples.empty() && !queue(samples)) unavailable();
    // Keep advancing the chips during an outage, so restored playback is
    // current gameplay rather than seconds of stale buffered sound.
    return true;
}
// The device's period, in the board's frames.
void AudioOutput::read_period() {
    SDL_AudioSpec device{};
    int device_frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &device, &device_frames) && device.freq > 0 && device_frames > 0)
        pacer_.set_period(device_frames * sys2::Audio::sample_rate / device.freq);
}
// While playing: how much the device takes at once, from the device's own thread as it takes it. (Asking SDL
// for the device's period waits for the device, and SDL holds the old one for as long as it opens a new
// default: up to seconds for a Bluetooth headset, with the game standing still behind the sound's worker.)
void SDLCALL AudioOutput::device_takes(void* self, SDL_AudioStream* stream, int, int total) {
    ++static_cast<AudioOutput*>(self)->takes_;
    const float ratio = SDL_GetAudioStreamFrequencyRatio(stream);
    if (ratio <= 0 || total <= 0) return;
    const int frames = static_cast<int>(static_cast<float>(total / frame_size) * chip_ratio / ratio);
    std::atomic<int>& most = static_cast<AudioOutput*>(self)->taken_;
    int before = most.load();
    while (before < frames && !most.compare_exchange_weak(before, frames)) {}
}
void AudioOutput::follow_period() {
    const int frames = taken_.exchange(0);
    // (A few frames either way are the resampler's.)
    if (frames > 0 && std::abs(frames - pacer_.period()) > 16 + pacer_.period() / 50) pacer_.set_period(frames);
}
bool AudioOutput::queue(std::span<const std::int16_t> samples) {
    if (!stream_) return false;
    volume_ramp_.towards(static_cast<float>(volume_.load()) / 100.0f);
    pacer_.set_more(latency_ms_.load() * static_cast<double>(sample_rate) / 1000);   // (changed in the menu, with playback paused: refilled to it)
    int queued = SDL_GetAudioStreamQueued(stream_);
    if (queued < 0) return false;
    queued += static_cast<int>(waiting_.size() * sizeof(std::int16_t));
    last_queued_ = queued;
    queue_peak_ = std::max(queue_peak_.load(), static_cast<std::uint64_t>(queued));
    const Uint64 now = SDL_GetTicks();
    const bool stalled = last_push_ && now - last_push_ > AudioPacer::stall_ms;
    last_push_ = now;
    pacer_.pushed(static_cast<double>(now), static_cast<double>(samples.size() / 2));
    if (started_ && queued < dry_frames * frame_size) {
        ++starvations_;
        if (stalled) ++stalls_;
        // Refill, to a higher level (unless nothing came for a while: a stall), rather than starving on single frames.
        // The device plays on, silence, while the new sound gathers here (waiting_): pausing it waits for as long as
        // SDL holds it, the game standing still meanwhile.
        pacer_.starved(stalled);
        started_ = false;
        fade_left_ = fade_frames;
        state_.store(State::buffering);
    }
    // A disconnected/stalled device must not accumulate unlimited memory.
    // Report failure to the player instead of silently dropping game audio.
    const std::uint32_t takes = takes_.load();
    if (std::exchange(takes_seen_, takes) != takes || stalled || !started_) still_since_ = now;
    if (now - still_since_ > 2000 || queued > sample_rate * frame_size * 2) { SDL_SetError("Audio device stopped consuming samples"); return false; }
    // It takes nothing for a while: SDL holds it while a new default one opens (a headset connected). Kept, all that
    // came meanwhile was played as late as that took, a minute and more at two percent: only the newest is kept.
    if (now - still_since_ >= held_ms && queued > static_cast<int>(pacer_.target()) * frame_size) {
        const std::vector<std::int16_t> silence(static_cast<std::size_t>(pacer_.target()) * 2);
        queued = static_cast<int>(silence.size() * sizeof(std::int16_t));
        if (!SDL_ClearAudioStream(stream_) || !SDL_PutAudioStreamData(stream_, silence.data(), queued)) return false;
        pacer_.restart();
        fade_left_ = fade_frames;
    }
    const bool mono = mono_.load();
    if (fade_left_ == fade_frames) band_limit_.restart();
    shaper_.set({.night = night_.load(), .balance = balance_.load()});
    if (fade_left_ > 0 || !volume_ramp_.plain() || mono || !shaper_.idle()) {
        faded_.assign(samples.begin(), samples.end());
        if (mono)
            for (std::size_t i = 0; i + 1 < faded_.size(); i += 2) faded_[i] = faded_[i + 1] = static_cast<std::int16_t>((faded_[i] + faded_[i + 1]) / 2);
        // Before the volume: the night mode goes by how loud the game is, and at a low volume it held nothing down.
        shaper_.process(faded_.data(), faded_.size() / 2);
        for (std::size_t i = 0; i + 1 < faded_.size(); i += 2) {
            float gain = volume_ramp_.next();
            if (fade_left_ > 0) gain *= static_cast<float>(fade_frames - fade_left_--) / fade_frames;
            faded_[i] = static_cast<std::int16_t>(faded_[i] * gain);
            faded_[i + 1] = static_cast<std::int16_t>(faded_[i + 1] * gain);
        }
        samples = faded_;
    }
    band_limit_.follow(stream_, sample_rate);
    if (!band_limit_.idle()) {   // (a device of a low rate)
        if (samples.data() != faded_.data()) faded_.assign(samples.begin(), samples.end());
        band_limit_.process(faded_.data(), faded_.size() / 2, 2);
        samples = faded_;
    }
    if (!started_) waiting_.insert(waiting_.end(), samples.begin(), samples.end());
    else if (!SDL_PutAudioStreamData(stream_, samples.data(), static_cast<int>(samples.size_bytes()))) return false;
    submitted_frames_ += samples.size() / 2;
    if (!started_) {
        // (The device may have changed since the last start: a new default one.)
        if (running_) follow_period();
        else read_period(), taken_ = 0;
        period_look_ = now + 500;
        pacer_.restart();
        ratio_ = chip_ratio * static_cast<float>(pacer_.resting_rate());
        if (!SDL_SetAudioStreamFrequencyRatio(stream_, ratio_)) return false;
        // Play once the target is queued before a push, as it is kept from then on.
        if (queued >= pacer_.target() * frame_size) {
            if (!SDL_PutAudioStreamData(stream_, waiting_.data(), static_cast<int>(waiting_.size() * sizeof(std::int16_t)))) return false;
            waiting_.clear();
            if (!running_ && !SDL_ResumeAudioStreamDevice(stream_)) return false;
            started_ = running_ = true;
            if (!playing_since_) playing_since_ = SDL_GetTicks();
            state_.store(State::playing);
        }
    } else {
        // SDL moves a stream on the system's default device to the new default as that changes (a
        // headset connected), and that one can take more at a time than the queue was kept for.
        if (now >= period_look_) follow_period(), period_look_ = now + 500;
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
    started_ = running_ = false; waiting_.clear(); ratio_ = chip_ratio * static_cast<float>(pacer_.resting_rate()); frequency_ppm_ = static_cast<int>(ratio_ * 1000000);
    if (!SDL_PauseAudioStreamDevice(stream_) || !SDL_ClearAudioStream(stream_) || !SDL_SetAudioStreamFrequencyRatio(stream_, ratio_)) {
        unavailable(); return false;
    }
    last_queued_ = 0;
    pacer_.paused();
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
