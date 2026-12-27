#include "system2_video.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#elif defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#endif

namespace qilin::sys2 {

namespace {

// A gfx_layout with planes {0, 4} and, for 4 bits, {half, half + 4}: x in
// groups of 4 bits, 8 bits apart; y every 'row_bits'; 'element_bits' each.
// MAME reads graphics bits most significant first, so each byte holds four
// pixels' two bits: pixel i's high bit at 7 - i, its low bit at 3 - i. A
// byte at a time through a table (once bit by bit: 9 ms of every start for
// the tiles and sprites, now 2 ms, the same pixels).
constexpr auto pixel_pairs = [] {
    std::array<std::array<std::uint8_t, 4>, 256> table{};
    for (unsigned b = 0; b < 256; ++b)
        for (unsigned i = 0; i < 4; ++i)
            table[b][i] = static_cast<std::uint8_t>((((b >> (7 - i)) & 1) << 1) | ((b >> (3 - i)) & 1));
    return table;
}();

void decode(std::span<const std::uint8_t> region, unsigned size, bool four_planes, unsigned row_bits, unsigned element_bits,
            std::vector<std::uint8_t>& out, unsigned& count) {
    const std::size_t half = four_planes ? region.size() / 2 : 0;   // (in bytes)
    count = static_cast<unsigned>((four_planes ? half : region.size()) * 8 / element_bits);
    out.assign(static_cast<std::size_t>(count) * size * size, 0);
    const unsigned row_bytes = row_bits / 8, element_bytes = element_bits / 8;
    std::uint8_t* dst = out.data();
    for (unsigned code = 0; code < count; ++code) {
        for (unsigned y = 0; y < size; ++y) {
            const std::uint8_t* src = region.data() + static_cast<std::size_t>(code) * element_bytes + y * row_bytes;
            for (unsigned x = 0; x < size; x += 4, dst += 4) {
                const auto& high = pixel_pairs[src[x / 4]];
                if (four_planes) {
                    const auto& low = pixel_pairs[src[half + x / 4]];
                    for (unsigned i = 0; i < 4; ++i) dst[i] = static_cast<std::uint8_t>((high[i] << 2) | low[i]);
                } else {
                    for (unsigned i = 0; i < 4; ++i) dst[i] = high[i];
                }
            }
        }
    }
}

} // namespace

Graphics::Graphics(const rom::RomSet& set)
    : Graphics(set.region(rom::Region::tiles), set.region(rom::Region::sprites), set.region(rom::Region::chars)) {}

Graphics::Graphics(std::span<const std::uint8_t> tiles, std::span<const std::uint8_t> sprites, std::span<const std::uint8_t> chars) {
    decode(tiles, 8, true, 16, 128, tiles_, tile_count_);             // pflayout
    decode(sprites, 16, true, 32, 512, sprites_, sprite_count_);      // molayout
    decode(chars, 8, false, 16, 128, chars_, char_count_);            // anlayout
    // Keep one blank element in an absent region so lookups can always wrap.
    if (!tile_count_) {
        tiles_.assign(64, 0);
        tile_count_ = 1;
    }
    if (!sprite_count_) {
        sprites_.assign(256, 15);   // transparent motion-object pen
        sprite_count_ = 1;
    }
    if (!char_count_) {
        chars_.assign(64, 0);
        char_count_ = 1;
    }
    char_rows_.assign(char_count_, 0);
    for (unsigned c = 0; c < char_count_; ++c)
        for (unsigned y = 0; y < 8; ++y)
            for (unsigned x = 0; x < 8; ++x)
                if (chars_[c * 64 + y * 8 + x]) char_rows_[c] = static_cast<std::uint8_t>(char_rows_[c] | 1u << y);
}

// The renderer works a row at a time and touches only what's there: tiles
// a span of pixels at a time, alphanumeric rows that have a visible pixel,
// and in the motion-object bitmap only the spans objects were drawn to. The
// result is pixel for pixel what MAME's screen_update makes.
void render(const Machine& machine, const Graphics& graphics, Frame& frame, int first, int last) {
    render(RenderView{machine.video().pages(), machine.playfield_scroll_x(), machine.playfield_scroll_y(),
                      {machine.playfield_tile_bank(0), machine.playfield_tile_bank(1)}}, graphics, frame, first, last);
}

void render(const RenderView& view, const Graphics& graphics, Frame& frame, int first, int last) {
    constexpr int W = Frame::width, H = Frame::height;
    first = std::max(first, 0);
    last = std::min(last, H - 1);
    if (first > last) return;
    const auto& pages = view.pages;
    const int sx = view.scroll_x, sy = view.scroll_y;
    const auto& banks = view.banks;
    auto playfield_data = [&](int tx, int ty) {
        const unsigned index = static_cast<unsigned>((ty >> 3) * 128 + (tx >> 3));
        return index < 0x1000 ? pages[1][index] : pages[2][index & 0xfff];
    };

    // Look up a playfield cell once for the visible part of its tile row.
    // Keep the interior loop at eight pixels so its writes can be widened.
    static_assert(W % 8 == 0);
    const int left_offset = sx & 7;
    const int left_pixels = left_offset ? 8 - left_offset : 0;
    const int right_edge = W - left_offset;
    for (int y = first; y <= last;) {
        const int ty = (y + sy) & 511;
        const int rows = std::min(8 - (ty & 7), last - y + 1);
        std::uint16_t* out = &frame.pens[static_cast<std::size_t>(y) * W];
        auto draw_tile = [&]<bool Full>(int x, int from, int count) {
            const int tx = (x + sx) & 1023;
            const std::uint16_t data = playfield_data(tx, ty);
            const unsigned code = (banks[(data >> 10) & 1] << 10) | (data & 0x3ff);
            const auto base = static_cast<std::uint16_t>(128 + ((data >> 11) & 7) * 16);
            const std::uint8_t* pixels = graphics.tile(code) + (ty & 7) * 8 + from;
            for (int r = 0; r < rows; ++r) {
                const std::uint8_t* src = pixels + r * 8;
                std::uint16_t* dst = out + r * W + x;
                if constexpr (Full) {
#if defined(__SSE2__) || defined(_M_X64)
                    const __m128i pens = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(src));
                    const __m128i indices = _mm_unpacklo_epi8(pens, _mm_setzero_si128());
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_add_epi16(indices, _mm_set1_epi16(static_cast<short>(base))));
#elif defined(__aarch64__) || defined(_M_ARM64)
                    vst1q_u16(dst, vaddq_u16(vmovl_u8(vld1_u8(src)), vdupq_n_u16(base)));
#else
                    for (int i = 0; i < 8; ++i) dst[i] = static_cast<std::uint16_t>(base + src[i]);
#endif
                } else {
                    for (int i = 0; i < count; ++i) dst[i] = static_cast<std::uint16_t>(base + src[i]);
                }
            }
        };
        if (left_pixels) draw_tile.operator()<false>(0, left_offset, left_pixels);
        for (int x = left_pixels; x < right_edge; x += 8) draw_tile.operator()<true>(x, 0, 8);
        if (left_offset) draw_tile.operator()<false>(right_edge, 0, left_offset);
        y += rows;
    }

    // Motion objects into their own bitmap (0xFFFF: nothing), as atarimo.cpp
    // does for APB's configuration: linked from entry 0, drawn in list order,
    // 16 pixels wide, a set neighbor bit placing one 16 pixels right of the
    // one before, positions wrapped against MAME's 640 x 416 screen bitmap.
    // The bitmap is all 0xFFFF between calls; spans drawn are noted per row.
    thread_local std::vector<std::uint16_t> mo(static_cast<std::size_t>(W) * H, 0xffff);
    std::array<std::int16_t, H> span_from, span_to;
    std::fill(span_from.begin() + first, span_from.begin() + last + 1, std::int16_t{W});
    std::fill(span_to.begin() + first, span_to.begin() + last + 1, std::int16_t{-1});
    constexpr int bitmap_width = 640, bitmap_height = 416;
    std::array<bool, 256> visited{};
    int last_xpos = 0;
    for (unsigned link = 0, n = 0; n < 256 && !visited[link]; ++n) {
        visited[link] = true;
        const std::uint16_t* e = &pages[0][0xc00 + link * 4];
        link = (e[3] >> 3) & 0xff;
        unsigned code = (e[1] & 0x7ff) | ((e[0] & 7u) << 11);
        const unsigned color = ((e[3] >> 12) & 3) * 16 | (static_cast<unsigned>((e[3] >> 14) & 3) << 12);
        int xpos = (e[2] >> 6) & 0x3ff;
        const int height = ((e[1] >> 11) & 7) + 1;
        const bool hflip = (e[1] & 0x4000) != 0;
        int ypos = -((e[0] >> 6) & 0x1ff) - height * 16;
        if (e[1] & 0x8000) xpos = last_xpos + 16;
        last_xpos = xpos;
        xpos &= 1023;
        ypos &= 511;
        if (xpos >= bitmap_width) xpos -= 1024;
        if (ypos >= bitmap_height) ypos -= 512;
        if (xpos <= -16 || xpos >= W) continue;
        const int px0 = std::max(0, -xpos), px1 = std::min(16, W - xpos);
        for (int t = 0; t < height; ++t, ++code) {
            const int top = ypos + t * 16;
            if (top <= first - 16) continue;
            if (top > last) break;
            const std::uint8_t* pixels = graphics.sprite(code);
            for (int py = std::max(0, first - top); py < 16 && top + py <= last; ++py) {
                const int y = top + py;
                std::uint16_t* row = &mo[static_cast<std::size_t>(y) * W];
                const std::uint8_t* src = pixels + py * 16;
                bool any = false;
#if defined(__SSE2__) || defined(_M_X64)
                if (!hflip && px0 == 0 && px1 == 16) {
                    const __m128i pens = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
                    const __m128i holes = _mm_cmpeq_epi8(pens, _mm_set1_epi8(15));
                    if (_mm_movemask_epi8(holes) == 0xffff) continue;
                    const __m128i base = _mm_set1_epi16(static_cast<short>(color));
                    const __m128i zero = _mm_setzero_si128();
                    const auto store = [&](int offset, __m128i indices, __m128i keep) {
                        auto* dst = reinterpret_cast<__m128i*>(row + xpos + offset);
                        const __m128i prior = _mm_loadu_si128(dst);
                        const __m128i next = _mm_add_epi16(indices, base);
                        _mm_storeu_si128(dst, _mm_or_si128(_mm_and_si128(keep, prior), _mm_andnot_si128(keep, next)));
                    };
                    store(0, _mm_unpacklo_epi8(pens, zero), _mm_unpacklo_epi8(holes, holes));
                    store(8, _mm_unpackhi_epi8(pens, zero), _mm_unpackhi_epi8(holes, holes));
                    any = true;
                } else
#endif
                {
                    for (int px = px0; px < px1; ++px) {
                        const auto pen = src[hflip ? 15 - px : px];
                        if (pen != 15) {
                            row[xpos + px] = static_cast<std::uint16_t>(pen + color);
                            any = true;
                        }
                    }
                }
                if (any) {
                    span_from[y] = static_cast<std::int16_t>(std::min<int>(span_from[y], xpos + px0));
                    span_to[y] = static_cast<std::int16_t>(std::max<int>(span_to[y], xpos + px1 - 1));
                }
            }
        }
    }
    // MAME's merge: a motion object loses only to playfield pens 8-15 of a
    // tile whose priority category, with the object's, has bit 1 set.
    for (int y = first; y <= last; ++y) {
        if (span_to[y] < 0) continue;
        const int ty = (y + sy) & 511;
        std::uint16_t* row = &mo[static_cast<std::size_t>(y) * W];
        std::uint16_t* out = &frame.pens[static_cast<std::size_t>(y) * W];
        for (int x = span_from[y]; x <= span_to[y]; ++x) {
            const std::uint16_t m = row[x];
            if (m == 0xffff) continue;
            row[x] = 0xffff;
            const int category = (~playfield_data((x + sx) & 1023, ty) >> 14) & 3;
            if (((m >> 12) + category) & 2) {
                if (!(out[x] & 0x08)) out[x] = m & 0x0fff;
            } else {
                out[x] = m & 0x0fff;
            }
        }
    }

    // A character cell keeps its code and colour for up to eight scanlines.
    // Intersect its visible rows with this band's portion of the cell.
    for (int y = first; y <= last;) {
        const int top = y & ~7;
        const int end = std::min(top + 8, last + 1);
        const unsigned visible_rows = ((1u << (end - top)) - 1) & ~((1u << (y - top)) - 1);
        const std::uint16_t* cells = &pages[0][(top >> 3) * 64];
        std::uint16_t* out = &frame.pens[static_cast<std::size_t>(top) * W];
        for (int c = 0; c < 64; ++c) {
            const std::uint16_t data = cells[c];
            const unsigned code = data & 0x3ffu;
            unsigned rows = graphics.character_rows(code) & visible_rows;
            if (!rows) continue;
            const std::uint8_t* pixels = graphics.character(code);
            const auto base = static_cast<std::uint16_t>(64 + ((data >> 13) & 7) * 4);
            for (; rows; rows &= rows - 1) {
                const int r = std::countr_zero(rows);
                const std::uint8_t* src = pixels + r * 8;
                std::uint16_t* dst = out + r * W + c * 8;
                for (int i = 0; i < 8; ++i)
                    if (src[i]) dst[i] = static_cast<std::uint16_t>(base + src[i]);
            }
        }
        y = end;
    }
}

