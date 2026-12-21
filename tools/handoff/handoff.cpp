// Hands a native run over to the reference cores: the game runs natively
// (both CPUs' lifted code) to a frame, then the T-11's and the 6502's state
// are copied to MAME's cores, which carry on with the same board and inputs.
// Where the native run does something the reference doesn't (stops,
// runs code in RAM, takes the stack deeper), this says whether the native
// state itself leads there on MAME's cores, or the native code went wrong
// after it.
//
//   qilin_handoff <rom-dir> --at FRAME [--frames N] [--quantum CYCLES] and qilin_run's controls (--coin, --press, --pedal, --steer, --monkey, --test-switch)
//
// Reports, per frame of the reference run, the lowest T-11 stack pointer and
// any T-11 execution outside ROM. Needs your ROMs and both lifts, like qilin_run.

#include "game.hpp"
#include "m6502_reference.h"
#include "script.hpp"
#include "romset.hpp"
#include "command_line.hpp"
#include "tool_files.hpp"
#include "system2_machine.hpp"
#include "t11_reference.h"

#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <print>
#include <string_view>

namespace {

using namespace qilin;

struct MainBus final : t11_device::Bus {
    sys2::Machine& m;
    explicit MainBus(sys2::Machine& machine) : m(machine) {}
    std::uint16_t fetch(std::uint16_t a) override { return m.main_fetch(a); }
    std::uint16_t read_word(std::uint16_t a) override { return m.main_read16(a); }
    void write_word(std::uint16_t a, std::uint16_t d) override { m.main_write16(a, d); }
    std::uint8_t read_byte(std::uint16_t a) override { return m.main_read8(a); }
    void write_byte(std::uint16_t a, std::uint8_t d) override { m.main_write8(a, d); }
};

struct SoundBus final : m6502_device::Bus {
    sys2::Machine& m;
    explicit SoundBus(sys2::Machine& machine) : m(machine) {}
    std::uint8_t read(std::uint16_t a) override { return m.sound_read(a); }
    std::uint8_t read_sync(std::uint16_t a) override { return m.sound_read(a); }
    std::uint8_t read_arg(std::uint16_t a) override { return m.sound_read(a); }
    void write(std::uint16_t a, std::uint8_t v) override { m.sound_write(a, v); }
};

} // namespace

