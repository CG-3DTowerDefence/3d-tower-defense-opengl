#version 450 core

#include "tone_mapping.glsl"

layout(binding = 0) uniform sampler2D uColor;
layout(binding = 1) uniform sampler2D uDepth;
layout(binding = 12) uniform sampler2D uBloom;
layout(binding = 13) uniform sampler3D uLutA;
layout(binding = 14) uniform sampler3D uLutB;

layout(std430, binding = 6) readonly buffer ExposureState {
    float adaptedLum;
    float exposure;
    float targetExposure;
    float pad;
} uAutoExposure;

uniform bool uAces;
uniform float uExposure;
uniform bool uUseAutoExposure;
uniform float uBloomIntensity;
uniform bool uBloomOnly;
uniform bool uLutEnabled;
uniform float uLutStrength;
uniform float uLutBlend;
uniform float uVignetteIntensity;

out vec4 FragColor;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 extent = vec2(textureSize(uColor, 0));
    vec2 uv = gl_FragCoord.xy / max(extent, vec2(1.0));
    vec3 hdr = texelFetch(uColor, pixel, 0).rgb;
    if (uBloomIntensity > 0.0 || uBloomOnly) {
        vec3 glow = texture(uBloom, uv).rgb;
        hdr = uBloomOnly ? glow : hdr + glow * uBloomIntensity;
    }

    float activeExposure = uUseAutoExposure ? uAutoExposure.exposure : uExposure;
    vec3 color = max(hdr * activeExposure, 0.0);
    vec3 ldr = clamp(uAces ? AcesFilmic(color) : color, 0.0, 1.0);

    // Apply 3D LUT color grading & subtle vignette in [0, 1] sRGB LDR space,
    // then encode back to linear for the composite target so 3D overlays & 2D HUD remain 100% unaffected.
    if ((uLutEnabled && uLutStrength > 0.001) || uVignetteIntensity > 0.001) {
        vec3 srgb = clamp(LinearToSrgb(ldr), 0.0, 1.0);
        if (uLutEnabled && uLutStrength > 0.001) {
            vec3 lutCoord = (srgb * 31.0 + 0.5) / 32.0;
            vec3 lutA = texture(uLutA, lutCoord).rgb;
            vec3 lutB = texture(uLutB, lutCoord).rgb;
            vec3 graded = mix(lutA, lutB, clamp(uLutBlend, 0.0, 1.0));
            srgb = mix(srgb, graded, clamp(uLutStrength, 0.0, 1.0));
        }
        if (uVignetteIntensity > 0.001) {
            vec2 centered = uv * 2.0 - 1.0;
            float dist = length(centered);
            float vig = 1.0 - smoothstep(0.45, 1.48, dist) * clamp(uVignetteIntensity, 0.0, 1.0);
            srgb *= vig;
        }
        ldr = clamp(SrgbToLinear(clamp(srgb, 0.0, 1.0)), 0.0, 1.0);
    }

    FragColor = vec4(ldr, 1.0);
    gl_FragDepth = texelFetch(uDepth, pixel, 0).r;
}
