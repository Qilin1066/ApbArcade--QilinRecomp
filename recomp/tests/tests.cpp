// Unit tests: no game files needed.
//
// The board models are checked against MAME's own definitions, transcribed
// here independently of recomp/runtime/system2.hpp: MAME's bank table, its
// palette formula on every value, and its Slapstic 103-110 state machine on
// random bus traffic.

#include "cfg.hpp"
#include "controls.hpp"
#include "identify.hpp"
#include "script.hpp"
#include "wav.hpp"
#include "input_movie.hpp"
#include "profile.hpp"
#include "persistence.hpp"
#include "m6502_cfg.hpp"
#include "rom_layout.hpp"
#include "romset.hpp"
#include "system2.hpp"
#include "system2_machine.hpp"
#include "system2_audio.hpp"
#include "audio_worker.hpp"
#include "system2_video.hpp"
#include "t11_decoder.hpp"
#include "vrange.hpp"
#include "gfx/card_choice.hpp"
#include "gfx/show_watch.hpp"
#include "gfx/surface_tries.hpp"
#include "held_save.hpp"
#include "writes_under_way.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <string>
#include <vector>
#include <thread>
#include <stdexcept>
#include <mutex>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                                   \
        }                                                                                 \
    } while (0)

namespace sys2 = qilin::sys2;
namespace t11 = qilin::t11;
namespace rom = qilin::rom;

void test_sha1() {
    const std::string abc = "abc";
    CHECK(rom::sha1({reinterpret_cast<const std::uint8_t*>(abc.data()), abc.size()}) ==
          "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK(rom::sha1({}) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    const std::string two_blocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(rom::sha1({reinterpret_cast<const std::uint8_t*>(two_blocks.data()), two_blocks.size()}) ==
          "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
}

void test_rom_set() {
    const auto files = rom::rev7_files();
    CHECK(files.size() == 36);
    // Every region byte is filled by at most one file, and the T-11 program
    // fills the fixed ROM and banks 0-15, 16-31 and 48-63.
    std::array<std::vector<int>, rom::region_count> owner;
    for (std::size_t r = 0; r < rom::region_count; ++r) {
        owner[r].assign(rom::region_info(static_cast<rom::Region>(r)).size, 0);
    }
    for (const auto& file : files) {
        std::uint32_t length = 0;
        for (const auto& piece : file.pieces) {
            for (std::uint32_t i = 0; i < piece.length; ++i) {
                ++owner[static_cast<std::size_t>(file.region)][piece.offset + (file.byte_lane ? 2 * i : i)];
            }
            length += piece.length;
        }
        CHECK(length == file.size);
    }
    bool overlap = false;
    for (const auto& region : owner) {
        for (const int n : region) {
            overlap = overlap || n > 1;
        }
    }
    CHECK(!overlap);
    const auto& main = owner[static_cast<std::size_t>(rom::Region::main_cpu)];
    CHECK(main[0x8000] == 1 && main[0xffff] == 1 && main[0x7fff] == 0);
    CHECK(main[0x10000] == 1 && main[0x4ffff] == 1 && main[0x50000] == 0 && main[0x6ffff] == 0);
    CHECK(main[0x70000] == 1 && main[0x8ffff] == 1);

    // A directory without the files: every one is missing and loading says so.
    const auto empty = (std::filesystem::temp_directory_path() / "qilin-tests-no-roms").concat("-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(empty);
    for (const auto& c : rom::verify(empty)) {
        CHECK(c.status == rom::FileCheck::Status::missing);
    }
    const auto set = rom::RomSet::load(empty);
    CHECK(!set && set.error().find("0 of 36") != std::string::npos);
    std::filesystem::remove_all(empty);

    // A file named in upper case counts as the one of that name (on Linux
    // too, where the file system tells them apart): here, too short.
    const auto upper = (std::filesystem::temp_directory_path() / "qilin-tests-upper-case-roms").concat("-" + std::to_string(std::random_device{}()));
    std::filesystem::remove_all(upper);
    std::filesystem::create_directories(upper);
    { std::ofstream(upper / "136051-2126.7L", std::ios::binary) << "abc"; }
    const auto checks = rom::verify(upper);
    CHECK(checks[0].file->name == "136051-2126.7l" && checks[0].status == rom::FileCheck::Status::wrong_size && checks[0].actual_size == 3);
    CHECK(checks[1].status == rom::FileCheck::Status::missing);
    std::filesystem::remove_all(upper);

    // ROM folders very deep in others, past Windows' 260 characters, named as the launcher names one
    // there (\\?\C:\...): the files are found, and a clone's parent set beside it.
    namespace fs = std::filesystem;
    fs::path top = fs::absolute((fs::temp_directory_path() / "qilin-tests-deep-roms").concat("-" + std::to_string(std::random_device{}())));
#if defined(_WIN32)
    top = fs::path(L"\\\\?\\" + top.make_preferred().native());
#endif
    fs::remove_all(top);
    const fs::path deep = top / std::string(120, 'a') / std::string(120, 'b');
    fs::create_directories(deep / "apb");
    fs::create_directories(deep / "apb1");
    { std::ofstream(deep / "apb" / "136051-2126.7l", std::ios::binary) << "abc"; }
    CHECK(rom::verify(deep / "apb")[0].actual_size == 3);
    CHECK(rom::split_parent(deep / "apb1") == deep / "apb" && rom::split_parent(deep / "apb1" / "") == deep / "apb");
    CHECK(qilin::normal_path(deep / "apb") == deep / "apb");  // (what the game keeps as its ROM folder)
#if defined(_WIN32)
    {   // A file there that another program holds is seen to be held.
        const fs::path scores = deep / "scores.dat";
        { std::ofstream(scores, std::ios::binary) << "abc"; }
        std::FILE* held = _wfsopen(scores.c_str(), L"rb", _SH_DENYRW);
        CHECK(held && qilin::saves::held_by_another(scores));
        if (held) std::fclose(held);
        CHECK(!qilin::saves::held_by_another(scores));
    }
#endif
    fs::remove_all(top);
}

void test_memory_map() {
    CHECK(sys2::area(0x0fff) == sys2::Area::ram);
    CHECK(sys2::area(0x13fe) == sys2::Area::palette);
    CHECK(sys2::area(0x147e) == sys2::Area::adc);
    CHECK(sys2::area(0x1480) == sys2::Area::adc_start);
    CHECK(sys2::area(0x1500) == sys2::Area::unmapped);
    CHECK(sys2::area(0x1580) == sys2::Area::int0_ack);
    CHECK(sys2::area(0x15bf) == sys2::Area::sound_reset);
    CHECK(sys2::area(0x15c0) == sys2::Area::scanline_ack);
    CHECK(sys2::area(0x15fe) == sys2::Area::video_ack);
    CHECK(sys2::area(0x1600) == sys2::Area::int_enable);
    CHECK(sys2::area(0x16fe) == sys2::Area::sound_command);
    CHECK(sys2::area(0x1700) == sys2::Area::xscroll);
    CHECK(sys2::area(0x1780) == sys2::Area::yscroll);
    CHECK(sys2::area(0x1bfe) == sys2::Area::in0_watchdog);
    CHECK(sys2::area(0x1c00) == sys2::Area::sound_reply);
    CHECK(sys2::area(0x3ffe) == sys2::Area::video);
    CHECK(sys2::area(0x5ffe) == sys2::Area::rom_window0);
    CHECK(sys2::area(0x6000) == sys2::Area::rom_window1);
    CHECK(sys2::area(0x8000) == sys2::Area::rom_fixed);
    CHECK(sys2::rom_offset(0x8000, 5, 6) == 0x8000);
    CHECK(sys2::rom_offset(0x4002, 5, 6) == 0x10000 + 5 * 0x2000 + 2);
    CHECK(sys2::rom_offset(0x7ffe, 5, 63) == 0x10000 + 63 * 0x2000 + 0x1ffe);
}

void test_bank_select() {
    // The table MAME's bankselect_w keeps (commented) beside its bitswap.
    static constexpr std::array<int, 64> mame{
        12, 8, 4, 0, 13, 9, 5, 1, 14, 10, 6, 2, 15, 11, 7, 3,
        28, 24, 20, 16, 29, 25, 21, 17, 30, 26, 22, 18, 31, 27, 23, 19,
        44, 40, 36, 32, 45, 41, 37, 33, 46, 42, 38, 34, 47, 43, 39, 35,
        60, 56, 52, 48, 61, 57, 53, 49, 62, 58, 54, 50, 63, 59, 55, 51};
    for (unsigned selector = 0; selector < 64; ++selector) {
        CHECK(sys2::select_rom_bank(static_cast<std::uint16_t>(selector << 10 | 0x3ff)) == mame[selector]);
    }
}

void test_palette() {
    // MAME's atarisy2_state::RRRRGGGGBBBBIIII.
    constexpr int ZB = 115, Z3 = 78, Z2 = 37, Z1 = 17, Z0 = 9;
    constexpr int intensity_table[16] = {0, ZB + Z0, ZB + Z1, ZB + Z1 + Z0, ZB + Z2, ZB + Z2 + Z0, ZB + Z2 + Z1,
                                         ZB + Z2 + Z1 + Z0, ZB + Z3, ZB + Z3 + Z0, ZB + Z3 + Z1, ZB + Z3 + Z1 + Z0,
                                         ZB + Z3 + Z2, ZB + Z3 + Z2 + Z0, ZB + Z3 + Z2 + Z1, ZB + Z3 + Z2 + Z1 + Z0};
    constexpr int color_table[16] = {0x0, 0x3, 0x4, 0x5, 0x6, 0x7, 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xe, 0xf, 0xf};
    sys2::PaletteRam palette;
    bool all = true;
    for (unsigned raw = 0; raw < 0x10000; ++raw) {
        palette.write_word(0x1000, static_cast<std::uint16_t>(raw));
        const int i = intensity_table[raw & 15];
        const sys2::Rgb8 expected{static_cast<std::uint8_t>((color_table[(raw >> 12) & 15] * i) >> 4),
                                  static_cast<std::uint8_t>((color_table[(raw >> 8) & 15] * i) >> 4),
                                  static_cast<std::uint8_t>((color_table[(raw >> 4) & 15] * i) >> 4)};
        all = all && palette.color(0) == expected;
    }
    CHECK(all);
    // 0x1000-0x11FF is mirrored at 0x1200-0x13FF.
    palette.write_word(0x13fe, 0x1234);
    CHECK(palette.read_word(0x11fe) == 0x1234 && palette.color(255) == palette.color(255));
}

// MAME's atari_slapstic_device for chips 103-110, transcribed from its
// structure (checker, test, and the state classes) with chip 110's data, on
// a 16-bit bus over 0x8000-0x81FF.
class MameSlapstic110 {
public:
    void access(std::uint32_t a) {
        switch (state_) {
        case State::idle:
            if (test_reset(a)) state_ = State::active;
            break;
        case State::active:
            for (int i = 0; i < 4; ++i) {
                if (test_bank(bank_values[i], a)) {
                    current_ = i;
                    state_ = State::idle;
                    return;
                }
            }
            if (test_any(0x007f, 0x002d, a)) state_ = State::alt_valid;
            else if (test_in(0x3ff0, 0x34c0, a)) state_ = State::bit_load;
            break;
        case State::alt_valid:
            if (test_reset(a)) state_ = State::active;
            else if (test_in(0x3fff, 0x3d14, a)) state_ = State::alt_select;
            else state_ = State::active;
            break;
        case State::alt_select:
            if (test_reset(a)) state_ = State::active;
            else if (test_in(0x3ffc, 0x3d24, a)) {
                loaded_ = static_cast<int>((a >> 1) & 3);
                state_ = State::alt_commit;
            } else {
                state_ = State::active;
            }
            break;
        case State::alt_commit:
            if (test_reset(a)) state_ = State::active;
            else if (test_in(0x3fcf, 0x0040, a)) {
                current_ = loaded_;
                state_ = State::idle;
            }
            break;
        case State::bit_load:
            if (test_reset(a)) state_ = State::active;
            else if (test_in(0x3fcf, 0x0040, a)) {
                loaded_ = current_;
                state_ = State::bit_odd;
            }
            break;
        case State::bit_odd:
        case State::bit_even: {
            const bool odd = state_ == State::bit_odd;
            const auto next = odd ? State::bit_even : State::bit_odd;
            // bit3c0 = 0x34c0, bit3s0 = 0x34c1, bit3c1 = 0x34c2, bit3s1 = 0x34c3 (mask 0x3ff3)
            if (test_reset(a)) state_ = State::active;
            else if (test_in(0x3ff3, odd ? 0x34c0 : 0x34c3, a)) { loaded_ &= ~1; state_ = next; }
            else if (test_in(0x3ff3, odd ? 0x34c1 : 0x34c2, a)) { loaded_ |= 1; state_ = next; }
            else if (test_in(0x3ff3, odd ? 0x34c2 : 0x34c1, a)) { loaded_ &= ~2; state_ = next; }
            else if (test_in(0x3ff3, odd ? 0x34c3 : 0x34c0, a)) { loaded_ |= 2; state_ = next; }
            else if (test_in(0x3ff8, 0x34d0, a)) { current_ = loaded_; state_ = State::idle; }
            break;
        }
        }
    }
    int bank() const { return current_; }

private:
    enum class State { idle, active, alt_valid, alt_select, alt_commit, bit_load, bit_odd, bit_even };
    static constexpr std::array<std::uint32_t, 4> bank_values{0x0040, 0x0050, 0x0060, 0x0070};
    static constexpr std::uint32_t range_mask = ~std::uint32_t{0x81ff - 0x8000}, range_value = 0x8000;
    static constexpr std::uint32_t input_mask = 0x3fffu << 1;

    static bool test(std::uint32_t mask, std::uint32_t value, std::uint32_t a) { return (a & mask) == value; }
    static bool test_in(std::uint32_t m, std::uint32_t v, std::uint32_t a) { return test(range_mask | (m << 1), range_value | (v << 1), a); }
    static bool test_any(std::uint32_t m, std::uint32_t v, std::uint32_t a) { return test(m << 1, v << 1, a); }
    static bool test_reset(std::uint32_t a) { return test(range_mask | input_mask, range_value, a); }
    static bool test_bank(std::uint32_t b, std::uint32_t a) { return test(range_mask | input_mask, range_value | (b << 1), a); }

    State state_ = State::idle;
    int current_ = 3;
    int loaded_ = 0;
};

void test_slapstic() {
    // Bus traffic biased towards the addresses the chip decodes, so every
    // sequence (direct, alternate, bitwise) and its breaks occur often.
    std::mt19937 rng(110);
    const auto pick = [&]() -> std::uint16_t {
        static constexpr std::array<std::uint16_t, 16> interesting{
            0x8000, 0x8001, 0x8080, 0x80a0, 0x80c0, 0x80e0, 0x005a, 0x815a,
            0xfa28, 0xfa48, 0xfa4a, 0xfa4c, 0xfa4e, 0xe980, 0xe982, 0xe9a0};
        switch (rng() % 4) {
        case 0: return static_cast<std::uint16_t>(rng());
        case 1: return static_cast<std::uint16_t>(0x8000 + (rng() & 0x1ff));
        case 2: return static_cast<std::uint16_t>(0xe980 + (rng() & 0x7f));
        default: return static_cast<std::uint16_t>(interesting[rng() % interesting.size()] + (rng() & 0x18));
        }
    };
    unsigned changes = 0, mismatches = 0;
    for (int run = 0; run < 200; ++run) {
        sys2::VideoMemory ours;
        MameSlapstic110 mame;
        for (int i = 0; i < 5000; ++i) {
            const auto a = pick();
            const auto before = mame.bank();
            ours.observe(a);
            mame.access(a);
            changes += before != mame.bank();
            mismatches += static_cast<int>(ours.bank()) != mame.bank();
        }
    }
    CHECK(mismatches == 0);
    CHECK(changes > 1000);   // the traffic actually switches banks
    std::printf("slapstic: %u bank changes on random traffic, %u mismatches with MAME's state machine\n", changes, mismatches);

    // View 1 has no RAM: reads are 0xFFFF and writes vanish.
    sys2::VideoMemory video;
    video.write_window(0x2000, 0x1234);
    video.observe(0x8000);
    video.observe(0x80a0);
    CHECK(video.bank() == 1 && video.read_window(0x2000) == 0xffff);
    video.write_window(0x2000, 0x5555);
    video.observe(0x8000);
    video.observe(0x80e0);
    CHECK(video.bank() == 3 && video.read_window(0x2000) == 0x1234);
}

void test_watchdog_and_interrupts() {
    sys2::Watchdog watchdog;
    watchdog.advance(1'048'575);
    CHECK(!watchdog.reset_pending() && watchdog.ticks_left() == 1);
    watchdog.strobe();
    CHECK(watchdog.ticks_left() == 1'048'576);
    watchdog.advance(1'048'576);
    watchdog.strobe();
    CHECK(watchdog.reset_pending());   // a strobe can't cancel an expiry

    sys2::Interrupts irq;
    irq.sample(sys2::IrqSource::scanline);
    CHECK(irq.control_pins() == 0);     // not enabled: the event isn't latched
    irq.set_enable(0xff);
    irq.sample(sys2::IrqSource::scanline);
    irq.sample(sys2::IrqSource::sound_reply_written);
    irq.set_enable(0);
    CHECK(irq.control_pins() == 6);     // disabling leaves latched lines alone
    irq.sample(sys2::IrqSource::scanline);
    CHECK(irq.control_pins() == 2);     // a disabled event clocks a 0 through
    irq.acknowledge(sys2::IrqSource::sound_reply_written);
    CHECK(irq.control_pins() == 0);

    CHECK(sys2::is_watchdog_write(0x1800) && sys2::is_watchdog_write(0x1bfe) && !sys2::is_watchdog_write(0x1801));
    CHECK(sys2::irq_write_port(0x1600) == sys2::IrqWrite::enable && sys2::irq_write_port(0x167e) == sys2::IrqWrite::enable);
    CHECK(sys2::irq_write_port(0x1580) == sys2::IrqWrite::ack_sound_command);
    CHECK(sys2::irq_write_port(0x15de) == sys2::IrqWrite::ack_scanline);
    CHECK(sys2::irq_write_port(0x15e0) == sys2::IrqWrite::ack_vblank);
    CHECK(sys2::irq_write_port(0x1581) == sys2::IrqWrite::unmapped);
}

void test_decoder() {
    // A few encodings checked by hand against the T-11 User's Guide; the full
    // cross-check against MAME is tools/check/t11_decoder_check.cpp.
    auto i = t11::decode(012737, 0340, 0177776);    // MOV #340,@#177776
    CHECK(i.op == t11::Op::mov && i.legal && i.words == 3 && i.src.immediate() && i.dst.absolute());
    CHECK(i.cycles == 12 + 6 + 15);
    CHECK(t11::disassemble(i, 0x8000) == "MOV   #000340,@#177776");
    i = t11::decode(0004736);                       // JSR PC,@(SP)+
    CHECK(i.op == t11::Op::jsr && i.reg == 7 && i.dst.mode == t11::autoinc_deferred && i.dst.reg == 6 && i.words == 1);
    i = t11::decode(0077205);                       // SOB R2, back 5 words
    CHECK(i.op == t11::Op::sob && i.reg == 2 && i.branch_target(0x1000) == 0x1002 - 10);
    i = t11::decode(0000101);                       // JMP R1: traps through 4
    CHECK(i.op == t11::Op::jmp && !i.legal && t11::trap_vector(i) == 4);
    i = t11::decode(0070102);                       // MUL: not on the T-11
    CHECK(i.op == t11::Op::mul && !i.legal && t11::trap_vector(i) == 010);
    i = t11::decode(0106427, 0340);                 // MTPS #340
    CHECK(i.op == t11::Op::mtps && i.byte && i.words == 2 && t11::disassemble(i, 0) == "MTPS  #340");
}

// A synthetic program image: words placed at maincpu-region offsets.
struct Image {
    std::array<std::vector<std::uint8_t>, rom::region_count> data;
    std::array<std::vector<bool>, rom::region_count> populated;
    Image() {
        for (std::size_t r = 0; r < rom::region_count; ++r) {
            data[r].assign(rom::region_info(static_cast<rom::Region>(r)).size, 0);
            populated[r].assign(data[r].size(), false);
        }
        // All program ROM present, as zeros, like the real fixed ROM and code banks.
        for (std::uint32_t i = 0x8000; i < 0x30000; ++i) populated[0][i] = true;
    }
    void put(std::uint32_t offset, std::initializer_list<std::uint16_t> words) {
        for (const auto w : words) {
            data[0][offset] = static_cast<std::uint8_t>(w);
            data[0][offset + 1] = static_cast<std::uint8_t>(w >> 8);
            offset += 2;
        }
    }
    rom::RomSet set() const { return rom::RomSet::from_regions(data, populated); }
};

void test_cfg_rom_boundaries() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {000207});
    image.put(0x8100, {000207});

    constexpr unsigned bank2 = 0x10000 + 2 * 0x2000;
    // The last complete two-word JSR in a window returns into the immediately following address region.
    image.put(bank2 + 0x1FFC, {004737, 0x8100});
    auto set = image.set();
    auto program = cfg::Program::analyze(set, {{0x5FFC, 2}, {0x7FFC, 2}});
    CHECK(!program.nodes().contains(cfg::Loc{0x6000, 2}));
    CHECK(!program.return_sites().contains(cfg::Loc{0x6000, 2}));
    CHECK(program.return_sites().contains(cfg::Loc{0x8000, 0}));
    CHECK(!program.return_sites().contains(cfg::Loc{0x8000, 2}));

    // A valid opcode without its immediate operand cannot become translated code or a synthetic jump.
    image.put(0xFFFE, {012707});  // MOV #n,PC: the immediate would be in RAM after wrap
    set = image.set();
    program = cfg::Program::analyze(set, {{0xFFFE, 0}});
    CHECK(!program.nodes().contains(cfg::Loc{0xFFFE, 0}));
    CHECK(std::ranges::any_of(program.findings(), [](const cfg::Finding& f) {
        return f.issue == cfg::Issue::missing_rom && f.at == cfg::Loc{0xFFFE, 0};
    }));

    // A write to window 0's bank at its last instruction does not pick window 1's unknown selector.
    image.put(bank2 + 0x1FFA, {012737, 0x0C00, 0x1400});
    set = image.set();
    program = cfg::Program::analyze(set, {{0x5FFA, 2}});
    const auto& switch_node = program.nodes().at(cfg::Loc{0x5FFA, 2});
    CHECK(switch_node.next.empty() && switch_node.window_entry == 1);
}

