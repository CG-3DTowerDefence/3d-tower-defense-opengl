#version 450 core

#include "tone_mapping.glsl"

layout(binding = 0) uniform sampler2D uLinearColor;
out vec4 FragColor;

void main() {
    vec3 linear = texelFetch(uLinearColor, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 srgb = LinearToSrgb(linear);
    // Store perceptual sRGB luma in alpha for zero-overhead FXAA 3.11 reads.
    float luma = dot(srgb, vec3(0.299, 0.587, 0.114));
    FragColor = vec4(srgb, luma);
}
