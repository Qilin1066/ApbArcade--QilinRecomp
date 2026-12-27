// Shared by the presentation shaders: the frame and the push constants
// (renderer.cpp's PresentPush has the same layout).

layout(set = 0, binding = 0) uniform sampler2D frame;   // the game's frame, nearest-pixel sampler

layout(push_constant) uniform Push {
    vec2 source_size;   // the frame, in pixels
    vec2 output_size;   // the viewport it fills, in window pixels
    float scanlines;    // CRT: how dark the gaps between scanlines are, 0..1
    float mask;         // CRT: the phosphor stripes' strength, 0..1
    uint flags;         // bit 0: the tube's scanlines run down the frame (an upright monitor, as APB's); bit 1: own colours
    float unused;
    // The player's own colours (colours.hpp): what red, green and blue each are made of and what is
    // added, then the power each is raised to. Without bit 1 the picture is shown bit for bit.
    vec4 red, green, blue;
    float gamma;
} push;

vec4 shown(vec3 c) {
    if ((push.flags & 2u) != 0u) {
        const vec4 from = vec4(c, 1.0);
        c = clamp(vec3(dot(push.red, from), dot(push.green, from), dot(push.blue, from)), 0.0, 1.0);
        if (push.gamma != 1.0) c = pow(c, vec3(push.gamma));
    }
    return vec4(c, 1.0);
}

vec3 texel(ivec2 p) {
    return texelFetch(frame, clamp(p, ivec2(0), ivec2(push.source_size) - 1), 0).rgb;
}
