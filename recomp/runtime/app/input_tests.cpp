// The controls layer (input.cpp) on SDL's virtual joysticks: a wheel and a
// set of pedals as separate devices, as a MOZA set shows up.
// Needs SDL3 and no window or real device.

#include "input.hpp"
#include "audio_output.hpp"
#include "late_frames.hpp"
#include "linux_pads.hpp"
#include "menu.hpp"
#include "pause_rest.hpp"
#include "sleep_watch.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <limits>
#include <locale>
#include <numbers>
#include <random>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

int failures = 0;
struct CommaDecimal : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
};
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                                \
        }                                                                              \
    } while (0)

SDL_Joystick* attach(const char* name, SDL_JoystickType type, int axes, int buttons) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = static_cast<Uint16>(type);
    desc.naxes = static_cast<Uint16>(axes);
    desc.nbuttons = static_cast<Uint16>(buttons);
    desc.name = name;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    return id ? SDL_OpenJoystick(id) : nullptr;
}

// Pumps SDL as a frame would, then applies the controls.
void pump(qilin::app::Input& input) {
    SDL_UpdateJoysticks();
    SDL_Event e;
    while (SDL_PollEvent(&e)) input.handle(e);
}
void frame(qilin::app::Input& input, qilin::sys2::Inputs& in) {
    pump(input);
    input.apply(in);
}

