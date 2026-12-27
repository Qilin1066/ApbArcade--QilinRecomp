// A minimal PNG writer: 8-bit RGBA, zlib "stored" blocks (no compression),
// for saving frames in tests and from qilin_run. No dependencies.
#include <algorithm>
#include <array>
#include <limits>
#include <cstddef>
#include <cstdio>
#include <span>

#include "gfx.hpp"
#include "../persistence.hpp"

namespace qilin::gfx {
namespace {

uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc = 0xFFFFFFFFu) {
    static constexpr auto table = [] {
        std::array<uint32_t, 256> values{};
        for (uint32_t i = 0; i < values.size(); ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            values[i] = c;
        }
        return values;
    }();
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

std::array<uint8_t, 4> be32(uint32_t x) {
    return {uint8_t(x >> 24), uint8_t(x >> 16), uint8_t(x >> 8), uint8_t(x)};
}

bool write_bytes(std::FILE* file, std::span<const uint8_t> bytes) {
    return bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
}

bool chunk(std::FILE* file, const char* type, std::span<const uint8_t> data) {
    const auto name = reinterpret_cast<const uint8_t*>(type);
    const uint32_t crc = crc32(data.data(), data.size(), crc32(name, 4)) ^ 0xFFFFFFFFu;
    return write_bytes(file, be32(uint32_t(data.size()))) && write_bytes(file, {name, 4}) &&
           write_bytes(file, data) && write_bytes(file, be32(crc));
}

}  // namespace

bool write_png(const std::string& path, const Image& image) {
    // PNG dimensions are positive 31-bit values. Check arithmetic before comparing byte counts.
    if (image.width == 0 || image.height == 0 || image.width > 0x7FFFFFFFu || image.height > 0x7FFFFFFFu) return false;
    const size_t row = size_t(image.width) * 4;
    if (row / 4 != image.width || row == std::numeric_limits<size_t>::max()) return false;
    if (image.height > std::numeric_limits<size_t>::max() / (row + 1) || image.rgba.size() != row * image.height) return false;
    // A single zlib stream spans the IDAT chunks. A stored block at a time
    // keeps working memory bounded and every chunk well below PNG's size limit.
    constexpr size_t block_size = 65535;
    std::vector<uint8_t> block;
    block.reserve(block_size + 11);  // zlib header, stored block header and Adler-32
    return persist::replace_stream(path, [&](std::FILE* file) {
        const std::array<uint8_t, 8> signature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        const auto w = be32(image.width), h = be32(image.height);
        const std::array<uint8_t, 13> ihdr{w[0], w[1], w[2], w[3], h[0], h[1], h[2], h[3], 8, 6, 0, 0, 0};
        if (!write_bytes(file, signature) || !chunk(file, "IHDR", ihdr)) return false;

        const size_t stride = row + 1;
        size_t remaining = stride * image.height;
        size_t column = 0, pixel_byte = 0;
        uint32_t a = 1, b = 0;
        block.insert(block.end(), {0x78, 0x01});
        while (remaining != 0) {
            const size_t n = std::min(block_size, remaining);
            remaining -= n;
            block.insert(block.end(), {uint8_t(remaining == 0), uint8_t(n), uint8_t(n >> 8), uint8_t(~n), uint8_t(~n >> 8)});
            // Adler-32 can accumulate 5,552 bytes in 32 bits between reductions,
            // even if every byte is 255 and both sums start at 65,520.
            constexpr size_t adler_batch = 5552;
            for (size_t done = 0; done < n;) {
                const size_t end = done + std::min(adler_batch, n - done);
                for (; done < end; ++done) {
                    const uint8_t byte = column == 0 ? 0 : image.rgba[pixel_byte++];
                    if (++column == stride) column = 0;
                    block.push_back(byte);
                    a += byte;
                    b += a;
                }
                a %= 65521;
                b %= 65521;
            }
            if (remaining == 0) {
                const auto checksum = be32((b << 16) | a);
                block.insert(block.end(), checksum.begin(), checksum.end());
            }
            if (!chunk(file, "IDAT", block)) return false;
            block.clear();
        }
        return chunk(file, "IEND", {});
    });
}

}  // namespace qilin::gfx
