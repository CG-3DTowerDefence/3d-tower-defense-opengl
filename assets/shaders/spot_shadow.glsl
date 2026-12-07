struct SpotShadowEntry {
    mat4 viewProj;
    vec4 uvRect; // uMin, vMin, uMax, vMax (half-texel inset)
};

layout(std430, binding = 4) readonly buffer SpotShadowAtlasBuffer {
    SpotShadowEntry spotShadows[16];
};

uniform sampler2D uSpotShadowAtlas;
uniform int uSpotShadowsEnabled;
uniform float uSpotShadowBias;

vec2 SpotAtlasUv(vec3 ndc, vec4 rect) {
    vec2 halfTexel = 0.5 / vec2(textureSize(uSpotShadowAtlas, 0));
    return mix(rect.xy - halfTexel, rect.zw + halfTexel, ndc.xy * 0.5 + 0.5);
}

// Lightweight 4-tap PCF inside the spotlight's clamped 512x512 atlas slot (zero cross-slot bleeding).
float SampleSpotShadowPcf(int slot, vec3 worldPos, vec3 normal, vec3 toLight) {
    if (uSpotShadowsEnabled == 0 || slot < 0 || slot >= 16) {
        return 1.0;
    }
    SpotShadowEntry entry = spotShadows[slot];
    vec4 clip = entry.viewProj * vec4(worldPos, 1.0);
    if (clip.w <= 1e-4) {
        return 1.0;
    }
    vec3 ndc = clip.xyz / clip.w;
    if (ndc.x < -1.0 || ndc.x > 1.0 || ndc.y < -1.0 || ndc.y > 1.0 || ndc.z < -1.0 || ndc.z > 1.0) {
        return 1.0;
    }
    vec2 atlasUv = SpotAtlasUv(ndc, entry.uvRect);
    float currentDepth = ndc.z * 0.5 + 0.5;
    float nDotL = max(dot(normal, toLight), 0.0);
    float bias = uSpotShadowBias + (1.0 - nDotL) * uSpotShadowBias * 1.6;

    vec2 texel = 1.0 / vec2(textureSize(uSpotShadowAtlas, 0));
    const vec2 offsets[4] = vec2[4](
        vec2(-0.75, -0.75), vec2(0.75, -0.75),
        vec2(-0.75,  0.75), vec2(0.75,  0.75)
    );
    float lit = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 sampleUv = clamp(atlasUv + offsets[i] * texel, entry.uvRect.xy, entry.uvRect.zw);
        float mapDepth = textureLod(uSpotShadowAtlas, sampleUv, 0.0).r;
        lit += (currentDepth - bias <= mapDepth) ? 1.0 : 0.0;
    }
    return lit * 0.25;
}

// Fast 1-tap depth comparison for volumetric raymarching (softened naturally by bilateral blur).
float SampleSpotShadowVolumetric(int slot, vec3 worldPos) {
    if (uSpotShadowsEnabled == 0 || slot < 0 || slot >= 16) {
        return 1.0;
    }
    SpotShadowEntry entry = spotShadows[slot];
    vec4 clip = entry.viewProj * vec4(worldPos, 1.0);
    if (clip.w <= 1e-4) {
        return 1.0;
    }
    vec3 ndc = clip.xyz / clip.w;
    if (ndc.x < -1.0 || ndc.x > 1.0 || ndc.y < -1.0 || ndc.y > 1.0 || ndc.z < -1.0 || ndc.z > 1.0) {
        return 1.0;
    }
    vec2 atlasUv = clamp(SpotAtlasUv(ndc, entry.uvRect), entry.uvRect.xy, entry.uvRect.zw);
    float currentDepth = ndc.z * 0.5 + 0.5;
    float mapDepth = textureLod(uSpotShadowAtlas, atlasUv, 0.0).r;
    return (currentDepth - uSpotShadowBias * 1.8 <= mapDepth) ? 1.0 : 0.0;
}