void Video::draw_through(const Machine& machine, int scanline) {
    // A request from vblank (lines 384-415) draws nothing: MAME clips it to
    // the visible area, which ends at 383, and starts the next frame's
    // drawing at line 0. (Clamping it to 383 drew the whole next frame early,
    // with the list the game was about to replace: APB rewrites the motion
    // object list's head at line ~392 for the top of the screen and ~194 for
    // the bottom, so cars came and went with the wrong half's list.)
    if (scanline >= static_cast<int>(Frame::height) || scanline < next_line_) return;
    if (!only_.empty() && std::ranges::find(only_, frames_) == only_.end()) return;
    profile::Scope measured(profiler, profile::Stage::video);
    render(machine, graphics_, *drawing_, next_line_, scanline);
    ++bands_;
    next_line_ = scanline + 1;
}

void Video::vblank(const Machine& machine) {
    draw_through(machine, Frame::height - 1);
    if (next_line_ == static_cast<int>(Frame::height)) std::swap(drawing_, done_);
    next_line_ = 0;
    ++frames_;
}

std::vector<std::uint8_t> to_rgba(const Frame& frame, const PaletteRam& palette) {
    constexpr unsigned W = Frame::width, H = Frame::height;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(W) * H * 4);
    for (unsigned y = 0; y < H; ++y) {
        for (unsigned x = 0; x < W; ++x) {
            // ROT270: source (x, y) goes to (y, W - 1 - x) of an H-wide image.
            const auto c = palette.color(static_cast<std::uint8_t>(frame.pens[y * W + x]));
            auto* p = &out[((W - 1 - x) * H + y) * 4];
            p[0] = c.red;
            p[1] = c.green;
            p[2] = c.blue;
            p[3] = 255;
        }
    }
    return out;
}

