#version 450
// The frame's pixels as they are (nearest), for the player's own colours: without those the picture
// needs no shader, a blit shows it.
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 colour;

void main() { colour = shown(texel(ivec2(floor(uv * push.source_size)))); }