void test_cfg_bank_write_lanes() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {0112737, 0x0C, 0x1401, 000137, 0x4100}); // MOVB #0C,@#1401 selects bank 0
    image.put(0x10000 + 0x100, {000207});
    image.put(0x8020, {0112737, 0xFF, 0x1400, 000137, 0x4120}); // low byte leaves bank selector input bits zero
    image.put(0x10000 + 12 * 0x2000 + 0x120, {000207});
    image.put(0x8040, {012767, 0x0C00, static_cast<std::uint16_t>(0x1400 - 0x8046), 000137, 0x4140});
    image.put(0x10000 + 0x140, {000207});
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set, {{0x8020, 0}, {0x8040, 0}});
    CHECK(program.nodes().at(cfg::Loc{0x8006, 0}).target == (cfg::Loc{0x4100, 0}));
    CHECK(program.nodes().at(cfg::Loc{0x8026, 0}).target == (cfg::Loc{0x4120, 12}));
    CHECK(program.nodes().at(cfg::Loc{0x8046, 0}).target == (cfg::Loc{0x4140, 0}));
}

void test_cfg_banked_call_and_vector() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {012737, 0x0400, 0x1400, 004737, 0x8100, 000207}); // select bank 8 and call fixed ROM
    image.put(0x8100, {000137, 0x4100});
    image.put(0x10000 + 8 * 0x2000 + 0x100, {000207});
    image.put(0x8200, {012767, 0x8040, static_cast<std::uint16_t>(0060 - 0x8206), 000207});
    image.put(0x8040, {000002}); // RTI
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set, {{0x8200, 0}});
    CHECK(program.nodes().at(cfg::Loc{0x8100, 0}).target == (cfg::Loc{0x4100, 8}));
    CHECK(program.nodes().at(cfg::Loc{0x800A, 0}).banks_in.b[0] == cfg::Banks::unknown);
    CHECK(program.vector_stores().contains(0060) && program.vector_stores().at(0060).contains(0x8040));
    CHECK(program.functions().contains(cfg::Loc{0x8040, 0}));
}

void test_cfg_seed_file() {
    namespace cfg = qilin::cfg;
    namespace fs = std::filesystem;
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = fs::temp_directory_path() / ("qilin-cfg-seeds-" + std::to_string(nonce) + ".txt");
    {
        std::ofstream out(path, std::ios::binary);
        out << "\xEF\xBB\xBF" "8000 # fixed\r\n 4100/b12 \r\n";
        CHECK(bool(out));
    }
    const auto seeds = cfg::read_seeds(path);
    CHECK(seeds && *seeds == (std::vector<cfg::Loc>{{0x8000, 0}, {0x4100, 12}}));
    fs::remove(path);
}

void test_cfg_value_ranges() {
    namespace cfg = qilin::cfg;
    namespace vrange = qilin::vrange;
    Image image;
    image.put(0x8000, {
        012700, 0xABCD, // MOV #ABCD,R0
        0105000,       // CLRB R0
        0042700, 0xF0FF, // BIC #F0FF,R0
        000207,
    });
    image.put(0x8100, {
        0113700, 0x1000, // MOVB @#1000,R0
        0100401,        // BMI 8108
        000207,
        000207,
    });
    image.put(0x8200, {
        005700,         // TST R0
        0100402,        // BMI 8208
        001401,         // BEQ 8208
        000207,
        000207,
    });
    image.put(0x8300, {
        012700, 1,      // MOV #1,R0
        077002,        // SOB R0,8302 (taken if the decremented value is nonzero)
        000207,
    });
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set, {{0x8100, 0}, {0x8200, 0}, {0x8300, 0}});
    const auto ranges = vrange::analyze(program);
    CHECK(ranges.at(cfg::Loc{0x8006, 0})[0] == (vrange::Interval{0xAB00, 0xAB00}));
    CHECK(ranges.at(cfg::Loc{0x800A, 0})[0] == (vrange::Interval{0x0B00, 0x0B00}));
    CHECK(ranges.at(cfg::Loc{0x8106, 0})[0] == (vrange::Interval{0, 127}));
    CHECK(ranges.at(cfg::Loc{0x8108, 0})[0] == (vrange::Interval{-128, -1}));
    CHECK(ranges.at(cfg::Loc{0x8206, 0})[0] == (vrange::Interval{1, 32767}));
    CHECK(ranges.at(cfg::Loc{0x8306, 0})[0] == (vrange::Interval{0, 0}));
}

void test_cfg() {
    namespace cfg = qilin::cfg;
    Image image;
    // Reset: a loop over R5 = 3..0 through a 4-entry table of PC offsets, as
    // APB's start-up does at 0xF15E; then a call to a register-save helper.
    image.put(0x8000, {
        012705, 3,            // 8000 MOV #3,R5
        010500,               // 8004 MOV R5,R0
        006300,               // 8006 ASL R0
        066007, 0x9000,       // 8008 ADD 9000(R0),PC   (PC after = 800C)
        0x0000,               // 800C (never reached: the table covers 0-3)
    });
    // Table at 0x9000: offsets from 0x800C to 0x8010, 0x8014, 0x8018, 0x801C.
    image.put(0x9000, {0x0004, 0x0008, 0x000C, 0x0010});
    image.put(0x8010, {000240, 000401});   // NOP; BR 8016
    image.put(0x8014, {000240, 000240});   // NOP; NOP -> falls into 8018
    image.put(0x8018, {000240, 000240});
    image.put(0x801C, {000240, 005305, 002361});   // NOP; DEC R5; BGE 8004
    image.put(0x8022, {004137, 0x8100, 000207});   // JSR R1,@#8100; RTS PC
    // The helper at 0x8100 (APB's at 0x81E2).
    image.put(0x8100, {010246, 010146, 016601, 4, 004736, 012602, 012601, 000207});
    // Bank 2 runs in window 0: four absolute calls into 0x4xxx, and a
    // function at 0x4100 that opens with JSR R1,@#8100. Its first words are
    // the bank's entry table: 0x4100, then a non-pointer.
    const std::uint32_t bank2 = 0x10000 + 2 * 0x2000;
    image.put(bank2, {0x4100, 0xffff});
    image.put(bank2 + 0x100, {004137, 0x8100, 004737, 0x4200, 004737, 0x4200, 004737, 0x4200, 004737, 0x4200, 000207});
    image.put(bank2 + 0x200, {000137, 0x6000});   // JMP @#6000: window 1's bank is never set
    // Bank 3 is data.
    image.put(0x10000 + 3 * 0x2000, {0x1234, 0x5678});

    const auto set = image.set();
    const auto program = cfg::Program::analyze(set);
    const auto& nodes = program.nodes();
    const auto table = nodes.find(cfg::Loc{0x8008, 0});
    CHECK(table != nodes.end() && table->second.flow == cfg::Flow::table && table->second.table.size() == 4);
    CHECK(nodes.contains(cfg::Loc{0x8010, 0}) && nodes.contains(cfg::Loc{0x801C, 0}) && !nodes.contains(cfg::Loc{0x800C, 0}));
    CHECK(program.save_helpers().contains(0x8100));
    CHECK(program.bank_windows().contains(2) && program.bank_windows().at(2) == 0 && !program.bank_windows().contains(3));
    CHECK(program.prologue_entries().contains(cfg::Loc{0x4100, 2}));
    CHECK(nodes.contains(cfg::Loc{0x4200, 2}));
    bool unknown_bank = false, unexpected = false;
    for (const auto& f : program.findings()) {
        if (f.issue == cfg::Issue::unknown_bank && f.at == cfg::Loc{0x4200, 2}) unknown_bank = true;
        else if (f.issue != cfg::Issue::computed_call) unexpected = true;
    }
    CHECK(unknown_bank && !unexpected);
}