// A playback device fed by AudioPacer, as AudioOutput feeds one: a game
// frame of sound pushed each game frame (every seventh one `late` ms late), the
// device taking `period` frames at a time at its own clock, `fast` faster
// than the game's. Counts the times it found too little. The game runs at
// `speed` of its own until `well_at` seconds, then at its own.
struct PacedDevice {
    int short_pulls = 0, refills = 0, late_short_pulls = 0;
    double level_sum = 0, rate_sum = 0;
    int measured = 0;
    double min_after_settling = 1e9;
};
PacedDevice run_paced(double period, double fast, double seconds, double late = 12, double speed = 1, double well_at = 1e9) {
    using qilin::app::AudioPacer;
    AudioPacer pacer;
    pacer.set_period(period);
    PacedDevice d;
    const double frame_ms = 166400 / 10e6 * 1000, pull_ms = period / (14318181.0 / 256) * 1000 / (1 + fast);
    double queued = 0, rate = 1, next_pull = 0;
    bool playing = false;
    double due = 0;
    for (int n = 0; due < seconds * 1000; ++n, due += due < well_at * 1000 ? frame_ms / speed : frame_ms) {
        const double at = due + (n % 7 == 3 ? late : 0.0);
        while (playing && next_pull <= at) {
            const double want = period * rate;
            if (queued < want) { ++d.short_pulls; d.late_short_pulls += due > seconds * 500; queued = 0; }
            else queued -= want;
            next_pull += pull_ms;
        }
        pacer.pushed(at, AudioPacer::game_frame);
        if (playing && queued < 16) { ++d.refills; pacer.starved(); playing = false; }
        const double before = queued;
        queued += AudioPacer::game_frame;
        if (!playing) {
            pacer.restart();
            rate = pacer.resting_rate();
            if (before >= pacer.target()) { playing = true; next_pull = at + pull_ms / 2; }
            continue;
        }
        rate = pacer.update(before);
        if (due > seconds * 500) {   // the second half
            d.level_sum += before; d.rate_sum += rate; ++d.measured;
            d.min_after_settling = std::min(d.min_after_settling, before);
        }
    }
    return d;
}

}  // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    using namespace qilin;
    {
        app::Settings settings;
        settings.pause_unfocused = false;
        settings.sound.volume = 65;
        settings.moza_sdk = "custom-sdk.dll";
        settings.wheel_axis.device = "active-wheel";
        settings.stick_speed = 9;
        settings.profiles.emplace("active-wheel", app::ControlSettings{});
        settings.profiles.emplace("other-wheel", app::ControlSettings{});
        settings.reset_controls();
        CHECK(settings.wheel_axis.device.empty() && settings.stick_speed == app::ControlSettings{}.stick_speed);
        CHECK(!settings.profiles.contains("active-wheel") && settings.profiles.contains("other-wheel"));
        CHECK(!settings.pause_unfocused && settings.sound.volume == 65 && settings.moza_sdk == "custom-sdk.dll");
    }
    // The controls on the screen: written and read back, back to the defaults with the rest of the controls.
    {
        app::Settings settings;
        settings.touch = {app::TouchMode::always, 120, 45, 150, true, {}, false};
        CHECK(settings.text().find("touch_controls = always\ntouch_size = 120\ntouch_opacity = 45\ntouch_wheel = 150\ntouch_left_handed = 1\n") != std::string::npos);
        const auto file = (std::filesystem::temp_directory_path() / (std::to_string(std::random_device{}()) + "-apb_input_test_touch.ini")).string();
        CHECK(settings.save(file));
        app::Settings read;
        CHECK(read.load(file) && read.touch == settings.touch);
        std::filesystem::remove(file);
        read.reset_controls();
        CHECK(read.touch == app::TouchSettings{});
    }
    // The menu's keys and the controller chord (menu_shortcut.hpp): Escape and Back (Android's
    // Back gesture reaches the game as AC_BACK) open it; Back and Start together, once a press,
    // on one controller; Start alone closes an open menu; a chord refused while not allowed
    // (another window in front) is taken only when pressed again.
    {
        CHECK(menu_escape_key(SDLK_ESCAPE) && menu_escape_key(SDLK_AC_BACK) && !menu_escape_key(SDLK_BACKSPACE));
        MenuShortcut chord;
        CHECK(!chord.button(1, false, true, false, true));   // Back alone: coin 1, not the menu
        CHECK(chord.button(1, true, true, false, true));     // + Start: the menu
        CHECK(!chord.button(1, true, true, true, true));     // (a repeat of the held Start: nothing)
        CHECK(!chord.button(1, true, false, true, true) && !chord.button(1, false, false, true, true));
        CHECK(!chord.button(2, true, true, false, true));    // Start alone, menu shut: the game's
        CHECK(!chord.button(1, false, true, false, true));   // another controller's Back doesn't make a chord with it
        chord.clear();
        CHECK(chord.button(3, true, true, true, true));      // Start alone, menu open: closes it
        CHECK(!chord.button(4, false, true, false, false) && !chord.button(4, true, true, false, false));
        CHECK(!chord.button(4, true, false, false, true) && chord.button(4, true, true, false, true));   // pressed again, allowed: taken
    }
    // The playback queue's level and rate (AudioPacer): two game frames at
    // least, a game frame more than the device's period, a game frame more
    // for each time it ran dry (four at most, given back after a minute).
    {
        app::AudioPacer pacer;
        const double f = app::AudioPacer::game_frame;
        CHECK(std::abs(f - 930.68) < 0.01);
        CHECK(pacer.target() == 2 * f);
        pacer.set_period(2048);
        CHECK(pacer.target() == 2048 + f);
        // A stall (the window dragged, the system asleep) refills to the same level: it isn't late frames.
        pacer.starved(true);
        CHECK(pacer.extra() == 0 && pacer.target() == 2048 + f);
        for (int i = 0; i < 6; ++i) pacer.starved();
        CHECK(pacer.extra() == 4 && pacer.target() == 2048 + 5 * f);
        for (int i = 0; i < 3600; ++i) (void)pacer.update(pacer.target());
        CHECK(pacer.extra() == 3);
        // Far below the target, it plays at most 2% slow; far above, 2% fast.
        for (int i = 0; i < 2000; ++i) CHECK(pacer.update(0) >= 0.98);
        CHECK(pacer.update(0) < 0.9801 && pacer.resting_rate() >= 0.98);
        pacer.reset();
        CHECK(pacer.target() == 2 * f && pacer.resting_rate() == 1);
        // The player's own share stays through a new device.
        pacer.set_more(1000);
        pacer.reset();
        CHECK(pacer.target() == 2 * f + 1000);
        pacer.set_more(0);
        CHECK(pacer.target() == 2 * f);
        for (int i = 0; i < 2000; ++i) CHECK(pacer.update(20 * f) <= 1.02);
        CHECK(pacer.update(20 * f) > 1.0199);
    }
    // Against devices that take 10, 18 and 37 ms at a time, with clocks 1% or
    // 0.16% (the game locked to a 60 Hz display) faster than the game's, or 1%
    // slower: once the queue is full the device never finds it short, the
    // level settles on the target, and the rate on the clock difference.
    for (const double period : {559.3, 1024.0, 2048.0})
        for (const double fast : {0.01, 0.0016, 0.0, -0.01}) {
            const auto d = run_paced(period, fast, 120);
            app::AudioPacer pacer;
            pacer.set_period(period);
            const double level = d.level_sum / d.measured, rate = d.rate_sum / d.measured;
            if (d.short_pulls != 0 || d.refills != 0 || std::abs(level - pacer.target()) > 0.2 * app::AudioPacer::game_frame ||
                std::abs(rate * (1 + fast) - 1) > 0.0005 || d.min_after_settling < 0.5 * app::AudioPacer::game_frame) {
                std::fprintf(stderr, "paced device %.0f frames, %+.2f%%: %d short, %d refills, level %.0f (target %.0f, min %.0f), rate %.5f\n",
                             period, fast * 100, d.short_pulls, d.refills, level, pacer.target(), d.min_after_settling, rate);
                ++failures;
            }
        }
    // A machine whose frames come too late for the level: it runs dry, and
    // settles higher, where it doesn't any more.
    {
        const auto d = run_paced(1024, 0.0016, 50, 45);
        CHECK(d.refills >= 1 && d.refills <= app::AudioPacer::max_extra && d.late_short_pulls == 0);
    }
    // A game slower than its own speed (a slow computer): its sound had a gap every
    // second or less for good. Played as slowly as it comes, it has none.
    for (const double period : {559.3, 1024.0, 2048.0})
        for (const double speed : {0.95, 50 / 60.096, 0.7, 30 / 60.096}) {
            const auto d = run_paced(period, 0, 60, 6, speed);
            const double rate = d.rate_sum / d.measured;
            if (d.late_short_pulls != 0 || std::abs(rate - speed) > 0.005 || d.refills > 14) {
                std::fprintf(stderr, "a game at %.2f of its speed, %.0f frames a period: %d short (%d late), %d refills, rate %.4f\n", speed,
                             period, d.short_pulls, d.late_short_pulls, d.refills, rate);
                ++failures;
            }
            // Its own speed again after 20 of 80 s: the sound's too, and no more queued than before.
            const auto well = run_paced(period, 0, 80, 6, speed, 20);
            app::AudioPacer pacer;
            pacer.set_period(period);
            const double level = well.level_sum / well.measured;
            if (well.late_short_pulls != 0 || std::abs(well.rate_sum / well.measured - 1) > 0.002 ||
                level > pacer.target() + (app::AudioPacer::max_extra + 0.5) * app::AudioPacer::game_frame) {
                std::fprintf(stderr, "after a slow stretch (%.2f, %.0f frames a period): %d late, rate %.4f, level %.0f\n", speed, period,
                             well.late_short_pulls, well.rate_sum / well.measured, level);
                ++failures;
            }
        }
    // A hitch every ten seconds, never slows the sound beyond the 2%.
    {
        app::AudioPacer pacer;
        double at = 0;
        for (int hitch = 0; hitch < 6; ++hitch) {
            for (int n = 0; n < 600; ++n) pacer.pushed(at += app::AudioPacer::game_frame_ms, app::AudioPacer::game_frame);
            pacer.pushed(at += 120, app::AudioPacer::game_frame);
            pacer.starved();
        }
        CHECK(pacer.resting_rate() >= 0.98);
    }
    // Pictures left out (LateFrames): where each takes longer to show than a frame of the game, the
    // game keeps its speed. Every picture is shown where there is time for them.
    for (const double refresh : {144.0, 60.0, 59.94, 50.0, 48.0, 40.0, 30.0, 24.0}) {
        app::LateFrames late;
        const double frame_ms = app::AudioPacer::game_frame_ms;
        double now = 0, worst = 0;
        int shown = 0;
        for (int n = 0; n < 6000; ++n) {
            const double due = n * frame_ms;
            now += 1;   // the game's own work
            worst = std::max(worst, now - due);
            if (late.leave_out(static_cast<std::int64_t>((now - due) * 1e6), static_cast<std::int64_t>(frame_ms * 1e6))) continue;
            now = std::max(now, due);
            now = std::ceil(now * refresh / 1000 + 1e-9) * 1000 / refresh;   // the queue is full: until the display takes one
            ++shown;
        }
        CHECK(now < 6000 * frame_ms + 3 * frame_ms && worst < 4 * frame_ms);   // (without it 20 s behind at 50 Hz)
        CHECK(shown > 6000 * frame_ms / 1000 * std::min(refresh, 60.0) * 0.8);
    }
    {
        app::LateFrames late;
        int shown = 0;
        for (int n = 0; n < 50; ++n) shown += !late.leave_out(50'000'000, 16'640'000);
        CHECK(late.left_out() == 2 * app::LateFrames::most && shown == 50 - 2 * app::LateFrames::most);   // (it gains nothing: tried twice)
        CHECK(!late.leave_out(1'000'000'000, 16'640'000));   // (after a stall)
        CHECK(!late.leave_out(16'000'000, 16'640'000) && !late.leave_out(-1, 16'640'000));
    }
    // The game's own work takes too long, not the pictures: leaving them out gains nothing, and nearly all are shown.
    {
        app::LateFrames late;
        const double frame_ms = app::AudioPacer::game_frame_ms;
        double now = 0, from = 0;
        int shown = 0;
        for (int n = 0, first = 0; n < 6000; ++n) {
            now += frame_ms * 1.05;   // the work
            const double due = from + (n - first) * frame_ms;
            if (late.leave_out(static_cast<std::int64_t>((now - due) * 1e6), static_cast<std::int64_t>(frame_ms * 1e6))) continue;
            if (now - due > app::LateFrames::most_late * frame_ms) from = now, first = n;
            now = std::max(now, from + (n - first) * frame_ms) + 0.3;
            ++shown;
        }
        CHECK(shown > 6000 * 0.97);   // (it was three in ten)
    }
    // SDL opens a new default device with the old one held, for as long as that takes (a Bluetooth headset): the
    // sound's worker, and the game behind it, mustn't wait for it.
    {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        CHECK(SDL_Init(SDL_INIT_AUDIO));
        {
            app::AudioOutput sound;
            const std::vector<std::int16_t> frame_of_sound(2 * 931);
            const auto push_for = [&](Uint64 ms) {   // the longest push
                Uint64 longest = 0;
                for (const Uint64 end = SDL_GetTicks() + ms; SDL_GetTicks() < end; SDL_DelayPrecise(16'640'000)) {
                    const Uint64 from = SDL_GetTicks();
                    CHECK(sound.push(frame_of_sound));
                    longest = std::max(longest, SDL_GetTicks() - from);
                }
                return longest;
            };
            push_for(400);
            // (On a busy computer the queue takes longer to fill, and a device may be waited for until it plays.)
            for (int i = 0; i < 50 && sound.state() != app::AudioOutput::State::playing; ++i) push_for(100);
            CHECK(sound.state() == app::AudioOutput::State::playing);
            // (A second stream on the same device whose mix takes a second: SDL holds the device meanwhile.)
            static std::atomic<bool> held{false};
            SDL_AudioStream* other = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr, nullptr, nullptr);
            CHECK(other != nullptr);
            CHECK(SDL_SetAudioPostmixCallback(SDL_GetAudioStreamDevice(other), [](void*, const SDL_AudioSpec*, float*, int) {
                if (!held.exchange(true)) SDL_Delay(1000);
            }, nullptr));
            CHECK(SDL_ResumeAudioStreamDevice(other));
            const Uint64 longest = push_for(900);
            CHECK(held.load());
            if (longest > 200) {
                std::fprintf(stderr, "a push waited %d ms for a device that was held\n", static_cast<int>(longest));
                ++failures;
            }
            // Held just as the sound has run dry: refilling it doesn't wait either.
            push_for(1500);
            SDL_Delay(400);
            held = false;
            for (int i = 0; i < 400 && !held.load(); ++i) SDL_Delay(5);
            CHECK(held.load());
            if (const Uint64 dry = push_for(700); dry > 200) {
                std::fprintf(stderr, "a push waited %d ms for a device that was held as the sound ran dry\n", static_cast<int>(dry));
                ++failures;
            }
            CHECK(sound.state() == app::AudioOutput::State::playing);
            // What came meanwhile isn't played late.
            push_for(400);
            const std::string said = sound.diagnostics();
            const char* const label = "Audio last/peak queued source bytes: ";
            const std::size_t at = said.find(label);
            CHECK(at != std::string::npos);
            const int left = at == std::string::npos ? 0 : std::atoi(said.c_str() + at + std::strlen(label)) / 4;
            if (left > 931 * 12) {
                std::fprintf(stderr, "%d ms of sound queued after a device was held for a second\n", left * 1000 / 55930);
                ++failures;
            }
            SDL_DestroyAudioStream(other);
        }
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    }
    if (!SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Joystick* wheel = attach("Test wheel", SDL_JOYSTICK_TYPE_WHEEL, 1, 8);
    SDL_Joystick* pedals = attach("Test pedals", SDL_JOYSTICK_TYPE_THROTTLE, 3, 0);
    CHECK(wheel && pedals);
    SDL_SetJoystickVirtualAxis(pedals, 0, 32767);    // this pedal rests at the top of its axis
    SDL_SetJoystickVirtualAxis(pedals, 1, -32768);
    SDL_SetJoystickVirtualAxis(pedals, 2, -32768);

    // A missing haptic driver must not prevent steering. Where the driver
    // can initialise, Input must own its own balanced subsystem reference.
    const bool can_init_haptics = SDL_InitSubSystem(SDL_INIT_HAPTIC);
    if (can_init_haptics) SDL_QuitSubSystem(SDL_INIT_HAPTIC);
    auto owner = std::make_unique<app::Input>();   // closed before SDL_Quit
    app::Input& input = *owner;
    if (can_init_haptics) CHECK((SDL_WasInit(SDL_INIT_HAPTIC) & SDL_INIT_HAPTIC) != 0);
    sys2::Inputs in;
    frame(input, in);
    CHECK(input.devices().size() == 2);

    // "Find it": turning the wheel picks its axis.
    input.listen(app::Input::Listen::wheel);
    SDL_SetJoystickVirtualAxis(wheel, 0, 9000);
    frame(input, in);
    const auto heard = input.heard();
    CHECK(heard && heard->kind == app::Binding::Kind::axis && heard->index == 0 && heard->name == "Test wheel");
    if (!heard) return 1;
    input.listen(app::Input::Listen::button);
    SDL_Event stale{};
    stale.type = SDL_EVENT_JOYSTICK_BUTTON_DOWN;
    stale.jbutton.which = std::numeric_limits<SDL_JoystickID>::max();
    input.handle(stale);
    CHECK(!input.heard());
    stale.type = SDL_EVENT_KEY_DOWN;
    stale.key.scancode = SDL_SCANCODE_UNKNOWN;
    input.handle(stale);
    CHECK(!input.heard());
    input.stop_listening();

    // Steering with it: a wrapping axis a turn a cycle, 160 counts a turn. A quarter
    // turn right (half of the axis) over 20 frames is 40 counts on the dial.
    input.settings.steering = app::Steering::wheel;
    input.settings.wheel_axis = *heard;
    input.settings.wheel = {360, 160, false};
    input.configure();
    SDL_SetJoystickVirtualAxis(wheel, 0, 0);
    in.leta[0] = 0;
    frame(input, in);
    const std::uint8_t start = in.leta[0];
    for (int i = 1; i <= 20; ++i) {
        SDL_SetJoystickVirtualAxis(wheel, 0, static_cast<Sint16>(32767 * 0.5 * i / 20));
        frame(input, in);
    }
    // (39.998 counts: the axis's whole-number steps; the fraction is carried, not lost)
    const int moved = static_cast<std::uint8_t>(in.leta[0] - start);
    CHECK(moved == 39 || moved == 40);
    // Held still, it adds nothing.
    const std::uint8_t held_still = in.leta[0];
    frame(input, in);
    CHECK(in.leta[0] == held_still);

    // The wheel makes three turns in a single game frame, ending at its
    // initial axis position. Sampling only that position loses them.
    input.settings.wheel = {360, 160, false};
    SDL_SetJoystickVirtualAxis(wheel, 0, 0);
    frame(input, in);
    input.configure();
    for (int i = 1; i <= 48; ++i) {
        double axis = std::fmod(i / 8.0, 2.0);
        if (axis >= 1) axis -= 2;
        SDL_SetJoystickVirtualAxis(wheel, 0, static_cast<Sint16>(axis * (axis < 0 ? 32768 : 32767)));
        pump(input);   // several device reports, no cabinet frame yet
    }
    input.apply(in);
    CHECK(input.last_counts >= 479 && input.last_counts <= 480);
    frame(input, in);
    CHECK(input.last_counts == 0);

    // The controls on the screen: half a turn is half the cabinet's 160 counts, once; the gun and the gas while held.
    {
        const auto resting = in.in0;
        const auto foot_off = in.adc[1];
        input.set_touch({false, true, false, 1.0}, 0.5);
        frame(input, in);
        CHECK(input.last_counts == 80);
        CHECK(in.in0 != resting && in.adc[1] != foot_off);
        for (int i = 0; i < 30; ++i) frame(input, in);
        CHECK(input.last_counts == 0);
        input.set_touch({}, 0);
        for (int i = 0; i < 60; ++i) frame(input, in);
        CHECK(in.in0 == resting && in.adc[1] == foot_off);
    }

    // Calibration continues through the seam while paused; resuming must
    // not transfer any of those menu movements to the cabinet's dial.
    input.set_playing(false);
    input.begin_wheel_measurement();
    for (int i = 1; i <= 16; ++i) {
        double axis = std::fmod(i / 8.0, 2.0);
        if (axis >= 1) axis -= 2;
        SDL_SetJoystickVirtualAxis(wheel, 0, static_cast<Sint16>(axis * (axis < 0 ? 32768 : 32767)));
        pump(input);
    }
    input.apply(in);
    CHECK(std::abs(input.measured_wheel_travel() - 2.0) < 1e-6);
    CHECK(input.last_counts == 0);
    input.end_wheel_measurement();
    // Events already queued during the pause must be discarded on resume,
    // including a full turn that ends on the same reading.
    for (int i = 1; i <= 16; ++i) {
        double axis = std::fmod(i / 8.0, 2.0);
        if (axis >= 1) axis -= 2;
        SDL_SetJoystickVirtualAxis(wheel, 0, static_cast<Sint16>(axis * (axis < 0 ? 32768 : 32767)));
        SDL_UpdateJoysticks();   // queue reports, deliberately do not handle them yet
    }
    input.set_playing(true);
    frame(input, in);
    CHECK(input.last_counts == 0);
    input.settings.wheel = {360, 160, false};
    input.configure();
    CHECK(!input.devices().front().force_status.empty());

    // Setting up the pedal: the axis that moves furthest, its rest and floor.
    SDL_SetJoystickVirtualAxis(wheel, 0, 32767);
    frame(input, in);   // settle the wheel before taking the pedal's baseline
    input.listen(app::Input::Listen::pedal);
    frame(input, in);
    for (const Sint16 v : std::array<Sint16, 5>{16000, 0, -32768, 0, 32767}) {   // pressed to the floor and back up
        SDL_SetJoystickVirtualAxis(pedals, 0, v);
        frame(input, in);
    }
    // Releasing the pedal and nudging the wheel must not change which axis won.
    SDL_SetJoystickVirtualAxis(wheel, 0, 16000);
    frame(input, in);
    const auto& found = input.pedal_candidate();
    CHECK(found.kind == app::Binding::Kind::axis && found.index == 0 && found.name == "Test pedals");
    const auto [rest, far] = input.pedal_range();
    CHECK(rest > 0.99 && far < -0.99);
    input.settings.pedal_axis = found;
    input.settings.pedal.released = rest;
    input.settings.pedal.floored = far;
    input.stop_listening();
    SDL_SetJoystickVirtualAxis(wheel, 0, 32767);
    frame(input, in);
    CHECK(in.adc[1] == 0x3f);                     // released
    SDL_SetJoystickVirtualAxis(pedals, 0, -32768);
    frame(input, in);
    CHECK(in.adc[1] == 0);                        // floored

    // A wheel button bound to siren/start (APB IN0 bit 3, active low).
    input.listen(app::Input::Listen::button);
    SDL_SetJoystickVirtualButton(wheel, 3, true);
    frame(input, in);
    const auto button = input.heard();
    CHECK(button && button->kind == app::Binding::Kind::button && button->index == 3);
    if (button) input.settings.buttons[0] = *button;
    frame(input, in);
    CHECK((in.in0 & 0x0088) == 0x0080);   // siren low, the unused Paperboy pin stays high
    SDL_SetJoystickVirtualButton(wheel, 3, false);
    frame(input, in);
    CHECK((in.in0 & 0x0008) != 0);
    // Two identical controllers (one GUID): a button bound on them is read on either.
    {
        SDL_Joystick* twin_a = attach("Twin pad", SDL_JOYSTICK_TYPE_ARCADE_STICK, 0, 4);
        SDL_Joystick* twin_b = attach("Twin pad", SDL_JOYSTICK_TYPE_ARCADE_STICK, 0, 4);
        CHECK(twin_a && twin_b);
        frame(input, in);
        std::string twin_guid;
        int twins = 0;
        for (const auto& d : input.devices())
            if (d.name == "Twin pad") twin_guid = d.guid, ++twins;
        CHECK(twins == 2);
        // (Button 4: no gamepad button APB has its own use for, were SDL to map the pads as gamepads.)
        input.settings.buttons[2] = app::Binding{app::Binding::Kind::button, twin_guid, "Twin pad", 3, 0};
        SDL_SetJoystickVirtualButton(twin_b, 3, true);
        frame(input, in);
        CHECK((in.in0 & 0x0008) == 0);   // siren (alternate) from the second of the two
        SDL_SetJoystickVirtualButton(twin_b, 3, false);
        frame(input, in);
        CHECK((in.in0 & 0x0008) != 0);
        input.settings.buttons[2] = {};
        // A raw arcade stick's button bound to steer right turns the dial right, as the Right key does;
        // to steer left, left; and the DIP switches set in the Game page reach the board's inputs.
        input.settings.drive[static_cast<std::size_t>(app::Drive::steer_right)] = app::Binding{app::Binding::Kind::button, twin_guid, "Twin pad", 2, 0};
        input.settings.drive[static_cast<std::size_t>(app::Drive::steer_left)] = app::Binding{app::Binding::Kind::button, twin_guid, "Twin pad", 1, 0};
        input.settings.dsw1 = 0x2c;
        const std::uint8_t dial_before = in.leta[0];
        SDL_SetJoystickVirtualButton(twin_a, 2, true);
        for (int i = 0; i < 4; ++i) frame(input, in);
        CHECK(static_cast<std::int8_t>(in.leta[0] - dial_before) > 0 && in.dsw1 == 0x2c);
        SDL_SetJoystickVirtualButton(twin_a, 2, false);
        frame(input, in);
        const std::uint8_t dial_right = in.leta[0];
        SDL_SetJoystickVirtualButton(twin_a, 1, true);
        for (int i = 0; i < 4; ++i) frame(input, in);
        CHECK(static_cast<std::int8_t>(in.leta[0] - dial_right) < 0);
        SDL_SetJoystickVirtualButton(twin_a, 1, false);
        input.settings.drive = {};
        input.settings.dsw1 = 0;
        const SDL_JoystickID ids[2] = {SDL_GetJoystickID(twin_a), SDL_GetJoystickID(twin_b)};
        SDL_CloseJoystick(twin_a);
        SDL_CloseJoystick(twin_b);
        for (const SDL_JoystickID id : ids) SDL_DetachVirtualJoystick(id);
        frame(input, in);
    }
    // An axis bound as fire (a pedal's second axis, pushed up): pressed past half its travel,
    // held while it dips a little below, let go below a third, and not pressed again just under half.
    input.settings.buttons[1] = app::Binding{app::Binding::Kind::axis, input.settings.pedal_axis.device, "Test pedals", 1, 1};
    const auto fire_at = [&](double travel) {
        SDL_SetJoystickVirtualAxis(pedals, 1, static_cast<Sint16>(32767 * travel));
        frame(input, in);
        return (in.in0 & 0x0002) == 0;
    };
    CHECK(!fire_at(0.45));
    CHECK(fire_at(0.6));
    CHECK(fire_at(0.45) && fire_at(0.4));
    CHECK(!fire_at(0.3));
    CHECK(!fire_at(0.45));
    CHECK(fire_at(0.55));
    CHECK(!fire_at(0));
    input.settings.buttons[1] = {};

    // The settings file keeps all of it.
    const auto path = (std::filesystem::temp_directory_path() / (std::to_string(std::random_device{}()) + "-apb_input_test.ini")).string();
    input.settings.display = {gfx::Scaling::stretch, false, gfx::Effect::crt, 0.25f, 0.75f, false, true, true, "Monitor = 2", "Some GPU"};
    input.settings.display.performance_overlay = true;
    input.settings.sound.volume = 35;
    input.settings.display.low_latency = false;
    input.settings.display.variable_refresh = true;
    input.settings.sound.device = "Speakers (Some Device)";
    input.settings.rom_dir = "D:\\APB Arcade Project";
    input.settings.pause_unfocused = false;   // (the Game page's "Pause while another window is in front")
    input.settings.dsw0 = 0xe0;   // free play
    input.settings.dsw1 = 0x38;   // easiest
    input.settings.drive[static_cast<std::size_t>(app::Drive::gas)] = app::Binding{app::Binding::Kind::key, {}, {}, SDL_SCANCODE_W, 0};
    input.settings.moza_angle = true;
    input.settings.moza_sdk = "D:\\Wheel tools\\MOZA_SDK.dll";
    CHECK(input.settings.save(path));
    const auto original_locale = std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    CHECK(input.settings.text().find("crt_scanlines = 0.25\n") != std::string::npos);
    std::locale::global(original_locale);
    app::Settings loaded;
    CHECK(loaded.load(path));
    CHECK(loaded.steering == app::Steering::wheel && loaded.wheel_axis.text() == input.settings.wheel_axis.text());
    CHECK(loaded.wheel_axis.name == "Test wheel");
    CHECK(loaded.moza_angle && loaded.moza_sdk == input.settings.moza_sdk);
    CHECK(loaded.pedal_axis.text() == input.settings.pedal_axis.text() && std::abs(loaded.pedal.floored - far) < 1e-6);
    CHECK(loaded.buttons[0].text() == input.settings.buttons[0].text());
    CHECK(loaded.display.scaling == gfx::Scaling::stretch && !loaded.display.smooth && !loaded.display.vsync && loaded.display.fullscreen);
    CHECK(loaded.display.match_display);
    CHECK(loaded.display.performance_overlay && loaded.sound.volume == 35 && app::Settings{}.sound.volume == 100);
    CHECK(!loaded.display.low_latency && loaded.display.variable_refresh);
    CHECK(loaded.sound.device == "Speakers (Some Device)" && app::Settings{}.sound.device.empty());
    CHECK(app::Settings{}.display.smooth && app::Settings{}.display.low_latency && !app::Settings{}.display.variable_refresh);
    CHECK(loaded.rom_dir == "D:\\APB Arcade Project");
    CHECK(!loaded.pause_unfocused && app::Settings{}.pause_unfocused);
    CHECK(loaded.dsw0 == 0xe0 && loaded.dsw1 == 0x38 && app::Settings{}.dsw0 == 0 && app::Settings{}.dsw1 == 0);
    CHECK(loaded.drive[static_cast<std::size_t>(app::Drive::gas)].text() == "key:" + std::to_string(static_cast<int>(SDL_SCANCODE_W)));
    // The stick's settings; a file from before them, with the old stick_counts = 6, gets the new defaults.
    CHECK(loaded.stick_speed == input.settings.stick_speed && loaded.stick_curve == input.settings.stick_curve);
    {
        std::ofstream old_file(path, std::ios::trunc);
        old_file << "stick_counts = 6\n";
    }
    // Windows text editors/PowerShell may prepend a UTF-8 BOM.
    {
        const auto bom_path = path + ".bom";
        { std::ofstream out(bom_path, std::ios::binary); out << "\xef\xbb\xbf" "volume = 27\r\n"; }
        app::Settings bom;
        CHECK(bom.load(bom_path) && bom.sound.volume == 27);
        std::filesystem::remove(bom_path);
    }
    // Saved by an editor as UTF-16 (little- or big-endian, with its mark), or with old Mac line
    // ends (CR alone): read as the settings they are, not as one line or as nothing.
    {
        const auto wide_path = path + ".utf16";
        const std::string ascii = "volume = 41\r\nrom_dir = D:\\ROMs \xc3\xa9t\xc3\xa9\r\nvsync = 0\r\n";
        std::string le = "\xFF\xFE", be = "\xFE\xFF";
        // (as UTF-16: the two accented e's are U+00E9)
        for (std::size_t i = 0; i < ascii.size(); ++i) {
            if (ascii[i] == '\xc3') { le += "\xE9"; le += '\0'; be += '\0'; be += "\xE9"; ++i; continue; }
            le += ascii[i], le += '\0', be += '\0', be += ascii[i];
        }
        for (const std::string& bytes : {le, be}) {
            { std::ofstream out(wide_path, std::ios::binary); out << bytes; }
            app::Settings wide;
            CHECK(wide.load(wide_path) && wide.sound.volume == 41 && !wide.display.vsync && !wide.keep_file);
            CHECK(wide.rom_dir == "D:\\ROMs \xc3\xa9t\xc3\xa9");
        }
        { std::ofstream out(wide_path, std::ios::binary); out << "volume = 42\rvsync = 0\rfullscreen = 1\r"; }
        app::Settings old_mac;
        CHECK(old_mac.load(wide_path) && old_mac.sound.volume == 42 && !old_mac.display.vsync && old_mac.display.fullscreen);
        std::filesystem::remove(wide_path);
    }
    // Another file of the player's (gamecontrollerdb.txt), by its mark.
    CHECK(app::text_as_utf8(std::string("\xFF\xFE" "a\0\xE9\0", 6)) == "a\xC3\xA9" && app::text_as_utf8("\xEF\xBB\xBF" "a") == "a" && app::text_as_utf8("a") == "a");
    // A settings file that is there but can't be read (here a folder in its place; for a player,
    // a file held by a sync client or a cloud copy not downloaded): the defaults are used, and the
    // file is never replaced with them. One that isn't there at all is written as usual.
    {
        const auto locked = std::filesystem::temp_directory_path() / (std::to_string(std::random_device{}()) + "-apb_input_test_locked.ini");
        std::filesystem::remove_all(locked);
        std::filesystem::create_directories(locked);
        app::Settings unreadable;
        CHECK(!unreadable.load(locked.string()) && unreadable.keep_file);
        CHECK(!unreadable.save(locked.string()) && std::filesystem::is_directory(locked));
        std::filesystem::remove_all(locked);
        app::Settings missing;
        CHECK(!missing.load(locked.string()) && !missing.keep_file);
        CHECK(missing.save(locked.string()) && std::filesystem::is_regular_file(locked));
        std::filesystem::remove(locked);
    }
    // A newer version's settings, which this one doesn't read, are written back as they were;
    // the names older versions wrote and this one leaves behind are not.
    {
        const auto newer_path = path + ".newer";
        { std::ofstream out(newer_path, std::ios::binary); out << "volume = 44\nhdr_brightness = 300\nstick_counts = 6\nFuture_Thing = On\n"; }
        app::Settings newer;
        CHECK(newer.load(newer_path) && newer.sound.volume == 44 && newer.other_lines.size() == 2);
        newer.sound.volume = 45;
        CHECK(newer.save(newer_path));
        app::Settings again;
        CHECK(again.load(newer_path) && again.sound.volume == 45 && again.other_lines == newer.other_lines);
        const std::string written = again.text();
        CHECK(written.find("hdr_brightness = 300\n") != std::string::npos && written.find("future_thing = On\n") != std::string::npos);
        CHECK(written.find("stick_counts") == std::string::npos && app::Settings{}.text().find("Not read") == std::string::npos);
        std::filesystem::remove(newer_path);
    }
    // A hand edit's case and words: names and choices in any case, on and off as words.
    {
        const auto edit_path = path + ".edit";
        { std::ofstream out(edit_path, std::ios::binary); out << "VSync = Off\nFullScreen = TRUE\nSmooth = no\nScaling = Fit\n"
                                                                 "Effect = CRT\nSteering = Mouse\nmatch_display = yes\nwheel_invert = on\n"
                                                                 "Monitor = My Display\nvolume = 40\n"; }
        app::Settings edited;
        CHECK(edited.load(edit_path));
        CHECK(!edited.display.vsync && edited.display.fullscreen && !edited.display.smooth && edited.display.match_display);
        CHECK(edited.display.scaling == gfx::Scaling::fit && edited.display.effect == gfx::Effect::crt);
        CHECK(edited.steering == app::Steering::mouse && edited.wheel.invert && edited.sound.volume == 40);
        CHECK(edited.display.monitor == "My Display");   // (a name stays as written)
        CHECK(edited.display.window_width == 0 && edited.display.window_height == 0);
        std::filesystem::remove(edit_path);
    }
    // The window's size, kept only as a pair.
    {
        app::Settings sized;
        sized.display.window_width = 500;
        sized.display.window_height = 700;
        CHECK(sized.text().find("window_width = 500\nwindow_height = 700\n") != std::string::npos);
        CHECK(app::Settings{}.text().find("window_width") == std::string::npos);
        const auto size_path = path + ".size";
        CHECK(sized.save(size_path));
        app::Settings reloaded;
        CHECK(reloaded.load(size_path) && reloaded.display.window_width == 500 && reloaded.display.window_height == 700);
        { std::ofstream out(size_path, std::ios::binary); out << "window_width = 500\n"; }
        CHECK(reloaded.load(size_path) && reloaded.display.window_width == 0 && reloaded.display.window_height == 0);
        std::filesystem::remove(size_path);
    }
    // A built-in key bound in the menu to another control is that control's alone.
    {
        app::ControlSettings c;
        CHECK(app::built_in_key(c, SDL_SCANCODE_LCTRL, 0) && app::built_in_key(c, SDL_SCANCODE_UP));
        c.buttons[1] = app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_LCTRL));   // Left Ctrl: fire
        c.buttons[3] = app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_UP));      // Up: a coin
        CHECK(!app::built_in_key(c, SDL_SCANCODE_LCTRL, 0) && app::built_in_key(c, SDL_SCANCODE_LCTRL, 1));
        CHECK(!app::built_in_key(c, SDL_SCANCODE_UP) && app::built_in_key(c, SDL_SCANCODE_Z, 0));
    }
    app::Settings from_old;
    CHECK(from_old.load(path) && from_old.stick_speed == 3 && from_old.stick_curve == 2);
    // A damaged or hand-edited settings file must never supply invalid
    // scancodes or non-finite values to the controls' arithmetic.
    for (const char* bad : {"key:-1", "key:999999", "key:2147483648", "key:nan", "key:4junk", "key:4.5",
                            "button:device:-1", "button::0", "axis:device:0:2", "hat:device:0:0"}) {
        CHECK(app::Binding::parse(bad).empty());
    }
    CHECK(app::Binding::parse("key:4").index == 4);
    // Keys by the keyboard layout's names (SDL's US one here, with no window): the settings
    // keep the scancode, where the key sits.
    CHECK(app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_LCTRL)).describe() == "Key Left Ctrl");
    CHECK(app::key_label(SDL_SCANCODE_Z) == "Z" && app::key_label(SDL_SCANCODE_SPACE) == "Space");
    CHECK(app::key_label(-1) == "scancode -1" && app::key_label(SDL_SCANCODE_COUNT) == "scancode " + std::to_string(SDL_SCANCODE_COUNT));
    // The program's own keys can't be bound: F9 among them (a capture for a report).
    CHECK(app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_F9)).empty());
    CHECK(app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_F11)).empty());
    CHECK(app::Binding::parse("axis:device:0:-1").value == -1);
    CHECK(app::Binding::parse("hat:device:0:8").value == SDL_HAT_LEFT);
    CHECK(app::Binding::parse("axis:device:0:0:extra").empty());
    CHECK(app::Binding::parse("button:device:2147483647").describe() == "Button 2147483648");
    {
        const std::string upper = "0300ABCD123456789ABCDEF012345678";
        const std::string lower = "0300abcd123456789abcdef012345678";
        const auto profile_path = path + ".profile";
        {
            std::ofstream out(profile_path);
            out << "wheel_axis = button:" << upper << ":0\npedal_axis = axis:" << upper << ":0:1\n"
                << "mouse_counts = 0,125\nprofile." << upper << ".steering = wheel\n"
                << "profile." << lower << ".wheel_axis = axis:" << upper << ":0:0\npedal_released = -0x1p-1\n";
        }
        app::Settings recovered;
        CHECK(recovered.load(profile_path));
        CHECK(recovered.wheel_axis.empty() && recovered.pedal_axis.empty());
        CHECK(recovered.mouse_counts == 0.125);
        CHECK(recovered.pedal.released == -0.5);
        CHECK(recovered.select_profile(lower) && recovered.wheel_axis.device == lower);
        std::filesystem::remove(profile_path);
    }
    CHECK(input.read({app::Binding::Kind::key, {}, {}, -1, 0}) == 0);
    CHECK(input.read({app::Binding::Kind::key, {}, {}, SDL_SCANCODE_COUNT, 0}) == 0);
    {
        std::ofstream damaged(path, std::ios::trunc);
        damaged << "wheel_rotation = nan\nwheel_counts_per_turn = inf\nwheel_edge = 0.9junk\n"
                   "mouse_counts = 1e9999\nstick_speed = 5junk\nstick_curve = nan\nfriction = nan\n"
                   "pedal_released = -inf\npedal_floored = nan\ncrt_scanlines = nan\ncrt_mask = inf\n"
                   "button1 = key:-1\n";
    }
    {
        // A wheel set up for limited rotation by an older version (a G920 at 900 degrees): no
        // longer supported, so steering goes back to the keys and gamepad, the angle to the default.
        const auto old_path = (std::filesystem::temp_directory_path() / (std::to_string(std::random_device{}()) + "-apb_input_test_limited.ini")).string();
        {
            std::ofstream old(old_path, std::ios::trunc);
            old << "steering = wheel\nwheel_axis = axis:0300abcd:0:0\nwheel_rotation = 900\nwheel_edge = 0.92\n"
                   "wheel_edge_rate = 6\nwheel_invert = 0\nwheel_wrap = 0\nmoza_angle = 0\n";
        }
        app::Settings limited;
        CHECK(limited.load(old_path));
        CHECK(limited.steering == app::Steering::keys_and_pad && limited.wheel.rotation == app::Settings{}.wheel.rotation);
        {
            std::ofstream old(old_path, std::ios::trunc);   // the same, set up as a wrapping axis: kept
            old << "steering = wheel\nwheel_axis = axis:0300abcd:0:0\nwheel_rotation = 720\nwheel_edge = 0.92\n"
                   "wheel_edge_rate = 6\nwheel_invert = 0\nwheel_wrap = 1\nmoza_angle = 0\n";
        }
        app::Settings wrapping;
        CHECK(wrapping.load(old_path));
        CHECK(wrapping.steering == app::Steering::wheel && wrapping.wheel.rotation == 720);
        std::filesystem::remove(old_path);
    }
    app::Settings recovered;
    const app::Settings defaults;
    CHECK(recovered.load(path));
    CHECK(recovered.buttons[0].empty());
    CHECK(recovered.wheel.rotation == defaults.wheel.rotation);
    CHECK(recovered.wheel.counts_per_turn == defaults.wheel.counts_per_turn);
    CHECK(recovered.mouse_counts == defaults.mouse_counts && recovered.stick_speed == defaults.stick_speed);
    CHECK(recovered.stick_curve == defaults.stick_curve && recovered.friction == defaults.friction);
    CHECK(recovered.pedal.released == defaults.pedal.released && recovered.pedal.floored == defaults.pedal.floored);
    CHECK(recovered.display.scanlines == defaults.display.scanlines && recovered.display.mask == defaults.display.mask);
    CHECK(loaded.display.monitor == "Monitor = 2" && loaded.display.gpu == "Some GPU");
    CHECK(loaded.display.effect == gfx::Effect::crt && loaded.display.scanlines == 0.25f && loaded.display.mask == 0.75f);
    CHECK(app::Settings{}.display.scaling == gfx::Scaling::integer && app::Settings{}.display.vsync);
    // Matching the display: 60.00 Hz is 0.16% from the game's 60.1, so it locks
    // once a refresh; 120 and 240 Hz twice and 4 times; 59.94 still locks;
    // 50, 75, 144 and 165 Hz don't (the exact speed is kept); unknown neither.
    CHECK(app::repeats_for(60.0) == 1 && app::repeats_for(59.94) == 1 && app::repeats_for(60.1) == 1);
    CHECK(app::repeats_for(120.0) == 2 && app::repeats_for(180.0) == 3 && app::repeats_for(240.0) == 4);
    CHECK(app::repeats_for(50.0) == 0 && app::repeats_for(75.0) == 0 && app::repeats_for(144.0) == 0 && app::repeats_for(165.0) == 0);
    CHECK(app::repeats_for(0.0) == 0 && app::repeats_for(300.0) == 0);
    CHECK(app::Settings{}.display.match_display == false);
    std::filesystem::remove(path);

    // While the menu is open, the cabinet's controls rest.
    input.playing = false;
    SDL_SetJoystickVirtualButton(wheel, 3, true);
    frame(input, in);
    CHECK((in.in0 & 0x0008) != 0 && in.adc[1] == 0x3f);

    // A gamepad plugged in while running (an Xbox controller, say), with the
    // default settings: A is siren/start, Back a coin, the right trigger the
    // gas, the left stick the steering, with nothing set up.
    input.settings = app::Settings{};
    input.configure();
    input.playing = true;
    SDL_Joystick* pad = attach("Test gamepad", SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT, SDL_GAMEPAD_BUTTON_COUNT);
    CHECK(pad != nullptr);
    frame(input, in);
    CHECK(input.devices().size() == 3 && input.devices().back().gamepad != nullptr);
    frame(input, in);
    CHECK((in.in0 & 0x0008) != 0 && (in.in1 & 0x40) != 0);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, true);
    // Back is a coin from its third frame held (Back + Start is the menu's).
    frame(input, in);
    CHECK((in.in0 & 0x008a) == 0x0082 && (in.in1 & 0x40) != 0);
    frame(input, in);
    CHECK((in.in1 & 0x40) != 0);
    frame(input, in);
    CHECK((in.in0 & 0x008a) == 0x0082 && (in.in1 & 0x40) == 0);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, false);
    frame(input, in);
    CHECK((in.in1 & 0x40) != 0);
    // Back with Start (the settings menu): no coin, however long it's held.
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, true);
    frame(input, in);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, true);
    for (int i = 0; i < 5; ++i) {
        frame(input, in);
        CHECK((in.in1 & 0x40) != 0);
    }
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, false);
    frame(input, in);
    CHECK((in.in1 & 0x40) != 0);   // still held from the menu's press: not a coin until let go
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, false);
    frame(input, in);
    // Start alone is siren/start, from its third frame held.
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, true);
    frame(input, in);
    CHECK((in.in0 & 0x0008) != 0);
    frame(input, in);
    frame(input, in);
    CHECK((in.in0 & 0x008a) == 0x0082 && (in.in1 & 0x40) != 0);
    // Back joining it makes the pair the menu's: neither counts, in either
    // order of letting go, until both are up.
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, true);
    for (int i = 0; i < 5; ++i) {
        frame(input, in);
        CHECK((in.in0 & 0x0008) != 0 && (in.in1 & 0x40) != 0);
    }
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, false);
    for (int i = 0; i < 5; ++i) {
        frame(input, in);
        CHECK((in.in0 & 0x0008) != 0 && (in.in1 & 0x40) != 0);
    }
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, false);
    frame(input, in);
    // A Start that closed the menu (the game resuming with it held) doesn't
    // start a game; the next press does.
    input.playing = false;
    frame(input, in);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, true);
    frame(input, in);
    input.playing = true;
    for (int i = 0; i < 6; ++i) {
        frame(input, in);
        CHECK((in.in0 & 0x0008) != 0);
    }
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, false);
    frame(input, in);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, true);
    for (int i = 0; i < 3; ++i) frame(input, in);
    CHECK((in.in0 & 0x0008) == 0);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_START, false);
    frame(input, in);
    CHECK((in.in0 & 0x0008) != 0);
    // An independent pad can press Start while the first pad inserts a coin.
    SDL_Joystick* alternate = attach("Alternate gamepad", SDL_JOYSTICK_TYPE_GAMEPAD, SDL_GAMEPAD_AXIS_COUNT, SDL_GAMEPAD_BUTTON_COUNT);
    CHECK(alternate);
    if (alternate) {
        frame(input, in);
        SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, true);
        SDL_SetJoystickVirtualButton(alternate, SDL_GAMEPAD_BUTTON_START, true);
        for (int i = 0; i < 4; ++i) frame(input, in);
        CHECK((in.in0 & 0x0008) == 0 && (in.in1 & 0x40) == 0);
        SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, false);
        SDL_DetachVirtualJoystick(SDL_GetJoystickID(alternate));
        SDL_CloseJoystick(alternate);
        frame(input, in);
    }
    input.set_playing(false);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, true);
    frame(input, in);
    input.set_playing(true);
    for (int i = 0; i < 4; ++i) frame(input, in);
    CHECK((in.in1 & 0x40) != 0);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_BACK, false);
    frame(input, in);
    // B fires on APB's bit 1; X remains the alternate siren on bit 3.
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_EAST, true);
    frame(input, in);
    CHECK((in.in0 & 0x008a) == 0x0088);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_EAST, false);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_WEST, true);
    frame(input, in);
    CHECK((in.in0 & 0x008a) == 0x0082);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_WEST, false);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    const std::uint8_t dial = in.leta[0];
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK((in.in0 & 0x0008) != 0 && in.adc[1] == 0);   // the gas floored (APB's ADC reads 0 there)
    CHECK(static_cast<std::uint8_t>(in.leta[0] - dial) == 30);   // turning right: 3 counts a frame, fully over
    // Half way over: (0.5 - 0.15) / 0.85 squared, 17% of full speed: 5 counts in 10 frames, not 15.
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 16384);
    frame(input, in);
    const std::uint8_t half = in.leta[0];
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(static_cast<std::uint8_t>(in.leta[0] - half) >= 4 && static_cast<std::uint8_t>(in.leta[0] - half) <= 6);
    // Inside the dead zone: still.
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 4000);
    frame(input, in);
    const std::uint8_t still = in.leta[0];
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(in.leta[0] == still);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 0);
    // (A virtual pad's trigger is a whole axis: it rests at -32768.)
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(in.adc[1] == 0x3f);
    // The d-pad is the arrow keys: left and right steer at 60% of the full
    // speed (1.8 counts a frame), up is the gas.
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    const std::uint8_t before_dpad = in.leta[0];
    for (int i = 0; i < 10; ++i) frame(input, in);
    // (17 or 18: a fraction of a count is still owed to the right from the stick, above.)
    const auto dpad_counts = static_cast<std::uint8_t>(before_dpad - in.leta[0]);
    CHECK((dpad_counts == 17 || dpad_counts == 18) && in.adc[1] == 0);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT, false);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP, false);
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(in.adc[1] == 0x3f);
    // One of its triggers bound as the pedal: that trigger is the pedal, the
    // default trigger rests, and the stick and buttons go on working.
    const std::string pad_guid = input.devices().back().guid;
    input.settings.pedal_axis = app::Binding{app::Binding::Kind::axis, pad_guid, "Test gamepad", SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0};
    input.settings.pedal.released = -1;
    input.settings.pedal.floored = 1;
    input.configure();
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, true);
    frame(input, in);
    const std::uint8_t pedal_bound = in.leta[0];
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(in.adc[1] == 0x3f && (in.in0 & 0x0008) == 0);
    CHECK(static_cast<std::uint8_t>(in.leta[0] - pedal_bound) == 30);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
    frame(input, in);
    CHECK(in.adc[1] == 0);
    input.settings.pedal_axis.index = SDL_GAMEPAD_AXIS_COUNT + 10;
    input.configure();
    // An outdated pedal assignment must leave the stock trigger usable.
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(in.adc[1] == 0);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    // The same device bound as the wheel (SDL knows some wheels as gamepads):
    // its stick no longer steers a second time, but its buttons still work.
    input.settings.pedal_axis = {};
    input.settings.steering = app::Steering::wheel;
    input.settings.wheel_axis = app::Binding{app::Binding::Kind::axis, pad_guid, "Test gamepad", SDL_GAMEPAD_AXIS_RIGHTX, 0};
    input.configure();
    frame(input, in);
    const std::uint8_t wheel_bound = in.leta[0];
    for (int i = 0; i < 10; ++i) frame(input, in);
    CHECK(in.leta[0] == wheel_bound && (in.in0 & 0x0008) == 0);
    SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_LEFTX, 0);
    input.settings = app::Settings{};
    input.configure();
    frame(input, in);
    SDL_DetachVirtualJoystick(SDL_GetJoystickID(pad));
    SDL_CloseJoystick(pad);
    frame(input, in);
    CHECK(input.devices().size() == 2);
    {
        SDL_Joystick* first = attach("Duplicate wheel", SDL_JOYSTICK_TYPE_WHEEL, 1, 0);
        SDL_Joystick* second = attach("Duplicate wheel", SDL_JOYSTICK_TYPE_WHEEL, 1, 0);
        CHECK(first && second);
        if (first && second) {
            SDL_SetJoystickVirtualAxis(second, 0, 16384);
            frame(input, in);
            const auto& devices = input.devices();
            CHECK(devices.size() == 4 && devices[2].guid == devices[3].guid);
            const std::string guid = devices.back().guid;
            input.settings.steering = app::Steering::wheel;
            input.settings.wheel_axis = {app::Binding::Kind::axis, guid, "Duplicate wheel", 0, 0};
            input.configure();
            frame(input, in);
            CHECK(std::ranges::count_if(input.devices(), [&](const auto& device) {
                return device.guid == guid && !device.force_status.empty();
            }) == 1);
            SDL_DetachVirtualJoystick(SDL_GetJoystickID(first));
            SDL_CloseJoystick(first);
            first = nullptr;
            frame(input, in);
            CHECK(input.last_counts == 0);
            SDL_SetJoystickVirtualAxis(second, 0, 24576);
            frame(input, in);
            CHECK(input.last_counts == 20);
        }
        for (SDL_Joystick* duplicate : {first, second}) if (duplicate) {
            SDL_DetachVirtualJoystick(SDL_GetJoystickID(duplicate));
            SDL_CloseJoystick(duplicate);
        }
        input.settings = app::Settings{};
        input.configure();
        frame(input, in);
    }
    {
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        input.settings.steering = app::Steering::mouse;
        input.configure();
        motion.motion.xrel = std::numeric_limits<float>::quiet_NaN();
        input.handle(motion);
        motion.motion.xrel = 4;
        input.handle(motion);
        frame(input, in);
        CHECK(input.last_counts == 1);
        motion.motion.xrel = std::numeric_limits<float>::max();
        input.handle(motion);
        frame(input, in);
        CHECK(input.last_counts == std::numeric_limits<int>::max());
        frame(input, in);
        CHECK(input.last_counts == 0);
        input.settings.steering = app::Steering::keys_and_pad;
        input.configure();
    }

