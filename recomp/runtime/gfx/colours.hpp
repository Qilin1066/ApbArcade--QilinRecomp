// The player's own colours for the picture (not the menu's), and the one step the shaders make of them.
// (From Ridge Racer 7's and Mario Kart: Double Dash!!'s.)
#pragma once

#include <cstdint>

namespace qilin::gfx {

// For eyes that tell some colours apart badly: what they lose of a colour is
// shown in the ones they do see (weak in red, in green, or in blue).
enum class ColourAid : uint8_t { off, red, green, blue };

// Brightness is added (-0.5..0.5), contrast (0.5..1.5) is about mid grey, saturation 0 (grey) .. 2,
// gamma over 1 lightens the dark parts (0.5..2).
struct PlayerColours {
    float brightness = 0, contrast = 1, saturation = 1, gamma = 1;
    ColourAid colour_aid = ColourAid::off;
    bool operator==(const PlayerColours&) const = default;
};

// They as one step for the last pass: each output is the row's weights of red, green and blue plus its
// fourth number, clamped, then raised to `power`.
struct Colours {
    float rows[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    float power = 1;
    bool own = false;  // false: the picture as it is, the step left out
};
inline Colours colours_of(const PlayerColours& p) {
    Colours c;
    if (p.brightness == 0 && p.contrast == 1 && p.saturation == 1 && p.gamma == 1 && p.colour_aid == ColourAid::off) return c;
    c.own = true;
    c.power = p.gamma > 0.1f ? 1 / p.gamma : 10;
    // What such eyes see of a colour (Machado, Oliveira and Fernandes 2009, at full strength)...
    constexpr float kSeen[3][3][3] = {
        {{0.152286f, 1.052583f, -0.204868f}, {0.114503f, 0.786281f, 0.099216f}, {-0.003882f, -0.048116f, 1.051998f}},
        {{0.367322f, 0.860646f, -0.227968f}, {0.280085f, 0.672501f, 0.047413f}, {-0.011820f, 0.042940f, 0.968881f}},
        {{1.255528f, -0.076749f, -0.178779f}, {-0.078411f, 0.930809f, 0.147602f}, {0.004733f, 0.691367f, 0.303900f}}};
    // ... and where the rest goes: red's and green's to the other two, blue's to red and green. Greys stay grey.
    constexpr float kMoved[2][3][3] = {{{0, 0, 0}, {0.7f, 1, 0}, {0.7f, 0, 1}}, {{1, 0, 0.7f}, {0, 1, 0.7f}, {0, 0, 0}}};
    float aid[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    if (p.colour_aid != ColourAid::off) {
        const auto& seen = kSeen[p.colour_aid == ColourAid::red ? 0 : p.colour_aid == ColourAid::green ? 1 : 2];
        const auto& moved = kMoved[p.colour_aid == ColourAid::blue];
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                for (int k = 0; k < 3; ++k) aid[row][col] += moved[row][k] * ((k == col ? 1.0f : 0.0f) - seen[k][col]);
    }
    constexpr float kLight[3] = {0.2126f, 0.7152f, 0.0722f};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            float sum = 0;
            for (int k = 0; k < 3; ++k) sum += (kLight[k] * (1 - p.saturation) + (k == row ? p.saturation : 0.0f)) * aid[k][col];
            c.rows[row][col] = sum * p.contrast;
        }
        c.rows[row][3] = 0.5f * (1 - p.contrast) + p.brightness;
    }
    return c;
}

}  // namespace qilin::gfx
