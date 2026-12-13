#pragma once
// A 16-bit stereo PCM WAV file, written at the end of a run (--wav FILE).

#include "persistence.hpp"
#include <cstdint>
#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace qilin::tools {

// WAV rates are integers; chip clocks need not be. A rational source rate
// enables a windowed-sinc conversion instead of labelling fractional-rate
// samples with a slightly wrong timebase. Zero numerator means no conversion.
inline bool write_wav(const std::string& path, const std::vector<std::int16_t>& frames, std::uint32_t rate,
                      std::uint32_t source_numerator = 0, std::uint32_t source_denominator = 1) {
    if (!rate || !source_denominator || frames.size() % 2 != 0) return false;
    if (!source_numerator) { source_numerator = rate; source_denominator = 1; }
    const std::uint64_t target = static_cast<std::uint64_t>(rate) * source_denominator;
    const std::uint64_t input_count = frames.size() / 2;
    if (input_count > std::numeric_limits<std::uint64_t>::max() / target) return false;
    const std::uint64_t count = input_count * target / source_numerator;
    if (count > (std::numeric_limits<std::uint32_t>::max() - 36u) / 4u || rate > std::numeric_limits<std::uint32_t>::max() / 4u) return false;
    return persist::replace_stream(path, [&](std::FILE* out) {
        const auto data_bytes = static_cast<std::uint32_t>(count * 4);
        const auto write = [out](const void* bytes, size_t size) {
            return !size || std::fwrite(bytes, 1, size, out) == size;
        };
        const auto u32 = [&](std::uint32_t v) {
            const std::array<std::uint8_t, 4> bytes{std::uint8_t(v), std::uint8_t(v >> 8), std::uint8_t(v >> 16), std::uint8_t(v >> 24)};
            return write(bytes.data(), bytes.size());
        };
        if (!write("RIFF", 4) || !u32(36 + data_bytes) || !write("WAVEfmt ", 8) ||
            !u32(16) || !u32(0x00020001) || !u32(rate) || !u32(rate * 4) || !u32(0x00100004) ||
            !write("data", 4) || !u32(data_bytes)) return false;
        if constexpr (std::endian::native == std::endian::little) {
            if (source_numerator == target) return write(frames.data(), data_bytes);
        }
        std::array<std::uint8_t, 16384> block{};
        size_t used = 0;
        const auto sample16 = [&](std::uint16_t value) {
            block[used++] = std::uint8_t(value);
            block[used++] = std::uint8_t(value >> 8);
            if (used != block.size()) return true;
            used = 0;
            return write(block.data(), block.size());
        };
        if (source_numerator == target) {
            for (const std::int16_t sample : frames)
                if (!sample16(static_cast<std::uint16_t>(sample))) return false;
        } else if (count) {
            constexpr int phases = 1024, radius = 16, taps = radius * 2;
            constexpr double pi = 3.14159265358979323846;
            const double cutoff = std::min(1.0, static_cast<double>(target) / source_numerator);
            std::vector<std::array<double, taps>> coefficients(phases);
            for (int phase = 0; phase < phases; ++phase) {
                double total = 0;
                for (int tap = 0; tap < taps; ++tap) {
                    const double x = tap - radius + 1 - static_cast<double>(phase) / phases;
                    const double sinc = std::abs(x) < 1e-12 ? cutoff : std::sin(pi * cutoff * x) / (pi * x);
                    const double window = std::abs(x) >= radius ? 0 : 0.42 + 0.5 * std::cos(pi * x / radius) + 0.08 * std::cos(2 * pi * x / radius);
                    total += coefficients[phase][tap] = sinc * window;
                }
                for (auto& coefficient : coefficients[phase]) coefficient /= total;
            }
            for (std::uint64_t sample = 0; sample < count; ++sample) {
                const auto position = sample * source_numerator;
                const auto index = static_cast<std::int64_t>(position / target);
                const auto phase = std::min(phases - 1, static_cast<int>(static_cast<double>(position % target) / static_cast<double>(target) * phases));
                double mixed[2]{};
                for (int tap = 0; tap < taps; ++tap) {
                    const auto at = std::clamp<std::int64_t>(index + tap - radius + 1, 0, static_cast<std::int64_t>(input_count) - 1);
                    for (int channel = 0; channel < 2; ++channel)
                        mixed[channel] += frames[static_cast<std::size_t>(at) * 2 + channel] * coefficients[phase][tap];
                }
                for (const double value : mixed) {
                    const auto pcm = static_cast<std::int16_t>(std::clamp(std::lround(value), -32768L, 32767L));
                    if (!sample16(static_cast<std::uint16_t>(pcm))) return false;
                }
            }
        }
        return write(block.data(), used);
    });
}

} // namespace qilin::tools
