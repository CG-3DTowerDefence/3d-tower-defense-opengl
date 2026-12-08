#version 450 core
#include "ssao_depth.glsl"
layout(binding = 0) uniform sampler2D uIndirect;
layout(binding = 13) uniform sampler2D uNormal;
layout(binding = 15) uniform sampler2D uDepth;
uniform bool uViewOnly;
out vec4 FragColor;

float GuideWeight(ivec2 pixel, float depth, vec3 n, float tolerance) {
    float d = texelFetch(uDepth, pixel, 0).r;
    if (d >= SsaoFarDepth) return 0.0;
    vec3 normal = normalize(texelFetch(uNormal, pixel, 0).xyz);
    return smoothstep(0.5, 0.95, dot(n, normal)) *
           (1.0 - smoothstep(tolerance * 0.25, tolerance, abs(d - depth)));
}

void main() {
    FragColor = vec4(0);
    ivec2 full = textureSize(uDepth, 0);
    ivec2 halfSize = textureSize(uIndirect, 0);
    ivec2 p = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(uDepth, p, 0).r;
    if (depth >= SsaoFarDepth) return;
    vec3 n = normalize(texelFetch(uNormal, p, 0).xyz);
    vec2 samplePos = gl_FragCoord.xy * vec2(halfSize) / vec2(full) - 0.5;
    vec2 fraction = fract(samplePos);
    ivec2 base = ivec2(floor(samplePos));
    vec3 sum = vec3(0);
    float weights = 0.0;
    float tolerance = max(0.00008, (1.0 - depth) * 0.09);
    for (int i = 0; i < 4; ++i) {
        ivec2 delta = ivec2(i & 1, i >> 1);
        ivec2 q = clamp(base + delta, ivec2(0), halfSize - 1);
        ivec2 guide = GuidePixel(q, halfSize, full);
        vec2 linear = mix(1.0 - fraction, fraction, vec2(delta));
        float w = linear.x * linear.y * GuideWeight(guide, depth, n, tolerance);
        sum += w * texelFetch(uIndirect, q, 0).rgb;
        weights += w;
    }
    // Smooth the residual cone-step noise across the same surface. Keep the
    // basic bilateral result near silhouettes and reject taps across a wall.
    if (weights > 0.70) {
        const ivec2 axis[4] = ivec2[4](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
        ivec2 center = ivec2(round(samplePos));
        int radius = clamp(int(round(float(halfSize.x) / 320.0)), 1, 3);
        for (int i = 0; i < 4; ++i) {
            ivec2 q = center + axis[i] * radius;
            if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, halfSize))) continue;
            ivec2 guide = GuidePixel(q, halfSize, full);
            float w = 0.23 * GuideWeight(guide, depth, n, tolerance)
                           * GuideWeight((guide + p) / 2, depth, n, tolerance);
            sum += w * texelFetch(uIndirect, q, 0).rgb;
            weights += w;
        }
    }
    vec3 indirect = sum / max(weights, 0.30);
    FragColor = vec4(uViewOnly ? (1.0 - exp(-indirect * 5.0)) : indirect, 0);
}
