#version 450 core

#include "tone_mapping.glsl"

layout(binding = 0) uniform sampler2D uColor;
uniform float uExposure;

out vec4 FragColor;

void main() {
    vec2 uv = gl_FragCoord.xy / vec2(256.0);
    vec3 hdr = texture(uColor, uv).rgb;
    vec3 ldr = clamp(AcesFilmic(max(hdr * uExposure, vec3(0.0))), 0.0, 1.0);
    FragColor = vec4(LinearToSrgb(ldr), 1.0);
}
