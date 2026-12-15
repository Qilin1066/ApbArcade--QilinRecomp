#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>

namespace {

void write_words(const std::filesystem::path& path, std::span<const std::uint16_t> words) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    for (const auto word : words) {
        const std::array bytes{static_cast<std::uint8_t>(word), static_cast<std::uint8_t>(word >> 8)};
        out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }
    out.close();
    if (!out) {
        throw std::runtime_error("cannot write synthetic T-11 fixture");
    }
}

void write_pair(std::ofstream& map, const std::filesystem::path& dir, std::uint32_t offset,
                const std::string& name, std::span<const std::uint16_t> words) {
    const auto even_name = name + "-even.bin";
    const auto odd_name = name + "-odd.bin";
    std::ofstream even(dir / even_name, std::ios::binary | std::ios::trunc);
    std::ofstream odd(dir / odd_name, std::ios::binary | std::ios::trunc);
    for (const auto word : words) {
        even.put(static_cast<char>(word & 0xff));
        odd.put(static_cast<char>(word >> 8));
    }
    even.close();
    odd.close();
    if (!even || !odd) {
        throw std::runtime_error("cannot write synthetic System 2 byte lanes");
    }
    map << "0x" << std::hex << offset << " | " << even_name << " | " << odd_name << '\n';
}

