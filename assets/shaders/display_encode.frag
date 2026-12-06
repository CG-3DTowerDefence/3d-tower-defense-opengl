#version 450 core

#include "tone_mapping.glsl"

layout(binding = 0) uniform sampler2D uLinearColor;
out vec4 FragColor;

void main() {
    vec3 linear = texelFetch(uLinearColor, ivec2(gl_FragCoord.xy), 0).rgb;
    FragColor = vec4(LinearToSrgb(linear), 1.0);
}
