#version 450 core

#include "ssao_depth.glsl"

layout(binding = 0) uniform sampler2D uSource;
layout(binding = 11) uniform sampler2D uSsao;
layout(binding = 12) uniform sampler2D uAlbedoAo;
layout(binding = 13) uniform sampler2D uNormal;
layout(binding = 14) uniform sampler2D uEmissiveMetallic;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform vec2 uProjZ;
uniform bool uVertical;
uniform bool uViewOnly;
uniform bool uUseSsao;
uniform float uSsgiIntensity;

out vec4 FragColor;

float GuideWeight(ivec2 pixel, float centerZ, vec3 centerNormal) {
    float depth = texelFetch(uSceneDepth, pixel, 0).r;
    if (depth >= SsaoFarDepth) {
        return 0.0;
    }
    vec3 n = normalize(texelFetch(uNormal, pixel, 0).xyz);
    float delta = abs(SsaoViewZ(depth, uProjZ) - centerZ);
    float depthTolerance = 0.09 + 0.007 * abs(centerZ);
    float depthWeight = 1.0 - smoothstep(depthTolerance * 0.28, depthTolerance, delta);
    return depthWeight * smoothstep(0.58, 0.96, dot(centerNormal, n));
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 fullExtent = textureSize(uSceneDepth, 0);
    ivec2 halfExtent = textureSize(uSource, 0);
#ifdef TD_SSGI_COMPOSITE
    ivec2 center = pixel;
#else
    ivec2 center = GuidePixel(pixel, halfExtent, fullExtent);
#endif
    float depth = texelFetch(uSceneDepth, center, 0).r;
    FragColor = vec4(0.0);
    if (depth >= SsaoFarDepth) {
        return;
    }
    float centerZ = SsaoViewZ(depth, uProjZ);
    vec3 n = normalize(texelFetch(uNormal, center, 0).xyz);
    vec3 sum = vec3(0.0);
    float weights = 0.0;
#ifdef TD_SSGI_COMPOSITE
    vec2 uv = (vec2(pixel) + 0.5) / vec2(fullExtent);
    vec2 samplePos = uv * vec2(halfExtent) - 0.5;
    ivec2 base = ivec2(floor(samplePos));
    vec2 fraction = fract(samplePos);
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 p = clamp(base + ivec2(x, y), ivec2(0), halfExtent - 1);
            vec2 linear = mix(1.0 - fraction, fraction, vec2(x, y));
            float w = linear.x * linear.y * GuideWeight(GuidePixel(p, halfExtent, fullExtent), centerZ, n);
            sum += texelFetch(uSource, p, 0).rgb * w;
            weights += w;
        }
    }
    vec4 albedoAo = texelFetch(uAlbedoAo, center, 0);
    float contactAo = uUseSsao ? texture(uSsao, uv).r : 1.0;
    float ao = mix(0.55, 1.0, min(albedoAo.a, contactAo));
    vec3 diffuse = albedoAo.rgb * (1.0 - texelFetch(uEmissiveMetallic, center, 0).a);
    vec3 indirect = sum / max(weights, 0.30) * ao * diffuse;
    if (uViewOnly) {
        FragColor = vec4(1.0 - exp(-indirect * uSsgiIntensity * 9.0), 1.0);
    } else {
        FragColor = vec4(min(indirect * uSsgiIntensity, vec3(0.45)), 0.0);
    }
#else
    ivec2 axis = uVertical ? ivec2(0, 1) : ivec2(1, 0);
    const float spatial[4] = float[4](1.0, 0.88, 0.57, 0.28);
    for (int tap = -3; tap <= 3; ++tap) {
        ivec2 p = clamp(pixel + axis * tap, ivec2(0), halfExtent - 1);
        float w = spatial[abs(tap)] * GuideWeight(GuidePixel(p, halfExtent, fullExtent), centerZ, n);
        sum += texelFetch(uSource, p, 0).rgb * w;
        weights += w;
    }
    FragColor = vec4(sum / max(weights, 0.001), 0.0);
#endif
}