void write_system2(const std::filesystem::path& dir) {
    constexpr std::uint16_t fixed_rom[]{
        0012737, 0x8123, 0x0200, // MOV #0x8123,@#0x0200
        0013737, 0x0201, 0x0203, // MOV @#0x0201,@#0x0203 uses the aligned bus words
        0013703, 0x0202,         // MOV @#0x0202,R3
        0010337, 0x0204,         // MOV R3,@#0x0204
        0062737, 1, 0x0204,      // ADD #1,@#0x0204
        0162737, 1, 0x0204,      // SUB #1,@#0x0204
        0105037, 0x0200,         // CLRB @#0x0200 (low byte)
        0105037, 0x0203,         // CLRB @#0x0203 (high byte)
        0005037, 0x0206,         // CLR @#0x0206
        0023737, 0xf000, 0x0204, // CMP @#0xf000,@#0x0204 (ROM word below RAM word)
        0000137, 0x4000,         // JMP @#0x4000
    };
    constexpr std::uint16_t bank0[]{
        0012700, 0x1111,         // MOV #0x1111,R0 at 0x4000
        0012737, 0x1c00, 0x147c, // Select bank 1 in window 0 through a mirror
    };
    constexpr std::uint16_t bank1[]{
        0012701, 0x2222,         // MOV #0x2222,R1 at the same PC in bank 1
        0000167, 8,              // JMP displacement(PC) to 0x4010
        0xffff,                  // Unreachable data
        0000167, 0xfff2,         // First instruction after switching at 0x4004, jump back to 0x4000
        0xffff,                  // Unreachable data
        0012737, 0x2c00, 0x147e, // 0x4010: select bank 2 in window 1
        0000137, 0x5ffc,         // JMP @#0x5ffc
    };
    // The last word of the MOV is fetched at 0x6000 under the old bank mapping.
    constexpr std::uint16_t bank1_tail[]{0012737, 0xbc00}; // Select bank 35 in window 1
    constexpr std::uint16_t bank2[]{0x147e};
    constexpr std::uint16_t bank35[]{
        0012702, 0x3333,         // 0x6002: MOV #0x3333,R2
        0005037, 0x159e,         // CLR sound command acknowledgement mirror
        0105037, 0x15de,         // CLRB scanline acknowledgement mirror
        0010537, 0x15fe,         // MOV R5 to vblank acknowledgement mirror
        0012737, 0xab0d, 0x167e, // MOV word to interrupt-enable mirror
        0005704,                 // TST R4
        0001411,                 // BEQ byte_clear
        0005304,                 // DEC R4
        0001403,                 // BEQ word_move
        0005037, 0x19fe,         // CLR @#0x19fe
        0000406,                 // BR done
        0012737, 0x8001, 0x1bfe, // word_move: MOV #0x8001,@#0x1bfe
        0000402,                 // BR done
        0105037, 0x1800,         // byte_clear: CLRB @#0x1800
        0010525,                 // done: MOV R5,(R5)+
        0012525,                 // MOV (R5)+,(R5)+
        0162715, 1,              // SUB #1,(R5)
        0062525,                 // ADD (R5)+,(R5)+
        0021527, 9,              // CMP (R5),#9
        0001055,                 // BNE fail
        0000137, 0x8000,         // JMP @#0x8000 (arm on instruction fetch)
        0013704, 0x8080,         // MOV @#0x8080,R4 (view 0)
        0012737, 0xabcd, 0x2100, // MOV #0xabcd,@#0x2100
        0013704, 0x8000,         // MOV @#0x8000,R4 (arm)
        0013704, 0x80c0,         // MOV @#0x80c0,R4 (view 2)
        0012737, 0x1234, 0x2100, // MOV #0x1234,@#0x2100
        0105037, 0x2101,         // CLRB @#0x2101 (high byte)
        0013704, 0x8000,         // MOV @#0x8000,R4 (arm)
        0013704, 0x8080,         // MOV @#0x8080,R4 (view 0)
        0023727, 0x2100, 0xabcd, // CMP @#0x2100,#0xabcd
        0001025,                 // BNE fail
        0012737, 0x4b2d, 0x1086, // MOV #0x4b2d,@#0x1086
        0013700, 0x1286,         // MOV @#0x1286,R0 (same palette word)
        0105037, 0x1287,         // CLRB @#0x1287 (palette high byte)
        0023727, 0x1086, 0x002d, // CMP @#0x1086,#0x002d
        0001012,                 // BNE fail
        0013765, 0x8080, 3,      // MOV @#0x8080,3(R5)
        0016503, 0xfffb,         // MOV -5(R5),R3
        0005023,                 // CLR (R3)+
        0005403,                 // NEG R3
        0006303,                 // ASL R3
        0022515,                 // CMP (R5)+,(R5)
        0000401,                 // success: BR indexed_deferred
        0,                       // fail: HALT
        0011676, 5,              // indexed_deferred: MOV (SP),@5(SP)
        0017601, 5,              // MOV @5(SP),R1
        0013702, 0x0500,         // MOV @#0x0500,R2 (host-supplied test index)
        0066207, 0x8400,         // 0x60aa: ADD 0x8400(R2),PC
        0012702, 0xa010,         // 0x60ae: first target
        0,                       // HALT
        0012702, 0x8000,         // 0x60b4: second target
        0052702, 0x0020,         // BIS #0x0020,R2
        0042702, 0x8000,         // BIC #0x8000,R2
        0032702, 0x8000,         // BIT #0x8000,R2
        0,                       // HALT
    };
    constexpr std::uint16_t control[]{0000137, 0x6046};
    constexpr std::uint16_t select_zero[]{0x11ad};
    constexpr std::uint16_t select_two[]{0x22bd};
    constexpr std::uint16_t constant[]{0x8122};
    constexpr std::uint16_t jump_offsets[]{0, 6, 0xffee, 1}; // Last word lies outside the declared span.
    constexpr std::uint16_t unsupported_board[]{
        0012737, 1, 0x1500,  // 0x8244: unsupported device write
        0022737, 0, 0x1700,  // 0x824a: unsupported device read
        0105037, 0x1801,     // 0x8250: high byte does not strobe the watchdog
        0022737, 0, 0x1800,  // 0x8254: explicit read needs the input port
        0105037, 0x1601,     // 0x825a: upper byte of the interrupt-enable word
    };

    std::ofstream map(dir / "system2.map", std::ios::trunc);
    map << "# Synthetic fixture\n";
    write_pair(map, dir, 0x08000, "control", control);
    write_pair(map, dir, 0x08080, "select-zero", select_zero);
    write_pair(map, dir, 0x080c0, "select-two", select_two);
    write_pair(map, dir, 0x08200, "fixed ROM", fixed_rom);
    write_pair(map, dir, 0x08244, "unsupported-board", unsupported_board);
    write_pair(map, dir, 0x08400, "jump-offsets", jump_offsets);
    write_pair(map, dir, 0x0f000, "constant", constant);
    write_pair(map, dir, 0x10000, "bank0", bank0);
    write_pair(map, dir, 0x12000, "bank1", bank1);
    write_pair(map, dir, 0x13ffc, "bank1-tail", bank1_tail);
    write_pair(map, dir, 0x14000, "bank2", bank2);
    write_pair(map, dir, 0x56002, "bank35", bank35);
    map.close();
    if (!map) {
        throw std::runtime_error("cannot write synthetic System 2 ROM map");
    }
}

