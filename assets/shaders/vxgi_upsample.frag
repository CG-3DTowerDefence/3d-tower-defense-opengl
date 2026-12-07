#version 450 core
#include "ssao_depth.glsl"
layout(binding = 0) uniform sampler2D uIndirect;
layout(binding = 13) uniform sampler2D uNormal;
layout(binding = 15) uniform sampler2D uDepth;
uniform bool uViewOnly;
out vec4 FragColor;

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
    for (int i = 0; i < 4; ++i) {
        ivec2 delta = ivec2(i & 1, i >> 1);
        ivec2 q = clamp(base + delta, ivec2(0), halfSize - 1);
        ivec2 guide = GuidePixel(q, halfSize, full);
        float d = texelFetch(uDepth, guide, 0).r;
        if (d >= SsaoFarDepth) continue;
        vec3 normal = normalize(texelFetch(uNormal, guide, 0).xyz);
        vec2 linear = mix(1.0 - fraction, fraction, vec2(delta));
        float tolerance = max(0.00008, (1.0 - depth) * 0.09);
        float w = linear.x * linear.y * smoothstep(0.5, 0.95, dot(n, normal)) *
                  (1.0 - smoothstep(tolerance * 0.25, tolerance, abs(d - depth)));
        sum += w * texelFetch(uIndirect, q, 0).rgb;
        weights += w;
    }
    vec3 indirect = sum / max(weights, 0.30);
    FragColor = vec4(uViewOnly ? (1.0 - exp(-indirect * 5.0)) : indirect, 0);
}
