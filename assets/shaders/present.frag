#version 450 core

#include "tone_mapping.glsl"

layout(binding = 0) uniform sampler2D uColor;
layout(binding = 1) uniform sampler2D uDepth;
uniform bool uAces;
uniform float uExposure;

out vec4 FragColor;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec3 color = max(texelFetch(uColor, pixel, 0).rgb * uExposure, 0.0);
    FragColor = vec4(clamp(uAces ? AcesFilmic(color) : color, 0.0, 1.0), 1.0);
    gl_FragDepth = texelFetch(uDepth, pixel, 0).r;
}
