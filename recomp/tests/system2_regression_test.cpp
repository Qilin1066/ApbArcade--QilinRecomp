#include "audio_worker.hpp"
#include "game.hpp"
#include "system2_video.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdio>
#include <vector>

// Small dispatch stand-ins let the actual scheduler reach vblank with
// either an ordinary timeslice boundary or a CPU waiting for an interrupt.
namespace qilin::rt {
bool dispatch(Board& board) {
    if (board.read16(0)) {
        board.wait();
    } else {
        board.icount = 0;
        board.service();
    }
    return true;
}
} // namespace qilin::rt

namespace qilin::rt6502 {
bool dispatch(Board&) { return false; }
} // namespace qilin::rt6502

namespace {

using namespace qilin::sys2;

bool check(bool condition, const char* description) {
    if (!condition) std::fprintf(stderr, "%s\n", description);
    return condition;
}

bool test_bus() {
    std::vector<std::uint8_t> main_rom(0x8001);
    std::vector<std::uint8_t> sound_rom(0x4001);
    main_rom[0x8000] = 0x34;
    sound_rom[0x4000] = 0x56;
    Machine board(main_rom, sound_rom);
    bool passed = check(board.main_read16(0x8000) == 0xff34, "Main ROM reads a populated low byte beside an open high byte");
    passed &= check(board.main_fetch(0x4000) == 0xffff, "Unpopulated ROM bank drives neither lane");
    passed &= check(board.sound_read(0x4000) == 0x56 && board.sound_read(0x4001) == 0xff, "Sound ROM drives only loaded addresses");
    passed &= check((board.sound_read(0x1840) & 0x08) == 0, "Unused active-high IN1 bit 3 reads low, as MAME's port 1840");

    board.sound_time = 100;
    board.sound_write(0x1850, 0x28);
    passed &= check(board.sound_read(0x1850) == 0xff && board.sound_read(0x1851) == 0, "Only the odd YM2151 port reports status");
    board.sound_write(0x1851, 0x4a);
    passed &= check(board.sound_read(0x385e) == 0xff && board.sound_read(0x385f) == 0x80, "YM2151 busy and unused ports are mirrored");
    board.sound_time += 32;
    passed &= check(board.sound_read(0x1851) == 0, "YM2151 busy flag clears after 32 sound cycles");
    board.sound_write(0x187e, 1);
    board.sound_write(0x187e, 0);
    board.sound_write(0x1851, 0x4b);
    passed &= check(board.sound_read(0x1851) == 0, "YM2151 data write in reset leaves busy clear");
    return passed;
}

bool test_blank_graphics() {
    const Graphics graphics({}, {}, {});
    bool passed = check(std::all_of(graphics.tile(17), graphics.tile(17) + 64, [](auto pen) { return pen == 0; }),
                        "Missing tiles wrap to a blank tile");
    passed &= check(std::all_of(graphics.sprite(100), graphics.sprite(100) + 256, [](auto pen) { return pen == 15; }),
                    "Missing motion objects wrap to a transparent sprite");
    passed &= check(graphics.character_rows(200) == 0 &&
                        std::all_of(graphics.character(200), graphics.character(200) + 64, [](auto pen) { return pen == 0; }),
                    "Missing characters are blank in both pixel and row lookups");
    Machine board({}, {});
    Video video(graphics);
    video.draw_only({0});
    video.vblank(board);
    const auto rendered = video.frame().pens[0];
    video.vblank(board);
    passed &= check(rendered != 0 && video.frame().pens[0] == rendered && video.frames() == 2,
                    "An intentionally skipped frame advances timing while retaining the last picture");
    return passed;
}

bool test_pokey_pots() {
    Machine board({}, {});
    board.inputs.dsw0 = 0x5a;
    bool passed = check(board.sound_read(0x1808) == 0, "POKEY keeps its internal ALLPOT value in reset");
    passed &= check(board.sound_read(0x1809) == 0x09 && board.sound_read(0x3839) == 0x09,
                    "Unwired keyboard reports the POKEY idle keycode on both chips");
    passed &= check(board.sound_read(0x180E) == 0xF7 && board.sound_read(0x383E) == 0xF7,
                    "Idle serial output has completed on both POKEYs");
    passed &= check(board.sound_read(0x180B) == 0xFF && board.sound_read(0x383C) == 0xFF &&
                        board.sound_read(0x180D) == 0,
                    "Write-only POKEY ports read high separately from the serial input latch");
    board.sound_time = 100;
    board.sound_write(0x180f, 3);
    passed &= check(board.sound_read(0x1808) == 0x5a, "A running POKEY reads the external DIP switches");
    board.sound_write(0x180b, 0);
    board.sound_time = 213;
    passed &= check(board.sound_read(0x1800) == 0, "POT conversion waits for the divided clock");
    ++board.sound_time;
    passed &= check(board.sound_read(0x1800) == 1, "POT conversion advances on the divided clock");
    board.sound_write(0x180f, 7);
    board.sound_time += 227;
    passed &= check(board.sound_read(0x1800) == 228, "Fast POT conversion reaches the absent input's terminal value");
    board.sound_write(0x180f, 0);
    passed &= check(board.sound_read(0x1808) == 0xff, "Completed POT conversion remains latched in reset");
    board.reset();
    passed &= check(board.sound_read(0x1808) == 0, "Board reset starts a new POT conversion");
    return passed;
}

bool test_pokey_mix() {
    constexpr int sample = Audio::cycles_per_sample;
    Audio loud;
    Audio quiet;
    Audio split;
    for (auto* audio : {&loud, &quiet, &split}) audio->pokey_write(0, 1, 0x1f, 0);
    quiet.mixer_write(0, 0);
    split.mixer_write(0, sample / 2);
    for (auto* audio : {&loud, &quiet, &split}) audio->advance(sample);
    return check(loud.frames()[0] > split.frames()[0] && split.frames()[0] > quiet.frames()[0],
                 "Mid-sample mixer write preserves the earlier POKEY gain");
}

bool test_pokey_empty_interval() {
    PokeySound actual;
    PokeySound expected;
    for (auto* pokey : {&actual, &expected}) {
        pokey->write(15, 0x03);
        pokey->write(0, 4);
        pokey->write(9, 0);
    }
    bool passed = check(actual.run(-1) == 0, "A negative POKEY interval produces no audio");
    for (auto* pokey : {&actual, &expected}) pokey->write(1, 0xaf);
    for (int i = 0; i < 1000; ++i) {
        if (actual.run(1) != expected.run(1)) {
            passed &= check(false, "An empty interval leaves the next POKEY tone in phase");
            break;
        }
    }
    return passed;
}

bool test_pokey_muted_phase() {
    PokeySound muted;
    PokeySound running;
    for (auto* chip : {&muted, &running}) {
        chip->write(15, 3);
        chip->write(8, 0x40);  // high clock on channel 1
        chip->write(0, 19);
        chip->write(1, 0xA0);  // pure tone with volume at zero
        chip->write(9, 0);
    }
    running.write(7, 0x11);  // a separate channel forces a nonzero output without changing timers
    bool passed = check(muted.run(137) == 0 && running.run(137) != 0, "The fixtures advance with and without audible output");
    muted.write(1, 0xAF);
    running.write(1, 0xAF);
    running.write(7, 0);
    for (int cycle = 0; cycle < 128; ++cycle)
        if (muted.run(1) != running.run(1))
            return check(false, "A POKEY oscillator keeps its phase with its volume at zero");
    return passed;
}

// A silent POKEY run over a long stretch (skipping whole periods of its
// timers) must end exactly where clock-by-clock steps do: made audible, both
// play the same samples. Patterns that can't be skipped (a pure tone gated by
// the 5-bit polynomial) must still come out right.
bool test_pokey_silent_skip() {
    struct Pattern {
        const char* name;
        std::uint8_t skctl, audctl;
        std::array<std::uint8_t, 4> audf, audc;
    };
    constexpr Pattern patterns[] = {
        {"APB's idle POKEY", 0x03, 0x78, {0, 0, 0, 0}, {0, 0, 0, 0}},
        {"64 kHz polynomial channels with filters", 0x03, 0x06, {3, 7, 1, 0}, {0x00, 0x40, 0x80, 0xc0}},
        {"a fast pure tone beside a 4-bit polynomial", 0x03, 0x40, {19, 2, 5, 9}, {0xa0, 0x00, 0x40, 0xe0}},
        {"15 kHz 9-bit polynomial channels, joined", 0x03, 0x99, {2, 0, 4, 1}, {0x00, 0x00, 0x60, 0x00}},
        {"a pure tone gated by the 5-bit polynomial", 0x03, 0x00, {1, 3, 0, 0}, {0x20, 0x20, 0x00, 0x00}},
        {"two-tone with asynchronous receive", 0x1b, 0x50, {4, 1, 6, 2}, {0x00, 0xa0, 0x00, 0x00}},
    };
    bool passed = true;
    for (const Pattern& pattern : patterns) {
        PokeySound skipped;
        PokeySound stepped;
        for (auto* chip : {&skipped, &stepped}) {
            chip->write(15, pattern.skctl);
            chip->write(8, pattern.audctl);
            for (unsigned c = 0; c < 4; ++c) {
                chip->write(c * 2, pattern.audf[c]);
                chip->write(c * 2 + 1, pattern.audc[c]);
            }
            chip->write(9, 0);
        }
        // Settle, then a stretch long enough to skip over, at an odd length.
        bool silent = skipped.run(333) == 0 && skipped.run(54321) == 0 && skipped.silent();
        for (int i = 0; i < 333 + 54321; ++i) stepped.step();
        // Volumes 1, 2, 4 and 8: the output's level tells every channel's state apart.
        for (auto* chip : {&skipped, &stepped})
            for (unsigned c = 0; c < 4; ++c) chip->write(c * 2 + 1, static_cast<std::uint8_t>(pattern.audc[c] | (1u << c)));
        bool same = true;
        for (int i = 0; i < 20000 && same; ++i) same = skipped.run(1) == stepped.run(1);
        if (!silent || !same) {
            std::fprintf(stderr, "%s: ", pattern.name);
            passed &= check(false, "A silent POKEY's skipped stretch keeps every channel in phase");
        }
    }
    return passed;
}

bool test_worker_speech() {
    std::vector<std::int16_t> captured;
    AudioWorker worker([&](const auto& frames) {
        if (frames.empty()) return false;
        captured.insert(captured.end(), frames.begin(), frames.end());
        return true;
    });
    worker.speech_sample(0, 0);
    worker.pokey_write(0, 0x11, 0x1f, 0);
    worker.ym_write(false, 0x28, 96);
    if (!check(worker.submit(100) && worker.drain() && captured.empty(),
               "A timed write in the lookahead window does not publish PCM early"))
        return false;
    worker.speech_sample(16000, main_cycles_at(128));
    const bool drained = worker.submit(512) && worker.drain();
    const std::size_t during_stream = captured.size();
    worker.finish();
    if (!check(drained && captured.size() >= 6, "Audio worker produces the batch")) return false;
    bool passed = check(captured[1] > 0 && captured[1] < captured[3] && captured[3] < captured[5],
                        "Speech interpolation includes upcoming samples before timed register writes");
    passed &= check(captured[0] > captured[1], "Worker keeps a mirrored POKEY register on the selected chip");
    passed &= check(during_stream == 16 && captured.size() == 32,
                    "Finishing flushes the held audio through the final submitted cycle");
    return passed;
}

bool test_sound_timing() {
    constexpr int sample = Audio::cycles_per_sample;
    Audio quiet;
    Audio loud;
    Audio split;
    for (auto* audio : {&quiet, &loud, &split}) audio->speech_sample(16000, 0);
    quiet.mixer_write(0, 0);
    split.mixer_write(0, sample / 2);
    for (auto* audio : {&quiet, &loud, &split}) audio->advance(sample);
    bool passed = check(quiet.frames()[0] < split.frames()[0] && split.frames()[0] < loud.frames()[0],
                       "Speech gain follows both halves of a sample during a mixer write");

    Audio expected;
    Audio repeated;
    expected.speech_sample(0, 0);
    expected.speech_sample(16000, 1000);
    repeated.speech_sample(0, 0);
    repeated.speech_sample(4000, 1000);
    repeated.speech_sample(16000, 1000);
    repeated.speech_sample(8000, 500);
    expected.advance(sample * 8);
    repeated.advance(sample * 8);
    passed &= check(repeated.frames() == expected.frames(), "Duplicate and stale speech events cannot distort interpolation");

    PokeySound flat;
    flat.write(1, 0x1f);
    constexpr std::uint64_t level = 15 * (32767 / 11 / 4);
    passed &= check(flat.run(500000) == level * 500000u, "An extended POKEY integration does not wrap at 32 bits");
    Audio invalid;
    invalid.pokey_write(-1, 1, 0x1f, 0);
    invalid.pokey_write(2, 1, 0x1f, 0);
    invalid.advance(sample);
    passed &= check(invalid.frames() == std::vector<std::int16_t>{0, 0}, "Invalid POKEY numbers do not modify either chip");

    Speech chip;
    std::vector<std::int64_t> starts;
    chip.on_sample = [&](std::int16_t, std::int64_t time) { starts.push_back(time); };
    chip.set_divider(3, 640);
    chip.advance(2081);
    passed &= check(starts == std::vector<std::int64_t>{0, 1120, 2080}, "A speech divider change preserves the current sample phase");
    return passed;
}

bool test_ym_mixer_timing() {
    Audio quiet;
    Audio loud;
    Audio split;
    constexpr int sample = Audio::cycles_per_sample;
    constexpr int warm = sample * 64;
    for (auto* audio : {&quiet, &loud, &split}) {
        const auto write = [audio](std::uint8_t address, std::uint8_t data) {
            audio->ym_write(false, address, 0);
            audio->ym_write(true, data, 0);
        };
        write(0x20, 0xc7);   // both outputs, all four operators parallel
        write(0x28, 0x4a);
        for (const auto slot : {0x00, 0x08, 0x10, 0x18}) {
            write(static_cast<std::uint8_t>(0x40 + slot), 1);
            write(static_cast<std::uint8_t>(0x60 + slot), 0);
            write(static_cast<std::uint8_t>(0x80 + slot), 31);
        }
        write(0x08, 0x78);
        audio->advance(warm);
        audio->frames().clear();
    }
    quiet.mixer_write(0, warm);
    split.mixer_write(0, warm + sample / 2);
    for (auto* audio : {&quiet, &loud, &split}) audio->advance(warm + sample);
    const auto quiet_pcm = std::abs(quiet.frames()[0]), split_pcm = std::abs(split.frames()[0]), loud_pcm = std::abs(loud.frames()[0]);
    return check(quiet_pcm < split_pcm && split_pcm < loud_pcm, "YM gain follows both halves of a sample during a mixer write");
}

bool test_worker_cutoff() {
    std::vector<std::int16_t> captured;
    AudioWorker worker([&](const auto& frames) {
        captured.insert(captured.end(), frames.begin(), frames.end());
        return true;
    });
    worker.pokey_write(0, 1, 0x1f, 0);
    worker.pokey_write(2, 1, 0x1f, 0);
    const bool submitted = worker.submit(512) && worker.submit(128);
    worker.finish();
    return check(submitted && captured.size() == 32 && captured[0] > 0 && captured[1] == 0,
                 "Finishing retains the furthest audio cutoff and ignores invalid queued POKEY writes");
}

bool test_frame_limit() {
    bool passed = true;
    for (const std::uint16_t wait_mode : {std::uint16_t{0}, std::uint16_t{1}}) {
        Machine board({}, {});
        board.main_write16(0, wait_mode);
        qilin::game::Scheduler scheduler(board);
        std::vector<std::uint64_t> frames;
        int existing_sync_calls = 0;
        board.sync_sound = [&] { ++existing_sync_calls; };
        scheduler.on_frame = [&](std::uint64_t frame) { frames.push_back(frame); };
        const auto empty = scheduler.run(0);
        passed &= check(empty.reason == qilin::game::Stop::frames && board.main_time == 0 && frames.empty(),
                        "An already reached frame limit returns without advancing either CPU");
        const auto end = scheduler.run(2);
        passed &= check(end.reason == qilin::game::Stop::frames && frames == std::vector<std::uint64_t>{1, 2},
                        "Native scheduler delivers its final frame in ordinary execution and WAIT");
        board.main_write8(0013200, 0x30);
        passed &= check(existing_sync_calls == 1, "Scheduler restores the board's prior sound synchronization callback");
    }
    return passed;
}

} // namespace

int main() {
    bool passed = test_bus();
    passed &= test_blank_graphics();
    passed &= test_pokey_pots();
    passed &= test_pokey_mix();
    passed &= test_pokey_empty_interval();
    passed &= test_pokey_muted_phase();
    passed &= test_pokey_silent_skip();
    passed &= test_worker_speech();
    passed &= test_sound_timing();
    passed &= test_ym_mixer_timing();
    passed &= test_worker_cutoff();
    passed &= test_frame_limit();
    return passed ? 0 : 1;
}