// A jump table guarded by a BIT mask test, APB's form at 0x8820, and a
// pointer immediate stored by window code into its own window.
void test_cfg_mask_table_and_window_pointer() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {
        013701, 0x0100,       // 8000 MOV @#100,R1       anything
        062701, 020,          // 8004 ADD #20,R1
        032701, 0177740,      // 8008 BIT #177740,R1     Z: R1 < 32
        001402,               // 800C BEQ 8012
        005000,               // 800E CLR R0
        000207,               // 8010 RTS PC
        006301,               // 8012 ASL R1
        000171, 0x9000,       // 8014 JMP @9000(R1)      32 entries, never 33
    });
    for (unsigned k = 0; k < 32; ++k) image.put(0x9000 + 2 * k, {static_cast<std::uint16_t>(0x8200 + 2 * k)});
    image.put(0x9040, {0x8300});   // past the end: never a target
    for (unsigned k = 0; k < 32; ++k) image.put(0x8200 + 2 * k, {000207});
    image.put(0x8300, {0});        // HALT: would be a finding if reached
    // Bank 12 (selected by writing 0) runs at 0x4000 and stores a pointer into itself.
    image.put(0x8100, {005037, 0x1400, 004737, 0x4000, 000207});   // CLR @#012000; JSR PC,@#4000; RTS PC
    const std::uint32_t bank12 = 0x10000 + 12 * 0x2000;
    image.put(bank12, {012737, 0x4100, 0x0200, 000207});           // MOV #4100,@#200; RTS PC
    image.put(bank12 + 0x100, {005200, 000207});                   // 4100: INC R0; RTS PC
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set, {cfg::Loc{0x8100, 0}});
    const auto& table = program.nodes().at(cfg::Loc{0x8014, 0});
    CHECK(table.flow == cfg::Flow::table && table.table.size() == 32 && !table.heuristic_table);
    CHECK(program.nodes().contains(cfg::Loc{0x823E, 0}) && !program.nodes().contains(cfg::Loc{0x8300, 0}));
    CHECK(program.pointer_entries().contains(cfg::Loc{0x4100, 12}));
    CHECK(program.nodes().contains(cfg::Loc{0x4102, 12}));
}

// A byte index minus a constant, bounded by an unsigned compare: the range
// wraps past 0 before the CMP, and the BHI's fall-through still proves 24
// entries (APB's form at 5618 in bank 8).
void test_cfg_wrapped_index() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {
        005001,               // 8000 CLR R1
        0153701, 0x0100,      // 8002 BISB @#100,R1     R1 = 0..255
        010100,               // 8006 MOV R1,R0
        0162700, 024,         // 8008 SUB #24,R0        R0 = -20..235: wraps
        020027, 027,          // 800C CMP R0,#27
        0101003,              // 8010 BHI 8018
        006300,               // 8012 ASL R0
        066007, 0x9000,       // 8014 ADD 9000(R0),PC   (PC after = 8018)
        000207,               // 8018 RTS PC
    });
    for (unsigned k = 0; k < 24; ++k) image.put(0x9000 + 2 * k, {static_cast<std::uint16_t>(0x100 + 4 * k)});
    image.put(0x9030, {0x0001});   // past the end: odd, never a target
    for (unsigned k = 0; k < 24; ++k) image.put(0x8118 + 4 * k, {000240, 000207});
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set);
    const auto& table = program.nodes().at(cfg::Loc{0x8014, 0});
    CHECK(table.flow == cfg::Flow::table && table.table.size() == 24 && !table.heuristic_table);
}

// A proven table outranks a guess: a function found only through a pointer
// in data holds a table whose first target, a three-word CMP, has a third
// word that a later data pointer would make the start of a NEG X(R0), hiding
// the real code after it (APB's table at D5BA and the data word D5D4).
void test_cfg_table_over_guess() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {000777});   // reset: BR .
    image.put(0x8100, {
        013700, 0x0100,       // 8100 MOV @#100,R0
        020027, 3,            // 8104 CMP R0,#3
        0101003,              // 8108 BHI 8110
        006300,               // 810A ASL R0
        066007, 0x9000,       // 810C ADD 9000(R0),PC   (PC after = 8110)
        000207,               // 8110 RTS PC
    });
    image.put(0x9000, {0x00F0, 0x0100, 0x0110, 0x0120});
    image.put(0x8200, {023737, 0x0200, 0x0B30, 000207, 000207});   // CMP @#200,@#5460; RTS; RTS
    for (const std::uint32_t at : {0x8210u, 0x8220u, 0x8230u}) image.put(at, {000207});
    image.put(0xA000, {0x8100, 0x8204});   // data: the function, and the misleading word
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set);
    const auto table = program.nodes().find(cfg::Loc{0x810C, 0});
    CHECK(table != program.nodes().end() && table->second.flow == cfg::Flow::table && table->second.table.size() == 4 &&
          !table->second.heuristic_table);
    CHECK(program.nodes().contains(cfg::Loc{0x8200, 0}) && program.nodes().contains(cfg::Loc{0x8206, 0}));
    CHECK(!program.functions().contains(cfg::Loc{0x8204, 0}) && program.denied_entries().contains(cfg::Loc{0x8204, 0}));
}

// Code nothing reaches, after data in the same gap: a routine that ends
// exactly where known code begins is found (APB's at 9398), and tables of
// powers of two beside code, which decode as RTS R0, BR, BNE..., are not.
void test_cfg_routine_inside_gap() {
    namespace cfg = qilin::cfg;
    Image image;
    image.put(0x8000, {004737, 0x8026, 004737, 0x8034, 000777});   // JSR PC,@#8026; JSR PC,@#8034; BR .
    image.put(0x8010, {0x0080, 0x0100, 0x0200, 0x0400});           // a table, then zeros
    image.put(0x8020, {010100, 006300, 000207});                   // MOV R1,R0; ASL R0; RTS PC: nothing calls it
    image.put(0x8026, {005200, 000207});                           // INC R0; RTS PC
    image.put(0x8030, {0x0100, 0x0080});                           // a table right against code
    image.put(0x8034, {005300, 000207});                           // DEC R0; RTS PC
    const auto set = image.set();
    const auto program = cfg::Program::analyze(set);
    const auto& nodes = program.nodes();
    CHECK(nodes.contains(cfg::Loc{0x8026, 0}) && nodes.contains(cfg::Loc{0x8034, 0}));
    CHECK(program.gap_entries().contains(cfg::Loc{0x8020, 0}) && nodes.contains(cfg::Loc{0x8024, 0}));
    for (const std::uint16_t data : std::array<std::uint16_t, 6>{0x8010, 0x8012, 0x8014, 0x8016, 0x8030, 0x8032}) CHECK(!nodes.contains(cfg::Loc{data, 0}));
    for (const auto& f : program.findings()) CHECK(f.issue != cfg::Issue::overlap);
}

// The board model against MAME's atarisy2.cpp: the latches and the lines they
// drive, the delayed interrupt enable, the 32V and VBLANK interrupts, the
// sound IRQ (not while the 6502 is held in reset), the watchdog, sound-side
// mirrors and main-side byte lanes.
void test_adc_timing() {
    const std::vector<std::uint8_t> main_rom(0x90000), sound_rom(0x10000);
    sys2::Machine machine(main_rom, sound_rom);
    auto read = [&](std::int64_t cycle) {
        machine.main_time = cycle;
        machine.run_events(cycle);
        return machine.main_read16(0x1400);
    };
    machine.inputs.adc[1] = 17;
    CHECK(read(0) == 0xffff);  // no conversion, even with a connected pedal
    machine.main_write8(0x1482, 0);
    CHECK(machine.next_event() == 16);
    CHECK(read(15) == 0xffff);
    CHECK(read(16) == 0xffff);
    CHECK(read(31) == 0xffff);
    CHECK(read(32) == 0xff11); // two ADC clocks before sampling
    machine.inputs.adc[1] = 23;
    CHECK(read(1055) == 0xff11);
    CHECK(read(1056) == 0xff17); // sample again after 64 more ADC clocks
    machine.inputs.adc[1] = 41;
    CHECK(read(2000) == 0xff17); // hold result while idle
    machine.main_write8(0x148a, 0); // disconnected channel 5 must not alias 1
    CHECK(read(2031) == 0xff17);
    CHECK(read(2032) == 0xffff);
    machine.main_write8(0x1482, 0); // restart an in-progress conversion
    CHECK(read(2063) == 0xffff);
    CHECK(read(2064) == 0xff29);
    machine.main_write8(0x1481, 0); // unconnected high data lane cannot strobe
    machine.inputs.adc[1] = 52;
    CHECK(read(2096) == 0xff29);
    CHECK(read(3088) == 0xff34);
}

void test_machine() {
    static_assert(sys2::sound_cycles_at(80000000LL * 500000) == 14318181LL * 500000);
    static_assert(sys2::sound_cycles_at(-80000000LL * 500000) == -14318181LL * 500000);
    const auto long_time = 80000000LL * 500000;
    CHECK(sys2::main_cycles_at(sys2::sound_cycles_at(long_time)) == long_time);
    std::vector<std::uint8_t> main_rom(0x90000, 0), sound_rom(0x10000, 0);
    sys2::Machine m(main_rom, sound_rom);
    CHECK(m.sound_held_in_reset());
    m.main_write16(0x15A0, 0);                 // sound_reset_w(0): the 6502 runs
    CHECK(!m.sound_held_in_reset());
    m.main_write8(0x1681, 0x12);               // the odd byte: not the latch's lane
    CHECK(!m.sound_nmi_line());

    // The interrupt enable takes effect at the next synchronisation.
    m.main_write16(0x1600, 0x000f);
    m.sound_write(0x1874, 0x56);               // reply: CP1 from the enable as it was (0)
    CHECK((m.main_cp_lines() & 2) == 0);
    CHECK((m.main_read16(0x1800) & 0x30) == 0x10 && (m.sound_read(0x1840) & 3) == 2);
    CHECK(m.main_read16(0x1C00) == 0xff56 && (m.main_read16(0x1800) & 0x10) == 0);
    CHECK(m.vpos() == 384 && m.frames() == 0);
    m.run_events(0);                           // applies enable during initial vblank
    CHECK((m.main_cp_lines() & 4) == 0);
    m.main_time = 12800;
    CHECK(m.vpos() == 0);
    m.run_events(m.main_time);                 // line zero follows 32 blank lines
    CHECK((m.main_cp_lines() & 4) != 0);
    m.main_write16(0x15C0, 0);
    CHECK((m.main_cp_lines() & 4) == 0);

    // Command: NMI, IN0 bit 5 and IN1 bit 0 until the 6502 reads it, which clocks CP0.
    m.main_write16(0x1680, 0x1234);
    CHECK(m.sound_nmi_line() && (m.main_read16(0x1800) & 0x20) != 0 && (m.sound_read(0x1840) & 1) == 1);
    CHECK(m.sound_read(0x3C60) == 0x34);       // 0x1860 through mirror bits 10 and 13
    CHECK(!m.sound_nmi_line() && (m.main_cp_lines() & 1) != 0);
    m.main_write16(0x1580, 0);
    CHECK((m.main_cp_lines() & 1) == 0);
    m.sound_write(0x1874, 0x99);
    CHECK((m.main_cp_lines() & 2) != 0);       // CP1 now enabled
    m.main_read16(0x1C00);
    CHECK((m.main_cp_lines() & 2) == 0);

    // VBLANK at line 384: CP3 and a frame.
    m.main_time = 166400;
    m.run_events(m.main_time);
    CHECK((m.main_cp_lines() & 8) != 0 && m.frames() == 1);

    // The 244 Hz sound IRQ, acknowledged at 0x1878; none while the 6502 is held in reset.
    m.main_time = sys2::sound_irq_period;
    m.main_write16(0x1800, 0);                 // keep the watchdog quiet
    m.run_events(m.main_time);
    CHECK(m.sound_irq_line());
    m.sound_write(0x1879, 0);
    CHECK(!m.sound_irq_line());
    m.main_write16(0x15A0, 1);
    m.main_time = 2 * sys2::sound_irq_period;
    m.run_events(m.main_time);
    CHECK(!m.sound_irq_line());

    // The watchdog: a strobe each period keeps it quiet; then it runs out.
    m.main_write16(0x1800, 0);
    CHECK(!m.take_watchdog_expiry());
    m.main_time += sys2::watchdog_period;
    m.run_events(m.main_time);
    CHECK(m.take_watchdog_expiry() && !m.take_watchdog_expiry());

    // Bank select: writing 0 selects bank 12; sound RAM is mirrored at 0x2000.
    m.main_write16(0x1402, 0);
    CHECK(m.bank(1) == 12);
    m.sound_write(0x0123, 0x77);
    CHECK(m.sound_read(0x2123) == 0x77);
}

// The sound program's analysis on a synthetic 6502 ROM: a branch that is
// always taken in front of data, a command dispatcher like APB's (a class
// table and an argument table indexed by the same command, the class picking
// a handler through an RTS jump table, the RTS shared with a plain return), a
// handler dispatching again through the argument, and a callee whose
// argument range makes one of its branches always taken.
void test_sound_cfg() {
    namespace m6502 = qilin::m6502;
    std::vector<std::uint8_t> memory(0x10000, 0x02);   // KIL everywhere: any stray path shows
    const auto put = [&](unsigned address, std::initializer_list<std::uint8_t> bytes) {
        for (const auto b : bytes) memory[address++] = b;
    };
    put(0x4000, {
        0xA9, 0xFF,         // 4000 LDA #$FF
        0xD0, 0x03,         // 4002 BNE $4007 (always taken)
        0x02, 0x02, 0x02,   // 4004 data
        0xAC, 0x00, 0x02,   // 4007 LDY $0200      the command, from RAM
        0xC0, 0x08,         // 400A CPY #$08
        0xB0, 0x14,         // 400C BCS $4022      out of range: return
        0xB9, 0x00, 0x50,   // 400E LDA $5000,Y    its class
        0xC9, 0x02,         // 4011 CMP #$02
        0xB0, 0x0D,         // 4013 BCS $4022      no handler: return
        0x0A, 0xAA,         // 4015 ASL A; TAX
        0xBD, 0x11, 0x50,   // 4017 LDA $5011,X
        0x48,               // 401A PHA
        0xBD, 0x10, 0x50,   // 401B LDA $5010,X
        0x48,               // 401E PHA
        0xB9, 0x08, 0x50,   // 401F LDA $5008,Y    its argument
        0x60,               // 4022 RTS            to the handler, or back
    });
    put(0x5000, {0, 1, 0, 1, 5, 0, 1, 0});                          // classes of commands 0-7
    put(0x5008, {0x10, 0x20, 0x11, 0x21, 0x99, 0x12, 0x22, 0x13});  // arguments
    put(0x5010, {0xFF, 0x40, 0xFF, 0x41});                          // handlers 4100, 4200 (minus one)
    // Class 0: a second RTS table through the argument (0x10-0x13 here).
    put(0x4100, {0x0A, 0xA8, 0xB9, 0x01, 0x51, 0x48, 0xB9, 0x00, 0x51, 0x48, 0x60});
    put(0x5120, {0xFF, 0x42, 0x0F, 0x43, 0x1F, 0x43, 0x2F, 0x43});  // 4300, 4310, 4320, 4330
    put(0x5128, {0xFF, 0x43});                                      // a slot no command reaches: 4400
    for (const unsigned t : {0x4300u, 0x4310u, 0x4320u, 0x4330u}) put(t, {0x60});
    // Class 1: calls 4250 with A = 0x20-0x22; its BCC is always taken.
    put(0x4200, {0x20, 0x50, 0x42, 0x60});
    put(0x4250, {0xC9, 0x23, 0x90, 0x02, 0x02, 0x02, 0x60});
    put(0x4F00, {0x40});                                            // RTI
    put(0xFFFA, {0x00, 0x4F, 0x00, 0x40, 0x00, 0x4F});              // NMI, reset, IRQ

    const auto program = m6502::Program::analyze(memory);
    const auto& nodes = program.nodes();
    CHECK(!nodes.contains(0x4004) && nodes.at(0x4002).always_taken);
    const auto& dispatcher = nodes.at(0x4022);
    CHECK(dispatcher.transfer == m6502::Transfer::table && dispatcher.returns);
    CHECK((dispatcher.table == std::vector<std::uint16_t>{0x4100, 0x4200}));
    CHECK((nodes.at(0x410A).table == std::vector<std::uint16_t>{0x4300, 0x4310, 0x4320, 0x4330}));
    CHECK(!nodes.contains(0x4400) && !nodes.contains(0x4254));
    CHECK(nodes.at(0x4252).always_taken && program.functions().contains(0x4250));
    CHECK(program.findings().empty());
}

