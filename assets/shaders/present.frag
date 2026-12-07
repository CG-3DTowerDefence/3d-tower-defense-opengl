#version 450 core

#include "tone_mapping.glsl"

layout(binding = 0) uniform sampler2D uColor;
layout(binding = 1) uniform sampler2D uDepth;
layout(binding = 12) uniform sampler2D uBloom;
uniform bool uAces;
uniform float uExposure;
uniform float uBloomIntensity;
uniform bool uBloomOnly;

out vec4 FragColor;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec3 hdr = texelFetch(uColor, pixel, 0).rgb;
    if (uBloomIntensity > 0.0 || uBloomOnly) {
        vec2 uv = gl_FragCoord.xy / vec2(textureSize(uColor, 0));
        vec3 glow = texture(uBloom, uv).rgb;
        hdr = uBloomOnly ? glow : hdr + glow * uBloomIntensity;
    }
    vec3 color = max(hdr * uExposure, 0.0);
    FragColor = vec4(clamp(uAces ? AcesFilmic(color) : color, 0.0, 1.0), 1.0);
    gl_FragDepth = texelFetch(uDepth, pixel, 0).r;
}