#ifdef SDL_PLATFORM_WINDOWS
    // Exercise the official SDK's Win64 export names on a test DLL, with
    // no proprietary files or physical wheel in CI.
    CHECK(argc == 2);
    if (argc == 2) {
        SDL_SharedObject* mock = SDL_LoadObject(argv[1]);
        CHECK(mock != nullptr);
        if (mock) {
            const auto set_angle = reinterpret_cast<void (*)(float)>(SDL_LoadFunction(mock, "mock_set_angle"));
            const auto set_error = reinterpret_cast<void (*)(int)>(SDL_LoadFunction(mock, "mock_set_error"));
            const auto installs = reinterpret_cast<int (*)()>(SDL_LoadFunction(mock, "mock_installs"));
            const auto removes = reinterpret_cast<int (*)()>(SDL_LoadFunction(mock, "mock_removes"));
            CHECK(set_angle && set_error && installs && removes);
            if (set_angle && set_error && installs && removes) {
                input.settings.steering = app::Steering::wheel;
                input.settings.wheel_axis = *heard;
                input.settings.moza_angle = true;
                input.settings.moza_sdk = argv[1];
                set_angle(72000);
                input.configure();
                frame(input, in);
                if (installs() != 1 || input.last_counts != 0)
                    std::fprintf(stderr, "MOZA mock connection: %s; installs=%d, counts=%d\n", input.moza_status().c_str(), installs(), input.last_counts);
                CHECK(installs() == 1 && input.last_counts == 0);
                set_angle(72360);
                frame(input, in);
                CHECK(input.moza_degrees() == 72360 && input.last_counts == 160);
                set_error(5);   // lost intermediate packets, current absolute angle is valid
                set_angle(72720);
                frame(input, in);
                CHECK(input.moza_degrees() == 72720 && input.last_counts == 160);
                set_error(2);   // disconnected: never reuse an old reading
                frame(input, in);
                CHECK(!input.moza_degrees() && input.last_counts == 0);
                set_error(0);
                set_angle(-72000);
                frame(input, in);
                CHECK(input.last_counts == 0);   // reconnect rebases
                set_angle(-71640);
                frame(input, in);
                CHECK(input.last_counts == 160);
                set_angle(std::numeric_limits<float>::quiet_NaN());
                frame(input, in);
                CHECK(!input.moza_degrees() && input.last_counts == 0);
                input.settings.moza_angle = false;
                input.configure();
                CHECK(removes() == 1);
            }
            SDL_UnloadObject(mock);
        }
    }