void test_sound_cfg_flags() {
    const auto always = [](std::initializer_list<std::uint8_t> body, unsigned branch) {
        std::vector<std::uint8_t> memory(0x10000, 0x02);
        std::copy(body.begin(), body.end(), memory.begin() + 0x4000);
        memory[0x4f00] = 0x40;
        memory[0xfffa] = memory[0xfffc] = memory[0xfffe] = 0;
        memory[0xfffb] = memory[0xffff] = 0x4f;
        memory[0xfffd] = 0x40;
        const auto program = qilin::m6502::Program::analyze(memory);
        const auto at = program.nodes().find(static_cast<std::uint16_t>(0x4000 + branch));
        return at != program.nodes().end() && at->second.always_taken;
    };
    CHECK(always({0xb8, 0xcd, 0x00, 0x02, 0x50, 0x01, 0xea, 0x60}, 4));  // CLV; CMP (unknowns); BVC
    CHECK(always({0x38, 0x2c, 0x00, 0x02, 0xb0, 0x01, 0xea, 0x60}, 4));  // SEC; BIT (unknowns); BCS
    CHECK(always({0xd8, 0x18, 0xa9, 0x7f, 0x69, 0x01, 0x70, 0x01, 0xea, 0x60}, 6));  // ADC overflow
    CHECK(always({0xd8, 0x38, 0xa9, 0x80, 0xe9, 0x01, 0x70, 0x01, 0xea, 0x60}, 6));  // SBC overflow
    CHECK(always({0x38, 0x08, 0x68, 0x29, 0x31, 0xc9, 0x31, 0xf0, 0x01, 0xea, 0x60}, 7));  // PHP forces bits 4:5
    CHECK(always({0xa9, 0xc9, 0x48, 0x28, 0x70, 0x01, 0xea, 0x60}, 4));  // PLP restores V
    CHECK(always({0xad, 0x00, 0x02, 0xc9, 0x80, 0x30, 0x01, 0x60, 0x90, 0x01, 0xea, 0x60}, 8));  // BMI narrows CMP's C
}

} // namespace

void test_video() {
    // MAME's layouts: bits most significant first, planes {0, 4} (and the
    // second half of the region for the 4-bit ones), x in nibbles a byte apart.
    std::vector<std::uint8_t> tiles(0x80000, 0), sprites(0x100000, 0), chars(0x4000, 0);
    tiles[0] = 0x88;            // tile 0, (0, 0): planes 0 and 1
    tiles[0x40000] = 0x80;      // and plane 2 from the second half: pen 14
    tiles[16 + 1] = 0x01;       // tile 1, (7, 0): plane 1 -> pen 4
    chars[16] = 0x80;           // char 1, (0, 0): plane 0 -> pen 2
    chars[2] = 0x08;            // char 0, (0, 1): plane 1 -> pen 1
    sprites[12 + 1] = 0x40;     // sprite 0, (5, 3): plane 0 -> pen 8
    const sys2::Graphics g(tiles, sprites, chars);
    CHECK(g.tile(0)[0] == 14 && g.tile(0)[1] == 0 && g.tile(1)[7] == 4);
    CHECK(g.character(1)[0] == 2 && g.character(0)[8] == 1);
    CHECK(g.sprite(0)[3 * 16 + 5] == 8);

    // RAM all zero: tile 0 everywhere in palette 128, alphanumeric 0 over it
    // (pen 1 at (0, 1) of every cell, palette 64), motion object 0 off the top.
    std::vector<std::uint8_t> main_rom(0x90000, 0), sound_rom(0x10000, 0);
    sys2::Machine m(main_rom, sound_rom);
    auto frame = std::make_unique<sys2::Frame>();
    sys2::render(m, g, *frame, 0, sys2::Frame::height - 1);
    CHECK(frame->pens[0] == 128 + 14 && frame->pens[1] == 128 && frame->pens[8] == 128 + 14);
    CHECK(frame->pens[sys2::Frame::width] == 64 + 1 && frame->pens[8 * sys2::Frame::width + 8] == 128 + 14);
    // Scrolled 3 pixels left: the tile's pen 14 column moves to x = 5.
    m.main_write16(0x1700, 3 << 6);
    sys2::render(m, g, *frame, 0, 0);
    CHECK(frame->pens[5] == 128 + 14 && frame->pens[0] == 128 && frame->pens[8 * sys2::Frame::width] == 128 + 14);

    // Check both clipped tiles and the full tiles for every scroll alignment.
    // This view wraps horizontally, crosses between playfield RAM pages,
    // and starts and ends inside tile rows.
    sys2::VideoPages pages{};
    std::fill_n(pages[0].begin(), 0xc00, std::uint16_t{2}); // blank character
    for (unsigned i = 0; i < 0x1000; ++i) {
        pages[1][i] = static_cast<std::uint16_t>((i & 1) | ((i & 7) << 11));
        pages[2][i] = static_cast<std::uint16_t>((~i & 1) | ((~i & 7) << 11));
    }
    bool playfield_matches = true;
    for (int sx = 1016; sx < 1024; ++sx) {
        constexpr int sy = 253, first = 1, last = 12;
        frame->pens.fill(0xffff);
        sys2::render(sys2::RenderView{pages, sx, sy, {0, 0}}, g, *frame, first, last);
        CHECK(frame->pens[first * sys2::Frame::width - 1] == 0xffff);
        CHECK(frame->pens[(last + 1) * sys2::Frame::width] == 0xffff);
        for (int y = first; y <= last; ++y) {
            const int ty = y + sy;
            for (int x = 0; x < static_cast<int>(sys2::Frame::width); ++x) {
                const int tx = (x + sx) & 1023;
                const int index = (ty / 8) * 128 + tx / 8;
                const auto tile = pages[1 + (index >> 12)][index & 0xfff];
                const int expected = 128 + ((tile >> 11) & 7) * 16 + g.tile(tile & 1)[(ty & 7) * 8 + (tx & 7)];
                playfield_matches &= frame->pens[y * sys2::Frame::width + x] == expected;
            }
        }
    }
    CHECK(playfield_matches);

    // Alpha cells on either side of a band boundary have distinct palettes.
    // A band that starts and ends partway through a row clips its masks.
    pages[1].fill(0);
    pages[2].fill(0);
    pages[0][0] = (3 << 13) | 1;
    pages[0][1] = 5 << 13;
    pages[0][64] = (2 << 13) | 1;
    pages[0][65] = 6 << 13;
    frame->pens.fill(0xffff);
    constexpr unsigned width = sys2::Frame::width;
    sys2::render(sys2::RenderView{pages, 0, 0, {0, 0}}, g, *frame, 1, 8);
    CHECK(frame->pens[0] == 0xffff && frame->pens[9 * width + 8] == 0xffff);
    CHECK(frame->pens[width] == 128 && frame->pens[width + 8] == 64 + 5 * 4 + 1);
    CHECK(frame->pens[8 * width] == 64 + 2 * 4 + 2 && frame->pens[8 * width + 8] == 128 + 14);

    // The two colour conversions agree, rotation included.
    frame->pens[3] = 200;
    m.main_write16(0x1000 + 200 * 2, 0xf84f);   // RRRRGGGGBBBBIIII: a bright red-orange
    m.main_write16(0x1000 + 128 * 2, 0x123c);
    CHECK(m.palette().color(200).red > m.palette().color(200).green && m.palette().color(128).blue > 0);
    const auto rgba = sys2::to_rgba(*frame, m.palette());
    std::vector<std::uint32_t> bgra(sys2::Frame::width * sys2::Frame::height);
    sys2::to_bgra(*frame, m.palette(), bgra.data());
    bool same = true;
    for (std::size_t i = 0; i < bgra.size(); ++i) {
        const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(&bgra[i]);
        same = same && p[0] == rgba[i * 4 + 2] && p[1] == rgba[i * 4 + 1] && p[2] == rgba[i * 4] && p[3] == 255;
    }
    CHECK(same);

    // Partial updates as MAME's screen makes them: a request from vblank
    // (line 384 on) draws nothing, the next frame starting at line 0. APB
    // links motion object 0 to the top half's list at line ~392 and to the
    // bottom half's at ~194; drawing the whole next frame at 392 showed it
    // with the list about to be replaced, and cars vanished.
    sys2::Video video(g);
    m.main_write16(0x1700, 0);
    (void)m.main_read16(0x8000);                 // the slapstic to bank 0: motion objects at 0x3800
    (void)m.main_read16(0x8080);
    CHECK(m.video().bank() == 0);
    m.main_write16(0x3808 + 0, static_cast<std::uint16_t>(396 << 6));   // object 1: sprite 0 at line 100,
    m.main_write16(0x3808 + 2, 0);
    m.main_write16(0x3808 + 4, static_cast<std::uint16_t>(50 << 6));    // x 50, linking back to 0
    m.main_write16(0x3808 + 6, 0);
    m.main_write16(0x3806, 1 << 3);              // object 0 links to it
    video.draw_through(m, 392);                  // in vblank: nothing drawn
    CHECK(video.bands() == 0);
    m.main_write16(0x3806, 0);                   // the list replaced before line 0: empty
    video.draw_through(m, 50);
    video.vblank(m);
    CHECK(video.bands() == 2 && video.frame().pens[103 * sys2::Frame::width + 55] == 128);
    video.draw_through(m, 120);                  // the object's list for lines 0-120
    m.main_write16(0x3806, 1 << 3);
    video.draw_through(m, 400);                  // vblank again: ignored
    video.vblank(m);
    CHECK(video.bands() == 4 && video.frame().pens[103 * sys2::Frame::width + 55] == 128);
    m.main_write16(0x3806, 1 << 3);
    video.vblank(m);
    CHECK(video.frame().pens[103 * sys2::Frame::width + 55] == 8);   // sprite 0's pen 8 at (5, 3)
    // Object crosses the top-left edge: only in-bounds pointers may be
    // formed, even when visible pixels begin inside a clipped sprite.
    m.main_write16(0x3808, static_cast<std::uint16_t>(499 << 6));
    m.main_write16(0x380a, 0);
    m.main_write16(0x380c, static_cast<std::uint16_t>(1019 << 6));
    m.main_write16(0x380e, 0x4000);
    sys2::render(m, g, *frame, 0, 0);
    CHECK(frame->pens[0] == 8);
    m.main_write16(0x380a, 0x4000);
    sys2::render(m, g, *frame, 0, 0);
    CHECK(frame->pens[5] == 8);

}

void test_audio() {
    // A pure tone: channel 1, AUDF 99, the 64 kHz clock: the output flips
    // every 100 ticks of 28 cycles.
    sys2::PokeySound tone;
    tone.write(15, 0x03);   // SKCTL: out of reset
    tone.write(0, 99);
    tone.write(1, 0xaf);    // pure tone, volume 15
    for (int i = 0; i < 28 * 600; ++i) tone.step();   // past the counters' first wrap from power-on
    unsigned flips = 0, last = tone.output();
    for (int i = 0; i < 28 * 100 * 40; ++i) {
        tone.step();
        if (tone.output() != last) ++flips, last = tone.output();
    }
    CHECK(flips >= 39 && flips <= 41);

    // run(n) is n steps, whatever the registers: random writes at random times.
    sys2::PokeySound a, b;
    std::uint64_t x = 12345;
    auto next = [&] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; };
    bool same = true;
    for (int round = 0; round < 3000 && same; ++round) {
        const unsigned reg = static_cast<unsigned>(next() % 10);
        const auto value = static_cast<std::uint8_t>(next());
        const unsigned r = reg == 9 ? 15 : reg;   // AUDF/AUDC 1-4, AUDCTL, SKCTL
        std::uint8_t v = r == 15 ? static_cast<std::uint8_t>(value & 0x1b) : r == 8 ? static_cast<std::uint8_t>(value & (next() % 4 ? 0x9f : 0xff)) : value;
        if (r == 1) v |= 1;   // channel 1 always audible: a silent POKEY isn't run (checked below)
        a.write(r, v);
        b.write(r, v);
        const int n = static_cast<int>(next() % 3000);
        std::uint32_t stepped = 0;
        for (int i = 0; i < n; ++i) {
            a.step();
            stepped += std::min(a.output() * (32767u / 11 / 4), 32767u);
        }
        same = stepped == b.run(n) && a.output() == b.output();
    }
    CHECK(same);
    // Silent (every channel's volume 0, nothing forced): no output, for any length.
    sys2::PokeySound quiet;
    quiet.write(15, 0x07);
    quiet.write(8, 0x78);
    for (unsigned r = 0; r < 8; ++r) quiet.write(r, 0);
    CHECK(quiet.run(1 << 30) == 0 && quiet.output() == 0);

    // The YM2151 through the board: a key-on makes sound; the mixer latch scales it.
    sys2::Audio audio;
    std::int64_t t = 0;
    auto ym = [&](std::uint8_t reg, std::uint8_t value) {
        audio.ym_write(false, reg, t += 64);
        audio.ym_write(true, value, t += 64);
    };
    for (std::uint8_t op = 0; op < 4; ++op) {
        ym(static_cast<std::uint8_t>(0x60 + op * 8), op == 3 ? 0x00 : 0x7f);   // total level: only the carrier
        ym(static_cast<std::uint8_t>(0x80 + op * 8), 0x1f);                    // attack rate
        ym(static_cast<std::uint8_t>(0x40 + op * 8), 0x01);                    // multiple
        ym(static_cast<std::uint8_t>(0xe0 + op * 8), 0x0f);                    // release
    }
    ym(0x20, 0xc7);   // channel 0: both sides, algorithm 7
    ym(0x28, 0x4a);   // a note
    ym(0x08, 0x78);   // key on, all operators
    audio.advance(t += 32 * 2000);
    int peak = 0;
    for (const auto v : audio.frames()) peak = std::max(peak, std::abs(int{v}));
    CHECK(peak > 1000);
    audio.frames().clear();
    audio.mixer_write(0x00, t);   // every volume resistor in: quieter
    audio.advance(t += 32 * 2000);
    int quieter = 0;
    for (const auto v : audio.frames()) quieter = std::max(quieter, std::abs(int{v}));
    CHECK(quieter > 0 && quieter < peak);
}

