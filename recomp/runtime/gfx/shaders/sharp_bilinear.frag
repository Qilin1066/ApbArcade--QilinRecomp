#version 450
// Sharp bilinear: the picture at a scale that isn't whole, with every
// source pixel kept square and sharp. Each pixel covers `scale` window
// pixels; inside it the colour stays flat, and only the last window pixel
// before its edge blends into the neighbour (bilinear across that one-pixel
// band). So pixels stay even in size and crisp, with no shimmer of uneven
// columns (nearest) and no blur (plain bilinear). Written for this project.
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() {
    const vec2 pos = uv * push.source_size;   // in source pixels, pixel centres at +0.5
    // Window pixels a source pixel covers (at least 1: smaller, plain bilinear).
    const vec2 scale = max(push.output_size / push.source_size, vec2(1.0));
    // Within a pixel, the distance from its centre; the flat part is all but
    // half a window pixel at each side, and the blend band is squeezed into that.
    const vec2 cell = floor(pos);
    const vec2 d = fract(pos) - 0.5;
    const vec2 flat_half = 0.5 - 0.5 / scale;
    const vec2 sample_pos = cell + 0.5 + (d - clamp(d, -flat_half, flat_half)) * scale;
    // Bilinear by hand from four texels (the frame's sampler is nearest).
    const vec2 q = sample_pos - 0.5;
    const ivec2 i = ivec2(floor(q));
    const vec2 t = q - floor(q);
    const vec3 top = mix(texel(i), texel(i + ivec2(1, 0)), t.x);
    const vec3 bottom = mix(texel(i + ivec2(0, 1)), texel(i + ivec2(1, 1)), t.x);
    colour = vec4(mix(top, bottom, t.y), 1.0);
}