#else
    app::MozaAngle unavailable;
    CHECK(!unavailable.open("MOZA_SDK.dll") && !unavailable.read());
#endif

    // Disconnect and reconnect the same wheel between cabinet frames.
    // The new position must not be interpreted as a steering movement.
    input.settings = app::Settings{};
    input.settings.steering = app::Steering::wheel;
    input.settings.wheel_axis = *heard;
    input.configure();
    SDL_SetJoystickVirtualAxis(wheel, 0, 16000);
    frame(input, in);
    SDL_DetachVirtualJoystick(SDL_GetJoystickID(wheel));
    SDL_CloseJoystick(wheel);
    pump(input);
    wheel = attach("Test wheel", SDL_JOYSTICK_TYPE_WHEEL, 1, 8);
    CHECK(wheel != nullptr);
    SDL_SetJoystickVirtualAxis(wheel, 0, -16000);
    frame(input, in);
    CHECK(input.devices().size() == 2);
    CHECK(input.last_counts == 0);

    // Keep independent setups for two wheel GUIDs, including separate
    // pedals/buttons; loading a wheel never changes display or ROM settings.
    input.settings = app::Settings{};
    input.settings.steering = app::Steering::wheel;
    input.settings.wheel_axis = *heard;
    input.settings.wheel.rotation = 720;
    input.settings.friction = 17;
    input.configure();
    const std::string first_guid = input.settings.wheel_axis.device;
    SDL_Joystick* other = attach("Another wheel", SDL_JOYSTICK_TYPE_WHEEL, 2, 8);
    CHECK(other != nullptr);
    pump(input);
    std::string other_guid;
    for (const auto& d : input.devices()) if (d.id == SDL_GetJoystickID(other)) other_guid = d.guid;
    CHECK(first_guid != other_guid && other_guid.size() == 32);
    input.settings.wheel_axis.device = other_guid;
    input.settings.wheel.rotation = 360;
    input.settings.friction = 31;
    input.settings.pedal_axis.device = other_guid;
    input.settings.pedal_axis.kind = app::Binding::Kind::axis;
    input.settings.pedal_axis.index = 1;
    input.configure();
    CHECK(input.settings.profiles.size() == 2);
    input.settings.display.mask = 0.42f;
    input.settings.rom_dir = "shared-ROM-folder";
    CHECK(input.settings.save(path));
    app::Settings restored;
    CHECK(restored.load(path) && restored.profiles.size() == 2);
    CHECK(restored.select_profile(first_guid));
    CHECK(restored.wheel.rotation == 720 && restored.friction == 17);
    CHECK(restored.display.mask == 0.42f && restored.rom_dir == "shared-ROM-folder");
    CHECK(restored.select_profile(other_guid));
    CHECK(restored.wheel.rotation == 360 && restored.friction == 31 && restored.pedal_axis.device == other_guid);
    input.settings.wheel_axis.device = first_guid;
    input.configure();
    CHECK(input.settings.wheel.rotation == 720 && input.settings.friction == 17);
    // Losing focus releases controls; returning rebases motion. Opening a
    // menu while unfocused must not accidentally reactivate the controls.
    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    input.handle(focus);
    CHECK(!input.playing && !input.focused());
    SDL_SetJoystickVirtualAxis(wheel, 0, 30000);
    frame(input, in);
    CHECK(input.last_counts == 0 && in.adc[1] == 63);
    input.set_playing(false);
    focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    input.handle(focus);
    CHECK(!input.playing && input.focused());
    input.set_playing(true);
    frame(input, in);
    CHECK(input.last_counts == 0);
    // Disconnecting the selected wheel restores the other connected setup.
    SDL_DetachVirtualJoystick(SDL_GetJoystickID(wheel));
    pump(input);
    CHECK(input.settings.wheel_axis.device == other_guid && input.settings.friction == 31);
    SDL_SetJoystickVirtualAxis(other, 0, -32768); frame(input, in);
    SDL_SetJoystickVirtualAxis(other, 0, 32767); frame(input, in);
    const auto diagnostics = input.diagnostics();
    CHECK(diagnostics.find("Another wheel") != std::string::npos);
    CHECK(diagnostics.find("Friction percent: 31") != std::string::npos);
    CHECK(diagnostics.find("observed_min=-32768 observed_max=32767 reached_endpoint=1") != std::string::npos);
    SDL_DetachVirtualJoystick(SDL_GetJoystickID(other));
    SDL_CloseJoystick(other);
    pump(input);
    std::filesystem::remove(path);

    // A key pressed and let go within one frame reaches the game for that frame, once.
    {
        const app::Settings kept = std::exchange(input.settings, app::Settings{});
        sys2::Inputs idle, tapped;
        input.set_playing(true);
        frame(input, idle);
        const auto same = [](const sys2::Inputs& a, const sys2::Inputs& b) { return a.in0 == b.in0 && a.in1 == b.in1; };
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.scancode = SDL_SCANCODE_LCTRL;
        e.key.down = true;
        input.handle(e);
        e.type = SDL_EVENT_KEY_UP;
        e.key.down = false;
        input.handle(e);
        tapped = idle;
        input.apply(tapped);
        CHECK(!same(tapped, idle));
        tapped = idle;
        input.apply(tapped);
        CHECK(same(tapped, idle));
        // The player's own key for the sound, told once a press; one held as play begins isn't a press.
        input.settings.mute = app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_M));
        SDL_Event m{};
        m.type = SDL_EVENT_KEY_DOWN, m.key.scancode = SDL_SCANCODE_M, m.key.down = true;
        CHECK(!input.take_mute());
        input.handle(m);
        input.apply(tapped);
        CHECK(input.take_mute() && !input.take_mute());
        input.apply(tapped);
        CHECK(!input.take_mute());
        input.settings.mute = {};
        // One in the menu isn't the game's when play goes on.
        input.set_playing(false);
        e.type = SDL_EVENT_KEY_DOWN;
        input.handle(e);
        input.set_playing(true);
        tapped = idle;
        input.apply(tapped);
        CHECK(same(tapped, idle));
        input.settings = kept;
    }
    // A pad without triggers: its right shoulder button is the gas, until the player has set the gas themselves (that button
    // may be another control's by now).
    {
        const app::Settings kept = std::exchange(input.settings, app::Settings{});
        SDL_Joystick* const small = attach("Small gamepad", SDL_JOYSTICK_TYPE_GAMEPAD, 2, SDL_GAMEPAD_BUTTON_COUNT);
        CHECK(small != nullptr);
        input.set_playing(true);
        sys2::Inputs now;
        for (int n = 0; n < 10; ++n) frame(input, now);
        const auto let_go = now.adc[1];
        SDL_SetJoystickVirtualButton(small, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
        for (int n = 0; n < 10; ++n) frame(input, now);
        CHECK(now.adc[1] != let_go);
        input.settings.drive[static_cast<std::size_t>(app::Drive::gas)] = app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_W));
        for (int n = 0; n < 10; ++n) frame(input, now);
        CHECK(now.adc[1] == let_go);
        SDL_DetachVirtualJoystick(SDL_GetJoystickID(small));
        SDL_CloseJoystick(small);
        pump(input);
        input.settings = kept;
    }
    // The settings file: the same text isn't written again; one edited meanwhile is kept beside it.
    {
        namespace fs = std::filesystem;
        const fs::path dir = (fs::temp_directory_path() / "qilin-settings-text-test").concat("-" + std::to_string(std::random_device{}()));
        fs::remove_all(dir);
        fs::create_directories(dir);
        const std::string file = (dir / "apb.ini").string();
        app::Settings s;
        CHECK(!s.load(file) && s.first_start && !s.keep_file);
        CHECK(s.changed_from_defaults() == "none");
        s.pause_asleep = false, s.pause_controller_lost = true;
        s.sound.device = "A headset of mine";
        s.display.window_place = {-300, 40};
        s.display.window_maximized = true;
        s.display.menu_size = 150, s.display.menu_language = 3;
        s.sound.latency_ms = 60, s.sound.mono = true;
        s.sound.muted = s.sound.night = true, s.sound.balance = -30;
        s.display.brightness = 120, s.display.gamma = 80, s.display.saturation = 0, s.display.colour_aid = gfx::ColourAid::blue;
        s.touch.places = "Gas=0.2500,0.5000;", s.touch.feel = true;
        s.mute = app::Binding::parse("key:" + std::to_string(SDL_SCANCODE_M));
        CHECK(s.save(file));
        const auto stamp = fs::last_write_time(file) - std::chrono::hours(1);
        fs::last_write_time(file, stamp);
        CHECK(s.save(file) && fs::last_write_time(file) == stamp);
        app::Settings back;
        CHECK(back.load(file) && !back.first_start && !back.pause_asleep && back.pause_controller_lost && back.display.window_maximized);
        CHECK(back.display.window_place == std::pair(-300, 40));
        const std::string changed = back.changed_from_defaults();
        CHECK(changed.find("pause_asleep = 0") != std::string::npos && changed.find("sound_device = (set)") != std::string::npos);
        CHECK(changed.find("headset") == std::string::npos && changed.find("window_x") == std::string::npos);
        { std::ofstream out(file, std::ios::app); out << "# mine\n"; }
        back.sound.volume = 40;
        CHECK(back.save(file) && fs::exists(file + ".edited"));
        CHECK(!fs::exists(file + ".edited.edited"));
        CHECK(back.display.menu_size == 150 && back.display.menu_language == 3 && back.sound.latency_ms == 60 && back.sound.mono);
        CHECK(back.sound.muted && back.sound.night && back.sound.balance == -30 && back.mute.text() == s.mute.text());
        CHECK(!app::built_in_key(back, SDL_SCANCODE_M) && app::built_in_key(app::Settings{}, SDL_SCANCODE_M));
        CHECK(back.display.colours() == s.display.colours() && back.display.colours().saturation == 0 && back.touch == s.touch);
        CHECK(back.display.colours(true) == gfx::PlayerColours{.colour_aid = gfx::ColourAid::blue} && app::DisplaySettings{}.colours() == gfx::PlayerColours{});
        // A file the power went over (zeros, or nothing): the last good start's instead, once there is one.
        CHECK(app::damaged_settings("") && app::damaged_settings(std::string(300, '\0')) && !app::damaged_settings("volume = 5\n") &&
              !app::damaged_settings("\xff\xfev"));
        app::Settings good;
        CHECK(good.load(file) && !good.recovered && good.sound.volume == 40);
        app::keep_good_settings(file);
        for (const std::string& ruin : {std::string(), std::string(500, '\0'), std::string(400, '\0'), std::string(400, '\0')}) {
            { std::ofstream out(file, std::ios::binary | std::ios::trunc); out << ruin; }
            app::Settings again;
            CHECK(again.load(file) && again.recovered && again.sound.volume == 40 && again.display.menu_size == 150);
            app::keep_good_settings(file);   // (the damaged one isn't kept as good)
        }
        {   // Cut short: a part of its settings, with the last good start's having them all.
            const std::string whole = good.text();
            { std::ofstream out(file, std::ios::binary | std::ios::trunc); out << whole.substr(0, whole.find("\nvolume = ")); }
            app::Settings again;
            CHECK(again.load(file) && again.recovered && again.sound.volume == 40);
            CHECK(!app::settings_cut_short("volume = 5\n", whole) && !app::settings_cut_short(whole, whole));
            fs::remove(file + ".damaged.2");
        }
        // (Each kept once, none over another; an empty one has nothing to keep.)
        CHECK(fs::file_size(file + ".damaged") == 500 && fs::file_size(file + ".damaged.1") == 400 && !fs::exists(file + ".damaged.2"));
        CHECK(good.save(file) && good.load(file) && !good.recovered);
        fs::remove_all(dir);
    }
    // Controllers in Linux's own list of input devices (refused_pads).
    {
        const auto pads = app::listed_pads(
            "I: Bus=0003 Vendor=045e Product=028e Version=0114\nN: Name=\"Microsoft X-Box 360 pad\"\nH: Handlers=event7 js0 \n"
            "B: EV=20000b\nB: KEY=7cdb000000000000 0 0 0 0\n\n"
            "I: Bus=0003 Vendor=1b1c Product=1b13 Version=0111\nN: Name=\"A \"gaming\" keyboard\"\nH: Handlers=sysrq kbd event3 js1 \n"
            "B: KEY=1000000000007 ff9f207ac14057ff febeffdfffefffff fffffffffffffffe\n\n"
            "I: Bus=0003 Vendor=046d Product=c52b Version=0111\nN: Name=\"A mouse\"\nH: Handlers=mouse0 event5 \nB: KEY=ffff0000 0 0 0 0\n");
        CHECK(pads.size() == 1 && pads[0].name == "Microsoft X-Box 360 pad" && pads[0].event == "event7");
        CHECK(app::listed_pads("").empty());
    }
    // The computer's sleep, said once for each.
    {
        app::SleepWatch watch;
        CHECK(!watch.slept(500000) && !watch.slept(500100) && watch.slept(503000) && !watch.slept(503001) && watch.slept(900000));
        CHECK(std::abs(app::asleep_ms() - app::asleep_ms()) < 1000);
    }
    // The volume without steps, and two sound devices of one name.
    {
        app::VolumeRamp ramp;
        CHECK(ramp.plain() && ramp.next() == 1.0f);
        ramp.towards(0.5f);
        float last = 1.0f, step = 0;
        int frames = 0;
        for (; !(last == 0.5f) && frames < 1000; ++frames) { const float now = ramp.next(); step = std::max(step, last - now); last = now; }
        CHECK(frames > 270 && frames < 290 && step < 0.002f && !ramp.plain());
        ramp.towards(1.0f);
        for (int i = 0; i < 300; ++i) (void)ramp.next();
        CHECK(ramp.plain());
        using Names = std::vector<std::string>;
        CHECK(app::AudioOutput::numbered_names({"A", "B", "A", "A"}) == (Names{"A", "B", "A (2)", "A (3)"}));
    }

    owner.reset();
    CHECK((SDL_WasInit(SDL_INIT_HAPTIC) & SDL_INIT_HAPTIC) == 0);
    SDL_CloseJoystick(wheel);
    SDL_CloseJoystick(pedals);
    // Exercise stream setup, prebuffering, pause and restart without a
    // physical playback device on all platforms.
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    {
        app::AudioOutput output;   // no audio subsystem yet: an initial outage
        CHECK(!output.ok());
        CHECK(!output.unavailable_reason().empty());   // (SDL's words, for the notice and the log)
        CHECK(SDL_InitSubSystem(SDL_INIT_AUDIO));
        output.request_reopen();
        // (A device is opened on a thread of its own: pushes meanwhile return at once.)
        const auto opened = [&] {
            for (int i = 0; i < 5000 && output.opening(); ++i) {
                CHECK(output.push({}));
                SDL_Delay(1);
            }
            CHECK(!output.opening() && output.ok());
        };
        opened();
        const std::array<std::int16_t, 1864> pcm{};
        for (int i = 0; i < 20; ++i) CHECK(output.push(pcm));
        CHECK(output.state() == app::AudioOutput::State::playing);
        CHECK(output.unavailable_reason().empty());
        CHECK(output.pause());
        CHECK(output.state() == app::AudioOutput::State::buffering);
        output.request_reopen();   // the same path as a device reconnect event
        opened();
        // It plays once the target (a game frame more than the device's
        // 1024-frame period) is queued before a push: the fourth.
        for (int i = 0; i < 3; ++i) CHECK(output.push(pcm));
        CHECK(output.state() == app::AudioOutput::State::buffering);
        CHECK(output.push(pcm));
        CHECK(output.ok() && output.state() == app::AudioOutput::State::playing);
        CHECK(output.push({}) && output.state() == app::AudioOutput::State::playing);
        CHECK(!output.push(std::span<const std::int16_t>(pcm).first(1)) && output.ok());
        const auto audio_report = output.diagnostics();
        CHECK(audio_report.find("Audio open attempts: 3\n") != std::string::npos);
        CHECK(audio_report.find("Audio device period / queue target source frames: 1024 / 1954\n") != std::string::npos);
        CHECK(audio_report.find("Audio submitted stereo frames: 22368\n") != std::string::npos);
        CHECK(output.pause());
        CHECK(output.diagnostics().find("Audio last/peak queued source bytes: 0 / ") != std::string::npos);
        // A stall (no sound for 400 ms, the window dragged, say): the device runs dry, and the queue
        // refills to the same level, not one raised for a minute as for frames merely late.
        for (int i = 0; i < 4; ++i) CHECK(output.push(pcm));
        CHECK(output.state() == app::AudioOutput::State::playing);
        SDL_Delay(400);
        CHECK(output.push(pcm) && output.state() == app::AudioOutput::State::buffering);
        const auto stall_report = output.diagnostics();
        CHECK(stall_report.find("level not raised): 1\n") != std::string::npos);
        CHECK(stall_report.find("Audio target raised after starvation by game frames: 0\n") != std::string::npos);
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    // A device of a low rate (a headset whose microphone is in use): what it would play mirrored
    // is taken out of the sound, the rest is as it was; any other device gets the samples as they are.
    using qilin::AudioBandLimit;
    {
        for (const int device : {16000, 24000, 32000, 40000, 44100, 48000, 96000, 192000}) {
            const auto level = [&](double hz) {
                AudioBandLimit limit;
                limit.set(55930, unsigned(device));
                CHECK(limit.idle() == (device >= 40000));
                std::vector<float> tone(2 * 24000);
                for (size_t i = 0; i < 24000; ++i) tone[2 * i] = float(0.5 * std::sin(2 * std::numbers::pi * hz * double(i) / 55930));
                std::vector<float> out = tone;
                for (size_t at = 0; at < 24000; at += 480) limit.process(out.data() + 2 * at, 480, 2);
                if (limit.idle()) CHECK(std::memcmp(out.data(), tone.data(), tone.size() * sizeof(float)) == 0);
                double sum = 0;
                for (size_t i = 12000; i < 24000; ++i) sum += double(out[2 * i]) * double(out[2 * i]);
                CHECK(out[2 * 23999 + 1] == 0.0f);
                return std::sqrt(sum / 12000) / (0.5 / std::sqrt(2.0));
            };
            CHECK(std::fabs(level(1000) - 1) < 0.01);
            CHECK(device >= 40000 || (level(device * 0.35) > 0.9 && level(device * 0.65) < 0.025));
        }
        AudioBandLimit limit;
        limit.set(48000, 16000);
        std::vector<int16_t> square(960);
        for (size_t i = 0; i < square.size(); ++i) square[i] = i / 48 % 2 ? int16_t(-32768) : int16_t(32767);
        limit.process(square.data(), square.size(), 1);  // (it swings past the range at each edge: kept within it)
        CHECK(*std::max_element(square.begin(), square.end()) == 32767 && *std::min_element(square.begin(), square.end()) == -32768);
        CHECK(square[460] > 20000 || square[460] < -20000);
    }
    // The same through the output itself, into a file (SDL's disk driver: no device needed).
    {
        const auto loudness = [&](double hz, unsigned device_rate) {
            const std::filesystem::path file =
                std::filesystem::temp_directory_path() / ("qilin-sound-test-" + std::to_string(SDL_GetPerformanceCounter()) + ".raw");
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
            SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str());
            AudioBandLimit::pretend_device_rate = device_rate;
            CHECK(SDL_InitSubSystem(SDL_INIT_AUDIO));
            {
                app::AudioOutput output;
                CHECK(output.ok());
                std::vector<std::int16_t> tone(1864);
                size_t sent = 0;
                // (400 ms, and on a busy computer until a fifth of a second of it has been played.)
                const auto short_of_it = [&] {
                    std::error_code none;
                    const auto size = std::filesystem::file_size(file, none);
                    return none || size < 48000 / 5 * 2 * sizeof(float);
                };
                for (const Uint64 from = SDL_GetTicks(); SDL_GetTicks() - from < 400 || (short_of_it() && SDL_GetTicks() - from < 10000); SDL_Delay(5))
                    for (; sent < (SDL_GetTicks() - from) * 56 + 3728; sent += 932) {
                        for (size_t i = 0; i < 932; ++i)
                            tone[2 * i] = tone[2 * i + 1] = std::int16_t(16384 * std::sin(2 * std::numbers::pi * hz * double(sent + i) / 55930));
                        CHECK(output.push(tone));
                    }
            }
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            AudioBandLimit::pretend_device_rate = 0;
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
            std::vector<std::int16_t> played;
            {
                std::ifstream raw(file, std::ios::binary);
                for (std::int16_t x; raw.read(reinterpret_cast<char*>(&x), sizeof x);) played.push_back(x);
            }
            std::error_code ec;
            std::filesystem::remove(file, ec);
            CHECK(played.size() > 9600);
            double sum = 0;
            for (const std::int16_t x : played) sum += double(x) * double(x);
            return std::sqrt(sum / double(std::max<size_t>(played.size(), 1))) / 32768;
        };
        CHECK(loudness(12000, 0) > 0.15);      // (0.35, less the silence it starts with)
        CHECK(loudness(1000, 16000) > 0.15);
        CHECK(loudness(12000, 16000) < 0.02);
    }
    // When the screen may go off while the game waits (pause_rest.hpp).
    {
        using qilin::app::PauseRest;
        constexpr uint64_t kSecond = 1'000'000'000;
        PauseRest pause;
        CHECK(!pause.may(500 * kSecond, 0, false));
        CHECK(!pause.may(600 * kSecond, 0, true) && !pause.may(659 * kSecond, 0, true) && pause.may(660 * kSecond, 0, true));
        CHECK(!pause.may(661 * kSecond, 661 * kSecond, true) && !pause.may(720 * kSecond, 661 * kSecond, true) && pause.may(721 * kSecond, 661 * kSecond, true));
        CHECK(!pause.may(722 * kSecond, 661 * kSecond, false) && !pause.may(723 * kSecond, 661 * kSecond, true));
    }
    SDL_Quit();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("input: virtual wheel and pedals, bindings and settings all as expected\n");
    return 0;
}
