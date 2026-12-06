#version 450 core

#include "tone_mapping.glsl"

in vec2 vUV;
out vec4 FragColor;
layout(binding = 0) uniform sampler2D uCalibrationHdr;
uniform float uExposure;
uniform bool uAces;

void main() {
    vec3 linear = max(texture(uCalibrationHdr, vUV).rgb * uExposure, 0.0);
    vec3 ldr = clamp(uAces ? AcesFilmic(linear) : linear, 0.0, 1.0);
    FragColor = vec4(LinearToSrgb(ldr), 1.0);
}