void to_bgra(const Frame& frame, const PaletteRam& palette, std::uint32_t* out) {
    constexpr unsigned W = Frame::width, H = Frame::height;
    std::array<std::uint32_t, 256> lookup;
    for (unsigned i = 0; i < 256; ++i) {
        const auto c = palette.color(static_cast<std::uint8_t>(i));
        const std::array<std::uint8_t, 4> bytes{c.blue, c.green, c.red, 255};
        std::memcpy(&lookup[i], bytes.data(), 4);
    }
    // ROT270, as to_rgba: source row y becomes destination column y, read
    // bottom to top. In 32 x 32 blocks: each block's reads (32 rows of 64
    // bytes) and writes (32 runs of 128 bytes) stay in the cache, where a
    // whole column at a time wrote every pixel 1.5 KB from the last.
    constexpr unsigned block = 32;
    static_assert(W % block == 0 && H % block == 0);
#if defined(__SSE2__) || defined(_M_X64)
    // Gather four adjacent pixels from each row and transpose the 4 x 4 tile
    // into contiguous rotated output. Keep the lookup and rotation identical.
    for (unsigned y0 = 0; y0 < H; y0 += block)
        for (unsigned x0 = 0; x0 < W; x0 += block)
            for (unsigned x = x0; x < x0 + block; x += 4) {
                uint32_t* column = &out[(W - 1 - x) * H + y0];
                for (unsigned y = y0; y < y0 + block; y += 4) {
                    const uint16_t* pens = &frame.pens[y * W + x];
                    const auto row = [&](unsigned dy) {
                        const uint16_t* src = pens + dy * W;
                        return _mm_setr_epi32(
                            std::bit_cast<int32_t>(lookup[src[0] & 0xff]), std::bit_cast<int32_t>(lookup[src[1] & 0xff]),
                            std::bit_cast<int32_t>(lookup[src[2] & 0xff]), std::bit_cast<int32_t>(lookup[src[3] & 0xff]));
                    };
                    const __m128i a = row(0), b = row(1), c = row(2), d = row(3);
                    const __m128i ab_low = _mm_unpacklo_epi32(a, b), cd_low = _mm_unpacklo_epi32(c, d);
                    const __m128i ab_high = _mm_unpackhi_epi32(a, b), cd_high = _mm_unpackhi_epi32(c, d);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(column), _mm_unpacklo_epi64(ab_low, cd_low));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(column - H), _mm_unpackhi_epi64(ab_low, cd_low));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(column - 2 * H), _mm_unpacklo_epi64(ab_high, cd_high));
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(column - 3 * H), _mm_unpackhi_epi64(ab_high, cd_high));
                    column += 4;
                }
            }
#else
    for (unsigned y0 = 0; y0 < H; y0 += block)
        for (unsigned x0 = 0; x0 < W; x0 += block)
            for (unsigned x = x0; x < x0 + block; ++x) {
                std::uint32_t* column = &out[(W - 1 - x) * H + y0];
                const std::uint16_t* pens = &frame.pens[y0 * W + x];
                for (unsigned i = 0; i < block; ++i) column[i] = lookup[pens[i * W] & 0xff];
            }
#endif
}

} // namespace qilin::sys2
