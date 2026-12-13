#pragma once
#include "gfx.hpp"
#include <charconv>
#include <algorithm>
#include <utility>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace qilin::tools {
struct FrameOutput { std::uint64_t frame; std::string path; };
template<class Integer> inline bool capture_integer(std::string_view value, Integer& number) {
    if (value.empty()) return false;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size();
}
inline std::expected<FrameOutput, std::string> parse_frame_output(std::string_view value) {
    const auto colon = value.find(':');
    std::uint64_t frame = 0;
    if (colon == std::string_view::npos || !capture_integer(value.substr(0, colon), frame) || colon + 1 == value.size() ||
        std::ranges::any_of(value.substr(colon + 1), [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
        return std::unexpected("--frame-out wants FRAME:FILE");
    return FrameOutput{frame, std::string(value.substr(colon + 1))};
}
inline std::expected<gfx::Config, std::string> parse_capture_look(std::string_view value) {
    const auto colon = value.find(':'), x = value.find('x', colon == std::string_view::npos ? 0 : colon);
    gfx::Config config;
    std::swap(config.width, config.height); config.upright_tube = true;
    const auto effect = value.substr(0, colon);
    if (colon == std::string_view::npos || x == std::string_view::npos ||
        !capture_integer(value.substr(colon + 1, x - colon - 1), config.output_width) || !config.output_width ||
        !capture_integer(value.substr(x + 1), config.output_height) || !config.output_height ||
        (effect != "none" && effect != "pixel_art" && effect != "crt"))
        return std::unexpected("--look wants EFFECT:WxH (EFFECT none, pixel_art or crt)");
    if (config.output_width > gfx::kMaxImageDimension || config.output_height > gfx::kMaxImageDimension)
        return std::unexpected("--look dimensions must be at most " + std::to_string(gfx::kMaxImageDimension));
    config.effect = effect == "crt" ? gfx::Effect::crt : effect == "pixel_art" ? gfx::Effect::pixel_art : gfx::Effect::none;
    return config;
}
} // namespace qilin::tools