int main(int argc, char** argv) {
    const qilin::CommandLine command_line(argc, argv);
    argc = command_line.count();
    argv = command_line.values();
    // --help (or -h) first: usage on stdout, and done. Anything else starting with "-" where the
    // ROM folder goes was taken for the folder, and the options after it shifted by one.
    const auto usage = [&](std::FILE* to) {
        std::print(to, "usage: qilin_handoff <rom-dir> --at FRAME [--frames N] [--monkey SEED] [--test-switch 1]\n");
    };
    if (argc >= 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
        usage(stdout);
        return 0;
    }
    if (argc < 2 || argv[1][0] == '-') {
        usage(stderr);
        return 2;
    }
    if (argc % 2 != 0) {
        std::fprintf(stderr, "Each option needs a value\n"); return 2;
    }
    std::uint64_t at = 0, frames = 300;
    std::int64_t quantum = 64;
    tools::Script script;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string_view flag = argv[i], value = argv[i + 1];
        if (flag == "--at" || flag == "--frames") {
            if (!tools::parse_integer(value, flag == "--at" ? at : frames)) {
                std::print(stderr, "qilin_handoff: {} needs an unsigned frame count\n", flag);
                return 2;
            }
        }
        else if (flag == "--quantum") {
            std::int32_t cycles = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), cycles);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || cycles <= 0) {
                std::fprintf(stderr, "--quantum needs a positive 32-bit cycle count\n"); return 2;
            }
            quantum = cycles;
        }
        else if (script.option(flag, value)) {}
        else {
            std::print(stderr, "qilin_handoff: unknown option {}\n", flag);
            return 2;
        }
    }
    if (!script.error().empty()) {
        std::fprintf(stderr, "%s\n", script.error().c_str()); return 2;
    }
    if (frames > std::numeric_limits<std::uint64_t>::max() - at) {
        std::print(stderr, "qilin_handoff: --at plus --frames exceeds the frame counter\n");
        return 2;
    }
    const std::uint64_t end = at + frames;
    const auto set = rom::RomSet::load(native_path(argv[1]));
    if (!set) {
        std::print(stderr, "qilin_handoff: {}\n", set.error());
        return 1;
    }

    if (!set->matches_lifted_programs(rom::lifted_main_sha1, rom::lifted_sound_sha1)) {
        std::print(stderr, "qilin_handoff: rebuild with this ROM set before running it\n");
        return 1;
    }
    // ---- Natively, to the frame ----
    sys2::Machine native(set->region(rom::Region::main_cpu), set->region(rom::Region::sound_cpu));
    script.attach(native);
    game::Scheduler scheduler(native);
    const auto stop = scheduler.run(at);
    if (stop.reason != game::Stop::frames) {
        std::print("The native run stopped before frame {}: {}\n", at, stop.detail);
        return 1;
    }
    std::print("Native at frame {}: T-11 at {:04X} (banks {}/{}), SP {:04X}, PSW {:03o}; 6502 at {:04X}.\n", native.frames(),
               scheduler.main.cpu.r[7], native.bank(0), native.bank(1), scheduler.main.cpu.r[6], scheduler.main.cpu.psw,
               scheduler.sound.cpu.pc);

    // ---- The same state on MAME's cores ----
    // The devices and their callbacks stay attached to this board while
    // the diagnostic switches both CPUs to MAME's interpreters.
    sys2::Machine& m = native;
    m.video_sink = nullptr;
    m.sound_sink = nullptr;
    script.drive(m);
    MainBus main_bus(m);
    SoundBus sound_bus(m);
    t11_device t11(main_bus, 0x36ff);
    t11.reset();
    for (int r = 0; r < 8; ++r) t11.set_reg(r, scheduler.main.cpu.r[r]);
    t11.set_psw(scheduler.main.cpu.psw);
    m6502_device m6502(sound_bus);
    m6502.reset();
    const auto& s = scheduler.sound.cpu;
    m6502.set_state(s.pc, s.a, s.x, s.y, s.p, static_cast<std::uint8_t>(s.sp & 0xff));
    const auto sync_lines = [&] {
        const auto cp = m.main_cp_lines();
        for (int line = 0; line < 4; ++line) t11.set_input_line(line, (cp >> line) & 1);
        m6502.set_input_line(m6502_device::IRQ_LINE, m.sound_irq_line());
        m6502.set_input_line(m6502_device::NMI_LINE, m.sound_nmi_line());
    };

    std::uint16_t lowest = 0xffff;
    std::uint64_t last_frame = m.frames(), outside = 0;
    std::uint16_t first_outside = 0;
    bool sound_held = m.sound_held_in_reset();
    const auto report_frame = [&] {
        std::print("  frame {}: lowest SP {:04X}{}\n", last_frame, lowest,
                   outside ? std::format(", {} instructions outside ROM from {:04X}", outside, first_outside) : "");
    };
    while (m.frames() < end) {
        if (m.frames() != last_frame) {
            report_frame();
            last_frame = m.frames();
            lowest = 0xffff;
            outside = 0;
        }
        const auto slice_end = std::min(m.next_event(), m.main_time + quantum);
        sync_lines();
        bool first = true;
        while (m.main_time < slice_end) {
            const int cycles = t11.step(first);
            first = false;
            if (cycles == 0 && t11.waiting()) {
                m.main_time = slice_end;
                break;
            }
            const auto pc = t11.ppc();
            if (pc < 0x4000 && outside++ == 0) first_outside = pc;
            lowest = std::min<std::uint16_t>(lowest, static_cast<std::uint16_t>(t11.reg(6)));
            m.main_time += cycles;
            sync_lines();
        }
        const auto sound_target = sys2::sound_cycles_at(m.main_time);
        if (m.sound_held_in_reset()) {
            m.sound_time = sound_target;
            sound_held = true;
        } else {
            if (sound_held) {
                m6502.reset();
                sound_held = false;
            }
            sync_lines();
            while (m.sound_time < sound_target) {
                m.sound_time += m6502.step();
                sync_lines();
            }
        }
        m.run_events(m.main_time);
        if (m.take_watchdog_expiry()) {
            std::print("  frame {}: the watchdog ran out\n", m.frames());
            m.reset();
            t11.reset();
        }
    }
    // The last frame too (it was left out: --frames 1 said nothing, and code run outside ROM
    // in the final frame, what this looks for, went unreported).
    if (m.frames() != last_frame) report_frame();
    return 0;
}