void test_speech() {
    // APB's wiring: a byte into the latch, /WS low, wait for /READY, /WS
    // high. /READY goes inactive at /WS low and comes back 16 chip clocks
    // later (256 main cycles at the 625 kHz clock), when the chip takes the
    // byte; with the FIFO full, only once the chip has spoken some.
    sys2::Speech speech;
    int peak = 0;
    std::uint64_t made = 0;
    speech.on_sample = [&](std::int16_t v, std::int64_t) { peak = std::max(peak, std::abs(int{v})); ++made; };
    std::int64_t t = 1000;
    auto write = [&](std::uint8_t value) {   // returns the main cycles /READY was inactive
        speech.data_w(value, t);
        speech.wsq_w(0, t += 4);
        const std::int64_t from = t;
        while (speech.not_ready(t)) ++t;
        speech.wsq_w(1, t += 4);
        return t - 4 - from;
    };
    CHECK(!speech.not_ready(t));
    CHECK(write(0x60) == 256);   // speak external
    // Bytes go into the 16-byte FIFO in 16 clocks each; nine start the
    // speech; once it's full, a write waits for the chip to speak some.
    bool quick = true;
    for (int i = 0; i < 9; ++i) quick = quick && write(0x5a) == 256;
    CHECK(quick);
    std::int64_t longest = 0;
    for (int i = 0; i < 12; ++i) longest = std::max(longest, write(0x5a));
    CHECK(longest > 10'000);
    speech.advance(t + 2'000'000);   // 0.2 s of speech from the FIFO
    CHECK(made > 1000 && peak > 100);
}

// The wheel, the stick and the pedal arithmetic (recomp/runtime/app/controls.hpp).
void test_controls() {
    using namespace qilin::controls;
    // A wrapping axis whose cycle (-1 to 1) is one turn, at 160 counts a turn: a quarter turn
    // right (half of the axis) is 40 counts.
    Wheel wheel({360, 160, false});
    CHECK(wheel.update(0) == 0);                       // the first reading only sets where it is
    int total = 0;
    for (int i = 1; i <= 50; ++i) total += wheel.update(0.5 * i / 50);
    CHECK(total == 40);
    CHECK(wheel.update(0.5) == 0);                     // held still: nothing (there is no lock to spin at)
    for (int i = 49; i >= 0; --i) total += wheel.update(0.5 * i / 50);
    CHECK(total == 0);                                 // back to where it started, nothing lost or gained
    // Slow turns aren't lost to rounding: 1000 tiny steps add up.
    Wheel slow({360, 160, false});
    slow.update(0);
    total = 0;
    for (int i = 1; i <= 1000; ++i) total += slow.update(0.5 * i / 1000);
    CHECK(total == 40);
    // Held at an end of the axis, nothing either.
    Wheel held({360, 160, false});
    held.update(1.0);
    CHECK(held.update(1.0) == 0);
    Wheel inverted({360, 160, true});
    inverted.update(0);
    CHECK(inverted.update(0.1) < 0);
    // Crossing the axis's seam keeps the same direction.
    Wheel continuous({360, 160, false});
    continuous.update(0.75);
    CHECK(continuous.update(-0.75) == 40);
    CHECK(continuous.update(-0.95) == -16);
    CHECK(continuous.update(-0.95) == 0);
    // Three complete turns between frames: all input events count even
    // though the last position is identical to the first.
    continuous.reset();
    continuous.update(0);
    for (int i = 1; i <= 48; ++i) {
        double axis = std::fmod(i / 8.0, 2.0);
        if (axis >= 1) axis -= 2;
        continuous.observe(axis);
    }
    CHECK(continuous.update(0) == 480);
    Wheel reversed_wrap({360, 160, true});
    reversed_wrap.update(0.75);
    CHECK(reversed_wrap.update(-0.75) == -40);
    // Degrees per cycle scale it: an axis cycling every two turns counts twice as much.
    Wheel two_turns({720, 160, false});
    two_turns.update(0);
    CHECK(two_turns.update(0.5) == 80);
    // A physical-angle provider has no finite SDL axis range. Its first
    // reading/reconnection is a baseline, including a large turn count.
    Wheel physical;
    CHECK(physical.update_degrees(36000) == 0);
    CHECK(physical.update_degrees(36360) == 160);
    CHECK(physical.update_degrees(36000) == -160);
    CHECK(physical.update_degrees(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(physical.update_degrees(-72000) == 0);
    CHECK(physical.update_degrees(-71640) == 160);
    physical.reset();
    CHECK(physical.update_degrees(0) == 0);
    // Measuring one full turn works even when it ends on its starting
    // reading: signed travel includes the seam, rather than end minus start.
    AxisTravel measured;
    measured.reset();
    measured.observe(0);
    for (int i = 1; i <= 16; ++i) {
        double axis = std::fmod(i / 8.0, 2.0);
        if (axis >= 1) axis -= 2;
        measured.observe(axis);
    }
    CHECK(measured.travel() == 2 && 720 / measured.travel() == 360);
    // A stick: nothing inside the dead zone, the full rate (3) at full
    // deflection, and the curve: half way over is (0.35 / 0.85)^2 = 17% of it,
    // 5 counts in 10 frames. Straight (curve 1), 41%: 12. Keys: as asked.
    Rate stick;
    CHECK(stick.update(0.1) == 0);
    CHECK(stick.update(1.0) == 3);
    CHECK(stick.update(-1.0) == -3);
    int half = 0;
    for (int i = 0; i < 10; ++i) half += stick.update(0.5);
    CHECK(half == 5);
    Rate straight;
    straight.curve = 1;
    int straight_half = 0;
    for (int i = 0; i < 10; ++i) straight_half += straight.update(0.5);
    CHECK(straight_half == 12);
    Rate keys;
    int key_counts = 0;
    for (int i = 0; i < 10; ++i) key_counts += keys.update_linear(-0.6);
    CHECK(key_counts == -18);
    // Pedals: a reversed one (1 released, -1 floored), the dead zones, APB's inverted ADC.
    const PedalSettings reversed{1, -1, 0.04};
    CHECK(pedal_travel(1, reversed) == 0);
    CHECK(pedal_travel(-1, reversed) == 1);
    CHECK(pedal_travel(0.98, reversed) == 0);
    CHECK(std::abs(pedal_travel(0, reversed) - 0.5) < 1e-9);
    CHECK(pedal_adc(0) == 0x3f);
    CHECK(pedal_adc(1) == 0);
    const PedalSettings flat{0.5, 0.5, 0.04};
    CHECK(pedal_travel(0.7, flat) == 0);              // uncalibrated: no throttle, not a stuck one
    const double invalid = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    AxisTravel interrupted;
    interrupted.observe(0.75);
    CHECK(interrupted.observe(invalid) == 0 && interrupted.observe(infinity) == 0);
    CHECK(interrupted.observe(-0.75) == 0.5 && interrupted.travel() == 0.5);
    Wheel bad_calibration({invalid, -2, false});
    CHECK(bad_calibration.update(0) == 0 && bad_calibration.update(0.5) == 40);
    Rate invalid_events;
    invalid_events.counts_at_full = 1.5;
    CHECK(invalid_events.update_linear(0.5) == 0);
    CHECK(invalid_events.update_linear(invalid) == 0 && invalid_events.update(infinity) == 0);
    CHECK(invalid_events.update_linear(0.5) == 1);
    invalid_events.counts_at_full = infinity;
    CHECK(invalid_events.update_linear(1) == 0);
    invalid_events.counts_at_full = 1;
    CHECK(invalid_events.update_linear(0.5) == 1);
    Rate malformed_curve;
    malformed_curve.deadzone = -0.5;
    malformed_curve.curve = invalid;
    CHECK(malformed_curve.update(0) == 0 && malformed_curve.update(0.5) == 0);
    Rate overspeed;
    overspeed.counts_at_full = 1e12;
    CHECK(overspeed.update_linear(1) == std::numeric_limits<int>::max());
    CHECK(overspeed.update_linear(-1) == std::numeric_limits<int>::min());
    CHECK(pedal_travel(invalid, reversed) == 0);
    CHECK(pedal_travel(0.5, {invalid, 1.0, 0.1}) == 0);
    CHECK(pedal_travel(1, {-1, 1, 8}) == 1 && pedal_travel(-1, {-1, 1, 8}) == 0);
    CHECK(pedal_travel(0, {-1, 1, invalid}) == 0.5);
    CHECK(pedal_adc(invalid) == 0x3f && pedal_adc(infinity) == 0x3f);
}

void test_movies_and_profiles() {
    namespace fs = std::filesystem;
    const auto dir = (fs::temp_directory_path() / "qilin-movie-tests").concat("-" + std::to_string(std::random_device{}()));
    fs::remove_all(dir); fs::create_directories(dir);
    const auto utf8 = (dir / fs::path(u8"session-é.qir")).u8string();
    const std::string path(utf8.begin(), utf8.end());
    std::array<std::uint8_t, 512> eeprom; eeprom.fill(0x37);
    sys2::Inputs initial, chosen;
    initial.in0 = 0x7fff; initial.adc[1] = 63;
    {
        qilin::movie::Writer writer;
        CHECK(writer.open(path, eeprom, initial));
        chosen = initial; chosen.leta[0] = 250; chosen.adc[1] = 12;
        CHECK(writer.frame(1, chosen));
        chosen.leta[0] = 5; chosen.in1 = 0xb0;
        CHECK(writer.frame(2, chosen));
        CHECK(writer.finish(3));
    }
    qilin::movie::Reader reader;
    CHECK(reader.load(path) && !reader.interrupted() && reader.duration() == 3);
    CHECK(reader.eeprom() == eeprom && !reader.version().empty());
    sys2::Inputs got;
    reader.apply(0, got); CHECK(got.in0 == 0x7fff && got.adc[1] == 63);
    reader.apply(1, got); CHECK(got.leta[0] == 250 && got.adc[1] == 12);
    reader.apply(2, got); CHECK(got.leta[0] == 5 && got.in1 == 0xb0);
    { qilin::movie::Writer duplicate; CHECK(!duplicate.open(path, eeprom, initial)); }
    CHECK(reader.load(path));   // exclusive creation preserved the original
    const auto interrupted = (dir / "interrupted.qir").string();
    { qilin::movie::Writer writer; CHECK(writer.open(interrupted, eeprom, initial)); CHECK(writer.frame(1, chosen)); }
    CHECK(reader.load(interrupted) && reader.interrupted() && reader.duration() == 2);
    { std::ofstream tail(interrupted, std::ios::binary | std::ios::app); tail << 'F' << "short"; }
    CHECK(reader.load(interrupted) && reader.interrupted() && reader.duration() == 2);
    // A tail of zeros (a file system's fill after a power cut): the frames before it replay.
    const auto zeroed = (dir / "zeroed.qir").string();
    { qilin::movie::Writer writer; CHECK(writer.open(zeroed, eeprom, initial)); CHECK(writer.frame(1, chosen)); }
    { std::ofstream tail(zeroed, std::ios::binary | std::ios::app); tail << std::string(4096, '\0'); }
    CHECK(reader.load(zeroed) && reader.interrupted() && reader.duration() == 2);
    { std::ofstream tail(zeroed, std::ios::binary | std::ios::app); tail << 'x'; }   // (something after the zeros: damage)
    CHECK(!reader.load(zeroed));
    // The zeros starting part way through a record (a block's fill rarely starts at a record): the frames before it replay.
    const auto mid_record = (dir / "mid-record.qir").string();
    {
        qilin::movie::Writer writer;
        CHECK(writer.open(mid_record, eeprom, initial));
        CHECK(writer.frame(1, chosen) && writer.frame(2, chosen));
    }
    {
        const auto size = static_cast<std::streamoff>(fs::file_size(fs::path(std::u8string(mid_record.begin(), mid_record.end()))));
        std::fstream file(mid_record, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(size - 10);
        file << std::string(10, '\0') << std::string(4000, '\0');
    }
    CHECK(reader.load(mid_record) && reader.interrupted() && reader.duration() == 2);
    { std::ofstream tail(mid_record, std::ios::binary | std::ios::app); tail << 'x'; }   // (not zeros to the end: damage)
    CHECK(!reader.load(mid_record) && reader.error().find("checksum") != std::string::npos);
    const auto damaged = (dir / "damaged.qir").string();
    fs::copy_file(fs::path(std::u8string(path.begin(), path.end())), damaged);
    { std::fstream file(damaged, std::ios::binary | std::ios::in | std::ios::out); file.seekp(580); file.put('X'); }
    CHECK(!reader.load(damaged) && reader.error().find("checksum") != std::string::npos);
    // Ended before the first game frame: no file a replay would refuse, and --record can be given again.
    const auto empty = (dir / "empty.qir").string();
    {
        qilin::movie::Writer writer;
        CHECK(writer.open(empty, eeprom, initial));
        CHECK(!writer.finish(0) && writer.error().find("nothing was recorded") != std::string::npos);
        CHECK(!fs::exists(fs::path(std::u8string(empty.begin(), empty.end()))));
        CHECK(writer.open(empty, eeprom, initial) && writer.frame(1, chosen) && writer.finish(2));
    }
    const auto order = (dir / "order.qir").string();
    { qilin::movie::Writer writer; CHECK(writer.open(order, eeprom, initial)); CHECK(!writer.frame(2, chosen)); }
    CHECK(reader.load(order) && reader.interrupted());
    qilin::profile::Profiler profiler;
    using namespace std::chrono;
    profiler.add(qilin::profile::Stage::video, milliseconds(1));
    profiler.add(qilin::profile::Stage::video, milliseconds(2));
    profiler.add(qilin::profile::Stage::video, milliseconds(3));
    profiler.add(qilin::profile::Stage::audio_worker, milliseconds(2));
    profiler.add(qilin::profile::Stage::audio_worker, milliseconds(6));
    const auto report = (dir / "profile.txt").string();
    CHECK(profiler.save(report, "test renderer"));
    std::ifstream in(report); std::string text((std::istreambuf_iterator<char>(in)), {}); in.close();
    CHECK(text.find("video_cpu\t3\t6.0000\t2.0000\t2.0000\t3.0000\t3.0000\t3") != std::string::npos);
    CHECK(text.find("audio_worker\t2\t8.0000\t4.0000\t4.0000\t6.0000\t6.0000\t2") != std::string::npos);
    const auto base = qilin::profile::Profiler::Clock::time_point{} + seconds(1);
    profiler.begin_frame(base, 40);
    profiler.end_frame(base + milliseconds(1));
    profiler.begin_frame(base + milliseconds(20), 41);
    profiler.end_frame(base + milliseconds(25));
    profiler.begin_frame(base + milliseconds(50), 42);
    profiler.end_frame(base + milliseconds(55));
    profiler.begin_frame(base + milliseconds(130), 43);
    profiler.reset_interval(); // a long menu pause must not become a stall
    profiler.begin_frame(base + seconds(10), 44);
    CHECK(profiler.save(report, "stalls"));
    std::ifstream stall_report(report); text.assign(std::istreambuf_iterator<char>(stall_report), {}); stall_report.close();
    CHECK(text.find("Frame intervals above 25 / 50 ms: 2 / 1") != std::string::npos);
    CHECK(text.find("43\t80.0000\t75.0000") != std::string::npos);
    CHECK(text.find("42\t30.0000\t25.0000") != std::string::npos);
    fs::remove_all(dir);
}

void test_wav_clock() {
    namespace fs = std::filesystem;
    const auto path = (fs::temp_directory_path() / (std::to_string(std::random_device{}()) + "-qilin-clock-test.wav")).string();
    constexpr int input_count = 55931;
    std::vector<std::int16_t> pcm(input_count * 2);
    for (int i = 0; i < input_count; ++i) {
        pcm[i * 2] = static_cast<std::int16_t>(std::lround(10000 * std::sin(2 * 3.14159265358979323846 * 1000 * i / qilin::sys2::Audio::sample_rate)));
        pcm[i * 2 + 1] = 1234;   // unity DC gain, independent stereo channels
    }
    CHECK(qilin::tools::write_wav(path, pcm, 55930, 14318181, 256));
    const std::size_t expected = static_cast<std::size_t>(input_count) * 55930 * 256 / 14318181;
    CHECK(fs::file_size(path) == 44 + expected * 4);
    std::ifstream in(path, std::ios::binary);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(fs::file_size(path)));
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    CHECK(bytes[24] == (55930 & 255) && bytes[25] == (55930 >> 8));
    auto read = [&](std::size_t frame, std::size_t ch) {
        const auto at = 44 + frame * 4 + ch * 2;
        return static_cast<std::int16_t>(bytes[at] | (bytes[at + 1] << 8));
    };
    for (std::size_t i = 32; i + 32 < expected; ++i) {
        const double ideal = 10000 * std::sin(2 * 3.14159265358979323846 * 1000 * static_cast<double>(i) / 55930);
        CHECK(std::abs(read(i, 0) - ideal) < 3);
        CHECK(read(i, 1) == 1234);
    }
    in.close();
    CHECK(!qilin::tools::write_wav(path, pcm, 0));
    CHECK(!qilin::tools::write_wav(path, pcm, 55930, 14318181, 0));
    pcm.push_back(0);
    CHECK(!qilin::tools::write_wav(path, pcm, 55930));
    fs::remove(path);
}

void test_script() {
    qilin::tools::Script script;
    sys2::Inputs input;
    CHECK(script.option("--steer", "-1") && script.error().empty());
    script.apply(1, input);
    CHECK(input.leta[0] == 255);
    CHECK(script.option("--pedal", "63"));
    script.apply(2, input);
    CHECK(input.adc[1] == 63 && input.leta[0] == 254);
    for (const auto& bad : {"-129", "128", "1junk", "1.5", "99999999999999999999999", ""}) {
        qilin::tools::Script rejected;
        CHECK(rejected.option("--steer", bad) && !rejected.error().empty());
    }
    for (const auto& option : {"--coin", "--pedal", "--monkey", "--test-switch", "--press"}) {
        qilin::tools::Script rejected;
        CHECK(rejected.option(option, "junk") && !rejected.error().empty());
    }
    qilin::tools::Script invalid_pedal;
    CHECK(invalid_pedal.option("--pedal", "64") && !invalid_pedal.error().empty());
    qilin::tools::Script press;
    CHECK(press.option("--press", "8:12") && press.error().empty());
    press.apply(11, input); CHECK((input.in0 & 8) != 0);
    press.apply(12, input); CHECK((input.in0 & 8) == 0);
    press.apply(22, input); CHECK((input.in0 & 8) != 0);
}

void test_pokey_random() {
    sys2::Pokey chip;
    CHECK(chip.read(10, 0, 1000) == 255);   // reset holds index zero
    chip.write(15, 3, 1000);
    // Independent bit-by-bit polynomial oracle (MAME 0.264 poly_init_9_17),
    // one complete period; the production model jumps directly by time.
    std::uint32_t state = 0x1ffff;
    for (int cycle = 0; cycle <= 131071; ++cycle) {
        const unsigned old_bit0 = state & 1;
        const unsigned bit7 = ((state >> 8) ^ (state >> 13)) & 1;
        state >>= 1;
        state = (state & ~(1u << 7)) | (bit7 << 7) | (old_bit0 << 16);
        CHECK(chip.read(10, 0, 1000 + cycle) == static_cast<std::uint8_t>(state >> 8));
    }
    chip.write(15, 0, 140000);
    CHECK(chip.read(10, 0, 900000) == 255);
    chip.write(8, 0x80, 900000);   // nine-bit mode, still held in reset
    CHECK(chip.read(10, 0, 900001) == 255);
    chip.write(15, 3, 900001);
    state = 511;
    for (int cycle = 0; cycle <= 511; ++cycle) {
        state = (state >> 1) | (((state ^ (state >> 5)) & 1) << 8);
        CHECK(chip.read(10, 0, 900001 + cycle) == static_cast<std::uint8_t>(state));
    }
    const auto copied = chip;
    CHECK(copied.read(10, 0, 10000000000LL) == chip.read(10, 0, 10000000000LL));
    sys2::Pokey fresh;
    CHECK(fresh.read(10, 0, 10000000000LL) == 255);   // separate chips don't share phase
    CHECK(chip.read(8, 0x37, 10000000000LL) == 0x37);
}

void test_audio_worker(bool threaded) {
    using namespace qilin::sys2;
    AudioWorker::refuse_thread = !threaded;   // (none to be had: submit mixes itself, the same samples)
    std::vector<std::int16_t> expected, actual;
    Audio reference;
    AudioWorker worker([&](std::span<const std::int16_t> pcm) {
        actual.insert(actual.end(), pcm.begin(), pcm.end()); return true;
    });
    // Ordered changes to every sink interface, split into many batches so
    // queue backpressure and vector reuse are exercised as well as mixing.
    for (int frame = 0; frame < 200; ++frame) {
        const std::int64_t time = static_cast<std::int64_t>(frame) * 30000;
        auto writes = [&](Machine::SoundSink& sink) {
            sink.ym_reset(frame % 7 != 0, time);
            sink.mixer_write(static_cast<std::uint8_t>(frame), time + 1);
            sink.pokey_write(frame % 2, 0, static_cast<std::uint8_t>(frame), time + 2);
            sink.pokey_write(frame % 2, 1, 0xaf, time + 3);
            sink.ym_write(false, 0x20, time + 4);
            sink.ym_write(true, 0xc7, time + 5);
            sink.speech_sample(static_cast<std::int16_t>((frame % 2 ? -1 : 1) * 12000), main_cycles_at(time + 6));
        };
        writes(reference); writes(worker);
        reference.advance_batch(time + 29999);
        expected.insert(expected.end(), reference.frames().begin(), reference.frames().end());
        reference.frames().clear();
        CHECK(worker.submit(time + 29999));
    }
    CHECK(worker.drain());
    CHECK(!expected.empty() && expected == actual);
    worker.finish(); worker.finish();
    CHECK(!worker.submit(6000000));
    // A failed output wakes a blocked producer/drainer and shuts down cleanly.
    AudioWorker rejected([](std::span<const std::int16_t>) { return false; });
    const bool taken = rejected.submit(30000);
    CHECK(taken || !threaded);
    CHECK(!rejected.drain());
    CHECK(!rejected.error().empty());
    CHECK(!rejected.submit(60000));
    AudioWorker::refuse_thread = false;
}

// The renderer's decisions that need no graphics card.
void test_window_and_card() {
    using namespace qilin::gfx;
    const auto id = [](std::uint8_t n) { std::array<std::uint8_t, 16> u{}; u[0] = n; return u; };
    const auto chosen = [](std::vector<Card> cards, const std::string& wanted) {
        label_cards(cards);
        const int at = choose_card(cards, wanted);
        return at < 0 ? std::string("none") : cards[static_cast<std::size_t>(at)].label + "/" + std::to_string(cards[static_cast<std::size_t>(at)].id[0]);
    };
    const Card fast{"Fast", id(1), false, 4}, twin{"Fast", id(2), false, 4}, lesser{"Small", id(3), false, 3}, cpu{"llvmpipe", id(4), true, 1};
    Card broken = lesser;
    broken.score = 0;
    CHECK(chosen({fast, lesser, cpu}, "") == "Fast/1" && chosen({cpu, lesser, fast}, "Small") == "Small/3" && chosen({broken, fast}, "Small") == "Fast/1");
    CHECK(chosen({fast, lesser, twin}, "Fast (2)") == "Fast (2)/2" && chosen({fast, fast}, "Fast (2)") == "Fast/1");
    CHECK(chosen({broken, cpu}, "") == "/4" && chosen({broken}, "") == "none");

    // Frames that don't reach the window: said after three seconds, and when they do again.
    const auto at = [](int ms) { return ShowWatch::Time{} + std::chrono::hours(1) + std::chrono::milliseconds(ms); };
    ShowWatch w;
    CHECK(w.shown(at(0)).empty() && w.missed(at(10), "x").empty() && w.shown(at(20)).empty());
    CHECK(w.missed(at(100), "x").empty() && !w.remake(at(2000)) && w.remake(at(2100)) && !w.remake(at(2200)));
    CHECK(!w.missed(at(3200), "x").empty() && w.missed(at(3300), "x").empty() && !w.remake(at(6000)) && w.remake(at(6100)));
    CHECK(w.shown(at(7100)) == "frames reach the window again, after 7.0 s");
    (void)w.missed(at(8000), "x"), w.idle();
    CHECK(w.missed(at(20000), "x").empty());   // minimised meanwhile: counted from here
    int said = 0;
    for (int i = 0; i < 60; ++i) said += !w.made_again(at(30000 + i * 16), "out of date").empty();
    for (int i = 0; i < 60; ++i) said += !w.made_again(at(60000 + i * 1000), "ok").empty();
    CHECK(said == 1);

    // A lost surface: tried ten times a second for half a minute; time asleep isn't trying.
    SurfaceTries tries;
    CHECK(tries.due(at(0)) && !tries.losing() && tries.lost(at(0)) && tries.losing() && !tries.due(at(50)) && tries.due(at(100)));
    bool going = true;
    for (int ms = 100; ms < 30000; ms += 100) going = going && tries.lost(at(ms));
    CHECK(going && !tries.lost(at(30000)));
    CHECK(tries.lost(at(90000)) && tries.lost(at(90100)));   // (a minute with no try between: from the start)
    tries.shown();
    CHECK(!tries.losing() && tries.due(at(90101)));
}

void test_persistence() {
    namespace fs = std::filesystem;
    using qilin::persist::Eeprom;
    const auto dir = (fs::temp_directory_path() / "qilin-persistence-tests").concat("-" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto path = (dir / "eeprom.bin").string();
    Eeprom::Bytes original{}, next{}, loaded;
    original.fill(0x55); next.fill(0xaa); loaded.fill(0xff);
    Eeprom store(path);
    CHECK(store.load(loaded) == Eeprom::Loaded::fresh && loaded[0] == 0xff);
    CHECK(store.save(original));
    CHECK(store.poll(next, 4999));
    Eeprom reader(path);
    CHECK(reader.load(loaded) == Eeprom::Loaded::primary && loaded == original);
    CHECK(store.poll(next, 5000));
    CHECK(reader.load(loaded) == Eeprom::Loaded::primary && loaded == next);
#ifdef _WIN32
    {   // An EEPROM another program holds without sharing it (a virus scanner, a cloud folder) isn't a
        // damaged one: waited for, and if it stays held the backup is played, the newest scores kept.
        const std::string file = path + "-held.bin";
        Eeprom::Bytes first = original, second = next, third = next, got{};
        third[7] ^= 0x5a;
        { Eeprom writer(file); CHECK(writer.load(got) == Eeprom::Loaded::fresh && writer.save(first) && writer.save(second)); }
        const auto hold = [&] { return CreateFileW(fs::path(file).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); };
        HANDLE scanner = hold();
        CHECK(scanner != INVALID_HANDLE_VALUE);
        std::thread lets_go([scanner] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            CloseHandle(scanner);
        });
        Eeprom briefly(file);
        CHECK(briefly.load(got) == Eeprom::Loaded::primary && got == second);
        lets_go.join();
        qilin::saves::held_wait_ms = 50;
        scanner = hold();
        Eeprom longer(file);
        CHECK(longer.load(got) == Eeprom::Loaded::backup && got == first && !longer.error().empty());
        CHECK(!longer.save(third));   // nothing over it unread
        CloseHandle(scanner);
        CHECK(longer.save(third));
        const auto copies = qilin::persist::eeprom_copies(file);
        CHECK(copies.size() == 1);
        std::ifstream kept(fs::path(file + ".history") / copies.at(0).file, std::ios::binary);
        Eeprom::Bytes newest{};
        CHECK(kept.read(reinterpret_cast<char*>(newest.data()), 512) && newest == second);
        CHECK(longer.load(got) == Eeprom::Loaded::primary && got == third);
        qilin::saves::held_wait_ms = 2000;
    }
#endif
    // A truncated primary never partially overwrites the board, and the
    // last complete backup is recovered and repaired on the next save.
    { std::ofstream out(path, std::ios::binary | std::ios::trunc); out << "bad"; }
    CHECK(reader.load(loaded) == Eeprom::Loaded::backup && loaded == original);
    CHECK(reader.save(loaded));
    CHECK(store.load(loaded) == Eeprom::Loaded::primary && loaded == original);
    CHECK(fs::file_size(path) == 512);
    // Both invalid: preserve the caller's factory state, not a partial file.
    { std::ofstream out(path, std::ios::trunc); out << "bad"; }
    fs::remove(path + ".bak"); loaded.fill(0xcc);
    CHECK(reader.load(loaded) == Eeprom::Loaded::invalid && loaded[0] == 0xcc && loaded[511] == 0xcc);
    CHECK(!reader.save(next));
    CHECK(!reader.poll(next, 10000));
    CHECK(fs::file_size(path) == 3 && !fs::exists(path + ".bak"));
    fs::remove(path);
    CHECK(reader.load(loaded) == Eeprom::Loaded::fresh);
    CHECK(reader.save(next)); // explicit repair and reload unlocks persistence
    // A blocked backup must leave the complete primary intact.
    fs::remove(path + ".bak");
    fs::create_directory(path + ".bak");
    CHECK(!reader.save(original));
    Eeprom unchanged(path);
    CHECK(unchanged.load(loaded) == Eeprom::Loaded::primary && loaded == next);
    fs::remove(path + ".bak");
    // The frame's poll hands its write to a thread: written once waited for, at most once in five seconds, a save
    // after it the last word, and a failed write said by the next poll (with its reason).
    {
        const auto background = (dir / "background.bin").string();
        Eeprom::Bytes first{}, second{}, got{};
        first.fill(0x11); second.fill(0x22);
        Eeprom writer(background);
        CHECK(writer.load(got) == Eeprom::Loaded::fresh);
        CHECK(writer.poll_in_background(first, 5000));
        writer.wait_written();
        CHECK(Eeprom(background).load(got) == Eeprom::Loaded::primary && got == first);
        CHECK(writer.poll_in_background(second, 9999));
        writer.wait_written();
        CHECK(Eeprom(background).load(got) == Eeprom::Loaded::primary && got == first);
        CHECK(writer.poll_in_background(second, 10000));
        CHECK(writer.save(first));
        CHECK(Eeprom(background).load(got) == Eeprom::Loaded::primary && got == first);
        fs::remove(background + ".bak");
        fs::create_directory(background + ".bak");
        CHECK(writer.poll_in_background(second, 15000));
        // (Told by the poll after it, not by the one that hands it over, however quick it was.)
        writer.wait_written();
        CHECK(!writer.poll_in_background(second, 15001) && !writer.error().empty());
        CHECK(Eeprom(background).load(got) == Eeprom::Loaded::primary && got == first);
        fs::remove(background + ".bak");
        (void)writer.poll_in_background(second, 20001);   // (the failed write's answer, or this one's if it was quick)
        writer.wait_written();
        CHECK(writer.poll_in_background(second, 20002) && Eeprom(background).load(got) == Eeprom::Loaded::primary && got == second);
        // A crash waits for what is being written, no longer than its limit, and not for its own thread's.
        CHECK(qilin::persist::settle_writes(std::chrono::seconds(5)));
        std::atomic<bool> go{false}, own{true};
        qilin::persist::Worker files;
        files.post([&] {
            own = qilin::persist::settle_writes(std::chrono::seconds(5));
            while (!go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
        CHECK(!qilin::persist::settle_writes(std::chrono::milliseconds(20)));
        go = true;
        CHECK(qilin::persist::settle_writes(std::chrono::seconds(5)) && !own);
    }
    // No thread to be had from the system: the poll writes the bytes itself.
    {
        const auto alone = (dir / "alone.bin").string();
        Eeprom::Bytes first{}, got{};
        first.fill(0x33);
        Eeprom::refuse_thread = true;
        Eeprom writer(alone);
        CHECK(writer.load(got) == Eeprom::Loaded::fresh);
        CHECK(writer.poll_in_background(first, 5000));
        CHECK(Eeprom(alone).load(got) == Eeprom::Loaded::primary && got == first);
        Eeprom::refuse_thread = false;
    }
    // The file thread (the menu's settings saves and F9's captures): jobs run in the order posted, off the
    // poster's thread; wait() returns once all have run; one that throws doesn't stop the next; the destructor
    // runs what is still queued before it joins.
    {
        std::vector<int> order;
        std::mutex order_lock;
        const auto poster = std::this_thread::get_id();
        bool elsewhere = true;
        {
            qilin::persist::Worker files;
            for (int i = 0; i < 20; ++i) {
                files.post([&, i] {
                    const std::lock_guard hold(order_lock);
                    if (std::this_thread::get_id() == poster) elsewhere = false;
                    order.push_back(i);
                });
                if (i == 5) files.post([] { throw std::runtime_error("a job that fails"); });
            }
            files.wait();
            {
                const std::lock_guard hold(order_lock);
                CHECK(order.size() == 20 && std::is_sorted(order.begin(), order.end()) && elsewhere);
            }
            files.post([&] {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                const std::lock_guard hold(order_lock);
                order.push_back(20);
            });
        }
        CHECK(order.size() == 21 && order.back() == 20);
        qilin::persist::Worker idle;
        idle.wait();   // nothing posted: no thread, and nothing to wait for
    }
    // Rename failure: do not damage the destination and remove the temp.
    const auto blocked = dir / "directory";
    fs::create_directory(blocked);
    CHECK(!qilin::persist::replace(blocked.string(), "text"));
    CHECK(fs::is_directory(blocked));
    for (const auto& entry : fs::directory_iterator(dir)) CHECK(entry.path().filename().string().find(".tmp.") == std::string::npos);
    // What saves cut short by an earlier run left (another process's number) is removed, in the folder and one
    // level down; this process's own, other files and anything deeper are left.
    {
        const fs::path stale_dir = dir / "stale";
        fs::create_directories(stale_dir / "captures" / "deeper");
        const auto put = [](const fs::path& p) { std::ofstream(p, std::ios::binary) << "x"; };
#ifdef _WIN32
        const std::string own = ".qilin.tmp.save." + std::to_string(_getpid()) + ".7";
#else
        const std::string own = ".qilin.tmp.save." + std::to_string(static_cast<int>(getpid())) + ".7";
#endif
        const std::string other = own == ".qilin.tmp.save.1.7" ? ".qilin.tmp.save.2.0" : ".qilin.tmp.save.1.0";
        for (const auto& f : {stale_dir / other, stale_dir / "captures" / other, stale_dir / own, stale_dir / ".qilin.tmp.save.x.1",
                              stale_dir / "eeprom.bin", stale_dir / "captures" / "deeper" / other})
            put(f);
        CHECK(qilin::persist::remove_stale_temporaries(stale_dir.string()) == 2);
        CHECK(!fs::exists(stale_dir / other) && !fs::exists(stale_dir / "captures" / other));
        CHECK(fs::exists(stale_dir / own) && fs::exists(stale_dir / ".qilin.tmp.save.x.1") && fs::exists(stale_dir / "eeprom.bin"));
        CHECK(fs::exists(stale_dir / "captures" / "deeper" / other));
        CHECK(qilin::persist::remove_stale_temporaries((stale_dir / "missing").string()) == 0);
        fs::remove_all(stale_dir);
    }
    const auto text = (dir / "settings.ini").string();
    CHECK(qilin::persist::replace(text, "old complete settings"));
    CHECK(qilin::persist::replace(text, "new complete settings"));
    std::ifstream in(text); std::string contents; std::getline(in, contents);
    CHECK(contents == "new complete settings");
    in.close();
    // A read-only file in the way (copied from a disc or an archive) is replaced too.
    fs::permissions(text, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
    CHECK(qilin::persist::replace(text, "over a read-only file"));
    { std::ifstream over(text); std::getline(over, contents); }
    CHECK(contents == "over a read-only file");
    CHECK(qilin::persist::replace(text, "and again"));
    const auto unicode = (dir / fs::path(u8"高分-é.bin")).u8string();
    Eeprom unicode_store(std::string(unicode.begin(), unicode.end()));
    CHECK(unicode_store.save(next));
    CHECK(unicode_store.load(loaded) == Eeprom::Loaded::primary && loaded == next);

    // The EEPROM's history: a copy a run, only when it differs from the
    // newest; five kept; a chosen copy put back at the next start with what
    // was there kept in its place; a bad request set aside, the EEPROM untouched.
    {
        namespace persist = qilin::persist;
        const fs::path folder = dir / u8"history-é";
        fs::create_directories(folder);
        const auto u8 = [](const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
        const std::string nv = u8(folder / "eeprom.bin");
        const auto bytes_of = [](std::uint8_t value) { Eeprom::Bytes b; b.fill(value); return b; };
        std::string error;
        CHECK(persist::eeprom_copies(nv).empty());
        CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::none && error.empty());
        CHECK(persist::keep_eeprom_copy(nv, bytes_of(1), &error) && persist::eeprom_copies(nv).size() == 1);
        CHECK(persist::keep_eeprom_copy(nv, bytes_of(1), &error) && persist::eeprom_copies(nv).size() == 1);   // the same again: not kept twice
        for (std::uint8_t value = 2; value <= 7; ++value) CHECK(persist::keep_eeprom_copy(nv, bytes_of(value), &error));
        auto copies = persist::eeprom_copies(nv);
        CHECK(copies.size() == 5);   // 7, 6, 5, 4, 3: newest first
        if (copies.size() == 5) {
            CHECK(copies[0].file > copies[4].file && copies[0].label.size() == 19 && copies[0].label[4] == '-');
            Eeprom store_here(nv);
            CHECK(store_here.save(bytes_of(0x99)));
            // The oldest copy (3) is chosen; putting it back keeps the present
            // EEPROM (0x99), which prunes that very copy from the history.
            CHECK(persist::request_eeprom_restore(nv, copies[4].file, &error));
            CHECK(fs::exists(folder / "restore-save.txt"));
            // Taken back in the menu: nothing is put back at the next start.
            CHECK(persist::pending_eeprom_restore(nv) == copies[4].file);
            CHECK(persist::cancel_eeprom_restore(nv, &error) && error.empty() && persist::pending_eeprom_restore(nv).empty());
            CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::none);
            CHECK(persist::cancel_eeprom_restore(nv, &error));   // (none to take back: fine)
            CHECK(persist::request_eeprom_restore(nv, copies[4].file, &error));
            CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::done && error.empty());
            CHECK(!fs::exists(folder / "restore-save.txt"));
            Eeprom::Bytes now;
            CHECK(Eeprom(nv).load(now) == Eeprom::Loaded::primary && now == bytes_of(3));
            copies = persist::eeprom_copies(nv);
            CHECK(copies.size() == 5);
            Eeprom::Bytes kept;
            std::ifstream newest(folder / "eeprom.bin.history" / copies[0].file, std::ios::binary);
            CHECK(newest.read(reinterpret_cast<char*>(kept.data()), 512) && kept == bytes_of(0x99));
            CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::none);
        }
        // Requests that can't be carried out: a name that isn't a copy's (a
        // path out of the folder), a copy that isn't 512 bytes, a missing one.
        CHECK(!persist::request_eeprom_restore(nv, "../eeprom.bin", &error) && !error.empty());
        CHECK(!persist::request_eeprom_restore(nv, "00000000000000000001.bin", &error));
        { std::ofstream out(folder / "restore-save.txt", std::ios::binary); out << "\xEF\xBB\xBF..\\eeprom.bin\r\n"; }
        CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::failed && !error.empty());
        CHECK(!fs::exists(folder / "restore-save.txt") && fs::exists(folder / "restore-save.failed.txt"));
        { std::ofstream out(folder / "eeprom.bin.history" / "00000000000000000002.bin", std::ios::binary); out << "short"; }
        { std::ofstream out(folder / "restore-save.txt", std::ios::binary); out << "00000000000000000002.bin\n"; }
        CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::failed);
        Eeprom::Bytes after;
        CHECK(Eeprom(nv).load(after) == Eeprom::Loaded::primary && after == bytes_of(3));   // untouched by the failures
        // A request with a byte-order mark and CR LF, as a Windows editor saves it.
        copies = persist::eeprom_copies(nv);
        CHECK(!copies.empty());
        if (!copies.empty()) {
            { std::ofstream out(folder / "restore-save.txt", std::ios::binary);
              out << copies[0].file << std::string(64, '\n') << "trailing text"; }
            CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::failed);
            CHECK(Eeprom(nv).load(after) == Eeprom::Loaded::primary && after == bytes_of(3));
            { std::ofstream out(folder / "restore-save.txt", std::ios::binary); out << "\xEF\xBB\xBF" << copies[0].file << "\r\n"; }
            CHECK(persist::apply_eeprom_restore(nv, &error) == persist::Restore::done);
            CHECK(Eeprom(nv).load(after) == Eeprom::Loaded::primary && after == bytes_of(0x99));
        }
        const auto history = folder / "eeprom.bin.history";
        const auto overflow = history / "99999999999999999999.bin";
        CHECK(persist::replace(u8(overflow), bytes_of(0x20)));
        CHECK(persist::keep_eeprom_copy(nv, bytes_of(0x21), &error));
        CHECK(fs::exists(overflow));
        const auto latest = history / "18446744073709551615.bin";
        CHECK(persist::replace(u8(latest), bytes_of(0x22)));
        CHECK(!persist::keep_eeprom_copy(nv, bytes_of(0x23), &error) && !error.empty());
        CHECK(fs::exists(latest));
    }

    // An older data folder brought into the current one (apb's move from
    // Qilin/apb to qilin/apb): files the current folder lacks come across,
    // its own are never overwritten, and the emptied old folders go.
    {
        const auto text_of = [](const fs::path& p) { std::ifstream f(p); std::string s; std::getline(f, s); return s; };
        const auto write = [](const fs::path& p, const char* s) { std::ofstream f(p); f << s; };
        const fs::path old_parent = dir / "Old", old = old_parent / "apb", current = dir / "new" / u8"apb-é";
        const auto u8 = [](const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
        int moved = -1;
        std::string error;
        // No old folder: nothing to do, nothing made.
        CHECK(qilin::persist::adopt_folder(u8(old), u8(current), &moved, &error) && moved == 0 && !fs::exists(current));
        fs::create_directories(old);
        write(old / "apb.ini", "old settings");
        write(old / "eeprom.bin", "old scores");
        write(old / "eeprom.bin.bak", "old backup");
        fs::create_directories(current);
        write(current / "apb.ini", "new settings");
        CHECK(qilin::persist::adopt_folder(u8(old), u8(current), &moved, &error) && moved == 2);
        CHECK(text_of(current / "apb.ini") == "new settings" && text_of(current / "eeprom.bin") == "old scores");
        CHECK(text_of(current / "eeprom.bin.bak") == "old backup");
        CHECK(fs::exists(old) && text_of(old / "apb.ini") == "old settings");
        CHECK(!fs::exists(old / "eeprom.bin") && !fs::exists(old / "eeprom.bin.bak"));
        // Again: nothing left to move.
        CHECK(qilin::persist::adopt_folder(u8(old), u8(current), &moved, &error) && moved == 0);
        fs::remove(old / "apb.ini");
        // The old folder's parent stays when something else lives there.
        fs::create_directories(old);
        fs::create_directories(old_parent / "another game");
        write(old / "controllers.txt", "report");
        CHECK(qilin::persist::adopt_folder(u8(old), u8(current), &moved, &error) && moved == 1);
        CHECK(!fs::exists(old) && fs::exists(old_parent / "another game") && text_of(current / "controllers.txt") == "report");
        // The same folder under both names: left alone.
        CHECK(qilin::persist::adopt_folder(u8(current), u8(current), &moved, &error) && moved == 0);
        CHECK(text_of(current / "apb.ini") == "new settings");
        // A file that can't be copied: nothing changes, the old folder stays whole.
        fs::create_directories(old);
        write(old / "a.txt", "a");
        write(old / "z.txt", "z");
        const fs::path blocked_target = dir / "not-a-folder";
        write(blocked_target, "file");
        CHECK(!qilin::persist::adopt_folder(u8(old), u8(blocked_target), &moved, &error) && !error.empty());
        CHECK(text_of(old / "a.txt") == "a" && text_of(old / "z.txt") == "z");
    }
    {
        // One copy of the game at a time on a data folder (apb.cpp): a second lock on it is refused while it's
        // held; let go, the lock file is gone on Windows (none left behind after a run) and it can be taken again.
        const fs::path held = (fs::temp_directory_path() / "qilin-persistence-lock-test").concat("-" + std::to_string(std::random_device{}()));
        std::error_code ec;
        fs::remove_all(held, ec);
        fs::create_directories(held, ec);
        std::string error;
        CHECK(qilin::persist::lock_folder(held.string(), "test.lock", 0, &error) && error.empty());
        CHECK(!qilin::persist::lock_folder(held.string(), "test.lock", 0, &error));
        CHECK(fs::exists(held / "test.lock"));
        qilin::persist::unlock_folder();
#ifdef _WIN32
        CHECK(!fs::exists(held / "test.lock"));  // deleted on close
#endif
        CHECK(qilin::persist::lock_folder(held.string(), "test.lock", 0, &error) && error.empty());
        qilin::persist::unlock_folder();
#ifdef _WIN32
        {
            // The last copy's lock still being deleted, held a moment by a scanner (delete pending: access
            // denied): waited for within the wait and then taken, not given up at once with the game unlocked.
            const auto lock = (held / "test.lock").wstring();
            const HANDLE scanner = CreateFileW(lock.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                               nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            const HANDLE closing = CreateFileW(lock.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            FILE_DISPOSITION_INFO gone{TRUE};
            CHECK(scanner != INVALID_HANDLE_VALUE && closing != INVALID_HANDLE_VALUE &&
                  SetFileInformationByHandle(closing, FileDispositionInfo, &gone, sizeof gone));
            if (closing != INVALID_HANDLE_VALUE) CloseHandle(closing);   // (pending: the scanner's handle keeps it)
            std::thread release([scanner] {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                if (scanner != INVALID_HANDLE_VALUE) CloseHandle(scanner);
            });
            error.clear();
            const bool locked = qilin::persist::lock_folder(held.string(), "test.lock", 3000, &error);
            release.join();
            CHECK(locked && error.empty());
            CHECK(!qilin::persist::lock_folder(held.string(), "test.lock", 0, &error));   // really held
            qilin::persist::unlock_folder();
        }
#endif
        fs::remove_all(held, ec);
    }
    fs::remove_all(dir);
}

// `qilin identify`, the launcher's contract (identify.hpp), on a made-up set
// of three files and one other set that replaces one of them; then the real
// tables' consistency, and the real set's answer for folders without it.
void test_identify() {
    namespace fs = std::filesystem;
    const auto bytes = [](std::string_view text) {
        return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    };
    const std::string sha_a = rom::sha1(bytes("alpha")), sha_b = rom::sha1(bytes("bravo")), sha_c = rom::sha1(bytes("charlie"));
    const std::string sha_b2 = rom::sha1(bytes("delta"));
    const std::array<rom::File, 3> files{{
        {"a.rom", 5, sha_a, rom::Region::chars, false, {{{0, 5}, {}}}},
        {"b.rom", 5, sha_b, rom::Region::chars, false, {{{8, 5}, {}}}},
        {"c.rom", 7, sha_c, rom::Region::chars, false, {{{16, 7}, {}}}},
    }};
    const std::array<rom::Known, 1> other_files{{{"b2.rom", 5, sha_b2}}};
    const std::array<std::string_view, 1> other_instead{"b.rom"};
    const std::array<rom::OtherSet, 1> others{{{"apbx", "APB - All Points Bulletin (rev X)", "X", other_files, other_instead}}};

    const fs::path top = (fs::temp_directory_path() / fs::path(u8"qilin-identify-\u00e9\u0142 [test]")).concat("-" + std::to_string(std::random_device{}()));
    fs::remove_all(top);
    fs::create_directories(top);
    int folders = 0;
    const auto folder = [&](std::initializer_list<std::pair<std::string_view, std::string_view>> contents) {
        const fs::path dir = top / std::to_string(folders++);
        fs::create_directories(dir);
        for (const auto& [name, text] : contents) {
            std::ofstream(dir / std::string(name), std::ios::binary) << text;
        }
        return dir;
    };
    const auto ask = [&](const fs::path& input) {
        const rom::Identity i = rom::identify(input, files, others);
        CHECK(i.ok == (i.code == 0));
        CHECK(i.code == 0 || i.code == 2 || i.code == 3);
        CHECK(!i.message.empty() && i.message.back() == '.');
        return i;
    };
    const auto says = [](const rom::Identity& i, std::string_view text) { return i.message.find(text) != std::string::npos; };

    // The set: right; with another set's files beside it (MAME's merged set), still right.
    auto i = ask(folder({{"a.rom", "alpha"}, {"b.rom", "bravo"}, {"c.rom", "charlie"}}));
    CHECK(i.code == 0 && i.ok && i.id == "apb" && i.version == "7" && i.title == rom::rev7_title && says(i, "the right ROM set"));
    i = ask(folder({{"a.rom", "alpha"}, {"b.rom", "bravo"}, {"c.rom", "charlie"}, {"b2.rom", "delta"}}));
    CHECK(i.code == 0);
    const auto alternate = rom::set_files(files, others.front());
    CHECK(alternate.size() == 3 && alternate[1].name == "b2.rom" && alternate[1].sha1 == sha_b2 &&
          alternate[1].pieces[0].offset == files[1].pieces[0].offset);

    // The other set is usable only with its shared files.
    i = ask(folder({{"a.rom", "alpha"}, {"b2.rom", "delta"}, {"c.rom", "charlie"}}));
    CHECK(i.code == 0 && i.ok && i.id == "apbx" && i.version == "X" && says(i, "rev X") && says(i, "MAME's apbx"));
    // ... with its names in upper case, as some tools unpack them (Linux tells the cases apart): still named.
    i = ask(folder({{"A.ROM", "alpha"}, {"B2.ROM", "delta"}, {"C.ROM", "charlie"}}));
    CHECK(i.code == 0 && i.id == "apbx");
    // A merged set missing a shared file is the set, incomplete: the file is named.
    i = ask(folder({{"b.rom", "bravo"}, {"b2.rom", "delta"}, {"c.rom", "charlie"}}));
    CHECK(i.code == 2 && i.id == "apbx" && says(i, "shared ROMs") && says(i, "a.rom"));
    // Split clones read shared chips beside the selected folder and keep their own program chips.
    const fs::path split = folder({});
    fs::create_directories(split / "apb");
    fs::create_directories(split / "apbx");
    std::ofstream(split / "apb" / "a.rom") << "alpha";
    std::ofstream(split / "apb" / "b.rom") << "bravo";
    std::ofstream(split / "apb" / "c.rom") << "charlie";
    std::ofstream(split / "apbx" / "b2.rom") << "delta";
    i = ask(split / "apbx" / "");
    CHECK(i.ok && i.id == "apbx");
    CHECK(ask(split / "apb").id == "apb");
    std::ofstream(split / "apbx" / "a.rom") << "wrong";
    i = ask(split / "apbx");
    CHECK(!i.ok && i.id == "apbx" && says(i, "a.rom"));
    fs::remove(split / "apbx" / "a.rom");
    fs::rename(split / "apbx" / "b2.rom", split / "apb" / "b2.rom");
    CHECK(!ask(split / "apbx").ok);
    const auto merged = split / "apb" / "apbx";
    fs::create_directories(merged);
    CHECK(!ask(merged).ok);
    fs::rename(split / "apb" / "b2.rom", merged / "b2.rom");
    i = ask(merged);
    CHECK(i.ok && i.id == "apbx");
    CHECK(ask(split / "apb").id == "apb");
    fs::remove(split / "apb" / "c.rom");
    i = ask(merged);
    CHECK(!i.ok && i.id == "apbx" && says(i, "c.rom"));
    // Missing files, named; a damaged one.
    i = ask(folder({{"a.rom", "alpha"}}));
    CHECK(i.code == 2 && says(i, "2 of its 3 files are missing (b.rom and c.rom)"));
    i = ask(folder({{"a.rom", "alphA"}, {"b.rom", "bravo"}, {"c.rom", "charlie!"}}));
    CHECK(i.code == 2 && says(i, "2 files have the wrong size or contents (a.rom and c.rom)") && !says(i, "missing"));
    // No APB files: empty, MAME's zip, a folder called apb, another game's ROMs.
    i = ask(folder({}));
    CHECK(i.code == 2 && says(i, "empty"));
    const fs::path zipped = folder({{"apb.zip", "PK"}});
    i = ask(zipped);
    CHECK(i.code == 2 && says(i, "apb.zip") && says(i, "Unzip"));
    i = ask(folder({{"pacman.zip", "PK"}}));
    CHECK(i.code == 2 && says(i, ".zip files"));
    const fs::path outer = folder({});
    fs::create_directories(outer / "apb");
    i = ask(outer);
    CHECK(i.code == 2 && says(i, "called apb"));
    i = ask(folder({{"pacman.6e", "ROM"}, {"pacman.6f", "ROM"}}));
    CHECK(i.code == 3 && says(i, "no APB ROMs"));
    // Not a folder; not there.
    i = ask(top / "0" / "a.rom");
    CHECK(i.code == 2 && says(i, "a.rom is a file, not a folder"));
    i = ask(zipped / "apb.zip");
    CHECK(i.code == 2 && says(i, "apb.zip is a .zip file"));
    i = ask(top / "nowhere");
    CHECK(i.code == 2 && says(i, "Can't find"));

    // The JSON line: every field, quotes and controls escaped, UTF-8 kept.
    rom::Identity j;
    j.title = "A \"quoted\" title";
    j.message = "Line\nbreak \\ and \u00e9.";
    const std::string json = rom::to_json(j);
    CHECK(json == "{\"ok\": false, \"title\": \"A \\\"quoted\\\" title\", \"id\": \"\", \"version\": \"\", \"message\": \"Line\\nbreak \\\\ and \u00e9.\"}\n");
    // Bytes that aren't UTF-8 (a Latin-1 folder name on Linux) become U+FFFD: the line stays valid JSON.
    rom::Identity latin;
    latin.message = "Spi\xE8le \xC3\xA9 \xED\xA0\x80.";
    const std::string latin_json = rom::to_json(latin);
    CHECK(latin_json.find("Spi\\ufffdle \u00e9 \\ufffd\\ufffd\\ufffd.") != std::string::npos);

    // The real tables: other sets' own files aren't rev 7's, and what they
    // replace is; the real set in a folder without it.
    for (const auto& o : rom::other_sets()) {
        CHECK(!o.files.empty() && !o.instead.empty() && o.title.starts_with("APB - All Points Bulletin ("));
        for (const auto& k : o.files) {
            CHECK(k.sha1.size() == 40 && (k.size == 0x4000 || k.size == 0x10000));
            CHECK(std::ranges::none_of(rom::rev7_files(), [&](const rom::File& f) { return f.name == k.name; }));
        }
        for (const auto name : o.instead) {
            CHECK(std::ranges::any_of(rom::rev7_files(), [&](const rom::File& f) { return f.name == name; }));
        }
    }
    CHECK(rom::other_sets().size() == 8);
    i = rom::identify(folder({}));
    CHECK(i.code == 2 && says(i, "all 36 files unzipped together"));
    i = rom::identify(folder({{"136051-1101.5t", "not really"}}));
    CHECK(i.code == 2 && says(i, "35 of its 36 files are missing") && says(i, "and 30 more") && says(i, "136051-1101.5t"));
    fs::remove_all(top);
}

// This wave's saves, dial and script changes.
void test_saves_and_dial() {
    namespace fs = std::filesystem;
    using qilin::persist::Eeprom;
    // A frame's dial counts never wrap the 8-bit LETA counter the other way round.
    CHECK(qilin::controls::dial_step(300) == 127 && qilin::controls::dial_step(-300) == -127 && qilin::controls::dial_step(-5) == -5);
    const auto dir = (fs::temp_directory_path() / "qilin-wave-saves-tests").concat("-" + std::to_string(std::random_device{}()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto path = (dir / "eeprom.bin").string();
    // The primary and its backup both damaged, a good copy in the history: that copy comes back,
    // the damaged files are kept aside, and saving goes on.
    Eeprom::Bytes good{}, later{}, loaded{};
    good.fill(0x31);
    later.fill(0x42);
    CHECK(qilin::persist::keep_eeprom_copy(path, good));
    { std::ofstream out(path, std::ios::binary | std::ios::trunc); out << "bad"; }
    { std::ofstream out(path + ".bak", std::ios::binary | std::ios::trunc); out << "worse"; }
    Eeprom store(path);
    CHECK(store.load(loaded) == Eeprom::Loaded::history && loaded == good);
    CHECK(fs::file_size(path + ".damaged") == 3 && fs::file_size(path + ".bak.damaged") == 5);
    CHECK(store.save(later));
    CHECK(Eeprom(path).load(loaded) == Eeprom::Loaded::primary && loaded == later);
    // High scores that weren't there at the start (their drive was away) and turn up later join the history before
    // the new ones replace them.
    {
        const auto away = (dir / "away.bin").string();
        Eeprom late(away);
        CHECK(late.load(loaded) == Eeprom::Loaded::fresh);
        CHECK(qilin::persist::replace(away, good));
        CHECK(late.save(later) && Eeprom(away).load(loaded) == Eeprom::Loaded::primary && loaded == later);
        const auto kept = qilin::persist::eeprom_copies(away);
        CHECK(kept.size() == 1 && qilin::persist::request_eeprom_restore(away, kept[0].file) &&
              qilin::persist::apply_eeprom_restore(away) == qilin::persist::Restore::done);
        CHECK(Eeprom(away).load(loaded) == Eeprom::Loaded::primary && loaded == good);
    }
    // In a data folder with a very long name, as the game names it (long_folder), they are read again too, and their history.
    {
        fs::path deep = fs::absolute(dir).make_preferred();
        while (deep.native().size() < 260) deep /= std::string(40, 'd');
        const fs::path folder = qilin::long_folder(deep);
        CHECK(qilin::usual_name(folder) == deep && qilin::long_folder(folder) == folder && qilin::long_folder("short") == "short");
        fs::create_directories(folder);
        const auto scores = qilin::utf8_path(folder / "eeprom.bin");
        Eeprom deep_store(scores);
        CHECK(deep_store.load(loaded) == Eeprom::Loaded::fresh && deep_store.save(good));
        CHECK(Eeprom(scores).load(loaded) == Eeprom::Loaded::primary && loaded == good);
        CHECK(qilin::persist::keep_eeprom_copy(scores, good) && qilin::persist::eeprom_copies(scores).size() == 1);
        CHECK(deep_store.save(later));
        CHECK(qilin::persist::request_eeprom_restore(scores, qilin::persist::eeprom_copies(scores)[0].file) &&
              qilin::persist::apply_eeprom_restore(scores) == qilin::persist::Restore::done);
        CHECK(Eeprom(scores).load(loaded) == Eeprom::Loaded::primary && loaded == good);
        // (Taken away by the unlimited form of its first folder: the test's own clean-up uses the short one.)
        fs::path top = folder;
        while (top.parent_path().filename() != dir.filename()) top = top.parent_path();
        std::error_code gone;
        fs::remove_all(top, gone);
        CHECK(!gone);
    }
    // An F9 capture's staging file left by a crash goes at the next start; other files stay.
    fs::create_directories(dir / "captures");
    { std::ofstream(dir / "captures" / ".qilin-capture-123-4.part") << "x"; }
    { std::ofstream(dir / "captures" / ".qilin-capture-x-4.part") << "x"; }
    CHECK(qilin::persist::remove_stale_temporaries(dir.string()) == 1);
    CHECK(!fs::exists(dir / "captures" / ".qilin-capture-123-4.part") && fs::exists(dir / "captures" / ".qilin-capture-x-4.part"));
#if !defined(_WIN32)
    // A save over a symbolic link replaces the file it points at, and the link stays a link.
    const auto real = dir / "real.ini", link = dir / "link.ini";
    { std::ofstream(real) << "old"; }
    fs::create_symlink(real, link);
    CHECK(qilin::persist::replace(link.string(), std::string_view("new")));
    CHECK(fs::is_symlink(link) && fs::file_size(real) == 3);
    { std::ifstream in(real); std::string text; in >> text; CHECK(text == "new"); }
#endif
    // The scripted runners' DIP switches: hex or decimal bytes, applied every frame.
    qilin::tools::Script script;
    CHECK(script.option("--dsw0", "0x2c") && script.option("--dsw1", "24") && script.error().empty());
    qilin::sys2::Inputs in;
    script.apply(0, in);
    CHECK(in.dsw0 == 0x2c && in.dsw1 == 24);
    qilin::tools::Script bad;
    CHECK(bad.option("--dsw1", "0x100") && !bad.error().empty());
    fs::remove_all(dir);
}

int main() {
    test_sha1();
    test_identify();
    test_persistence();
    test_saves_and_dial();
    test_script();
    test_wav_clock();
    test_movies_and_profiles();
    test_pokey_random();
    test_audio_worker(true);
    test_audio_worker(false);
    test_window_and_card();
    test_controls();
    test_rom_set();
    test_memory_map();
    test_bank_select();
    test_palette();
    test_slapstic();
    test_watchdog_and_interrupts();
    test_decoder();
    test_cfg();
    test_cfg_rom_boundaries();
    test_cfg_bank_write_lanes();
    test_cfg_banked_call_and_vector();
    test_cfg_seed_file();
    test_cfg_value_ranges();
    test_cfg_mask_table_and_window_pointer();
    test_cfg_wrapped_index();
    test_cfg_table_over_guess();
    test_cfg_routine_inside_gap();
    test_machine();
    test_adc_timing();
    test_video();
    test_audio();
    test_speech();
    test_sound_cfg();
    test_sound_cfg_flags();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all unit tests passed\n");
    return 0;
}
