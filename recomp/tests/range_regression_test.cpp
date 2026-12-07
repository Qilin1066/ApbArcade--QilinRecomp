// Range proofs must contain the T-11's real byte-operation result.
#include <array>
#include <cstdio>
#include <vector>
#include "cfg.hpp"
#include "vrange.hpp"

int main() {
    namespace rom = qilin::rom;
    int failures = 0;
    for (const auto before : {0x0034u, 0x1234u, 0xab00u}) {
        for (const auto source : {0xff00u, 0x8001u, 0x12ffu}) {
            std::array<std::vector<uint8_t>, rom::region_count> data;
            std::array<std::vector<bool>, rom::region_count> populated;
            const auto main = static_cast<size_t>(rom::Region::main_cpu);
            data[main].resize(0x90000); populated[main].resize(0x90000);
            uint32_t at = 0x8000;
            for (const uint16_t word : {uint16_t(012700), uint16_t(before), uint16_t(0152700), uint16_t(source), uint16_t(000207)}) {
                data[main][at] = uint8_t(word); data[main][at+1] = uint8_t(word >> 8);
                populated[main][at] = populated[main][at+1] = true; at += 2;
            }
            const auto image = rom::RomSet::from_regions(std::move(data), std::move(populated));
            const auto program = qilin::cfg::Program::analyze(image);
            const auto ranges = qilin::vrange::analyze(program);
            const auto result = ranges.find({0x8008,0});
            const auto expected = before | (source & 0xffu);
            if (result == ranges.end() || !result->second[0].constant() || (static_cast<uint32_t>(result->second[0].lo) & 0xffffu) != expected) {
                ++failures; std::fprintf(stderr, "BISB range lost preserved high byte: %04x | %04x, expected %04x\n", before, source, expected);
            }
        }
    }
    return failures ? 1 : 0;
}