void write_bank_switch(const std::filesystem::path& dir) {
    constexpr std::uint16_t entry[]{
        0012737, 0x1c00, 0x147c, // Select bank 1 in window 0
        0012737, 0x2c00, 0x147e, // Select bank 2 in window 1
        0005202,                 // INC R2, setting overflow for the probe's initial value
        0000137, 0x5ffe,         // Jump to the last word of window 0
    };
    constexpr std::uint16_t bank1_tail[]{0010037}; // MOV R0,@#0x147e
    constexpr std::uint16_t bank2_head[]{0x147e};  // Destination operand under the old mapping

    std::ofstream map(dir / "bank-switch.map", std::ios::trunc);
    write_pair(map, dir, 0x08200, "switch-entry", entry);
    constexpr std::uint16_t subroutine[]{
        0004467, 2, 0000207,     // JSR R4,2(PC); RTS PC
        0010246, 0012602,        // MOV R2,-(SP); MOV (SP)+,R2
        0010446,                 // Push the caller's link from R4
        0063716, 0x0500,         // Add a host-supplied offset to the stacked target
        0004736,                 // Exchange the stack target with the following PC
        0000204,                 // RTS R4
    };
    write_pair(map, dir, 0x08300, "switch-subroutine", subroutine);
    write_pair(map, dir, 0x13ffe, "switch-tail", bank1_tail);
    write_pair(map, dir, 0x14000, "switch-window1", bank2_head);
    for (unsigned bank = 0; bank < 64; ++bank) {
        const std::uint16_t program[]{
            0012701, static_cast<std::uint16_t>(0x1000 + bank),
            0112346,             // MOVB (R3)+,-(SP)
            0105066, 1,          // CLRB 1(SP)
            0152304,             // BISB (R3)+,R4
            0112705, 0x80,       // MOVB #0x80,R5
            0016300, 0xfffe,     // MOV -2(R3),R0 (banked ROM)
            0010137, 0x15be,     // MOV R1 to sound reset mirror
            0110537, 0x16fe,     // MOVB R5 to command latch mirror
            0013702, 0x1ffe,     // MOV sound reply mirror,R2
            0004737, 0x8300,     // JSR PC,@#0x8300
            0122727, 0x7f, 0xff, // CMPB #0x7f,#0xff
            0132705, 0x0f,       // BITB #0x0f,R5
            0142705, 0xf0,       // BICB #0xf0,R5
            0105237, 0x0521,     // INCB high byte
            0105337, 0x0521,     // DECB high byte
            0105737, 0x0521,     // TSTB high byte
            0013737, 0x1bfe, 0x0522, // Sample the mirrored cabinet port
            0,
        };
        write_pair(map, dir, 0x10002 + 0x2000 * bank, "switch-bank" + std::to_string(bank), program);
    }
    map.close();
    if (!map) {
        throw std::runtime_error("cannot write synthetic bank-switch ROM map");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: apb-t11-fixtures <output-directory>\n";
        return 2;
    }

    // Hand-authored DEC T-11 program. The three passes through the loop sum 3 + 2 + 1.
    constexpr std::uint16_t program[]{
        0012700, 3,         // MOV #3,R0
        0005001,            // CLR R1
        0060001,            // loop: ADD R0,R1
        0077002,            // SOB R0,loop
        0022701, 6,         // CMP #6,R1
        0001016,            // BNE fail
        0012702, 0xffff,    // MOV #-1,R2
        0062702, 1,         // ADD #1,R2
        0103011,            // BCC fail
        0001010,            // BNE fail
        0012703, 0x7fff,    // MOV #32767,R3
        0005203,            // INC R3
        0102004,            // BVC fail
        0100003,            // BPL fail
        0000401,            // BR pass
        0xffff,             // Unreachable data word
        0000000,            // pass: HALT
        0012704, 0xbad,     // fail: MOV #0xbad,R4
        0000000,            // HALT
    };

    constexpr std::uint16_t unsupported[]{0xffff};
    constexpr std::uint16_t overlap[]{0012700, 0, 0000776}; // BR into the immediate operand
    constexpr std::uint16_t out_of_range[]{0000776};       // BR to two bytes before the image

    try {
        const std::filesystem::path dir = argv[1];
        write_words(dir / "loop.bin", program);
        write_words(dir / "unsupported.bin", unsupported);
        write_words(dir / "overlap.bin", overlap);
        write_words(dir / "out-of-range.bin", out_of_range);
        write_system2(dir);
        write_bank_switch(dir);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
