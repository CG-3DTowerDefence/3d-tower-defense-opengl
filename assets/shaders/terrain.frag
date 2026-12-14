#version 450 core

#include "pbr_surface.glsl"
#include "shadow_sampling.glsl"
#include "scene_lighting.glsl"
#include "tile_pom.glsl"

in vec3 vColor;
in vec3 vNormal;
in vec3 vWorldPosition;
in vec4 vTangent;
in vec4 vBaseMrUv;
in vec4 vNormalAoUv;
in vec2 vEmissiveUv;
in float vAlpha;
in vec4 vCurrClip;
in vec4 vPrevClip;

uniform vec4 uTint;
uniform int uLit;
uniform int uDarkness;
uniform int uFrostSurface;
uniform vec3 uGrid; // World origin X/Z and reciprocal tile width.

layout(binding = 0) uniform sampler2D uTerrain;       // RGBA32F: height, darkness vision, no-deploy surface
layout(binding = 1) uniform sampler2D uGroundEffects; // RGBA16F: resonance (xyz) + originium (w)
layout(binding = 7) uniform sampler2DArray uTerrainBaseColorArray; // 256x256x4 sRGB
layout(binding = 8) uniform sampler2DArray uTerrainNormalArray;    // 256x256x4 linear (RGB = normal, A = height)
layout(binding = 9) uniform sampler2DArray uTerrainMrArray;        // 256x256x4 linear (R = AO, G = Rough, B = Metal)
layout(binding = 10) uniform sampler2D uWetnessMap;                // 256x128 R16F SWE dynamic wetness
layout(binding = 11) uniform sampler2D uTerrainWeights;            // 16x8 RGBA8 per-tile base layer weights

uniform bool uPbr;
uniform bool uWriteGBuffer;
uniform float uNormalStrength = 1.0;
uniform float uAnimationTime;
uniform bool uPortalResonance;

// Step 13A: 4-channel Height-Lerp PBR + SWE dynamic wetness controls
uniform bool uTerrainPbrEnabled = true;
uniform float uHeightBlendDepth = 0.22;
uniform float uMarkerPreserve = 0.72;
uniform bool uDynamicWetness = true;
uniform float uWetDarken = 0.46;
uniform float uRainWetness;
uniform float uWetMinRoughness = 0.12;
uniform bool uViewWetness = false;
uniform vec2 uWaterGridMin = vec2(-8.0, -4.0);
uniform vec2 uWaterGridSize = vec2(16.0, 8.0);

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

const float kMaterialUvScale = 0.62;

vec3 TerrainColorDrift(vec2 grid) {
    // Slowly varying illumination-free tint over roughly five tiles.
    float value = sin(dot(grid, vec2(1.12, 0.51)) + 0.45 * sin(grid.y * 1.17));
    float warmth = sin(dot(grid, vec2(-0.47, 1.25)) + 0.38 * cos(grid.x * 0.96));
    return vec3(1.0 + 0.032 * value) + 0.018 * warmth * vec3(1.0, 0.24, -1.0);
}

vec4 HeightLerpWeights(vec4 h, vec4 w, float depth) {
    vec4 hw = h + w;
    float maxH = max(max(hw.x, hw.y), max(hw.z, hw.w)) - max(depth, 0.015);
    vec4 b = max(hw - maxH, vec4(0.0));
    return b / max(b.x + b.y + b.z + b.w, 1e-5);
}

// Elevation-aware 4-tap bilinear weights: blends organically across flat tile borders
// without leaking high-ground deck weights onto lowland paths across vertical cliff steps.
vec4 ComputeTerrainBaseWeights(vec2 grid, vec4 effects) {
    ivec2 dims = textureSize(uTerrain, 0);
    ivec2 centerCell = clamp(ivec2(floor(grid)), ivec2(0), dims - 1);
    float centerH = texelFetch(uTerrain, centerCell, 0).r;

    vec2 p = grid - 0.5;
    ivec2 c0 = ivec2(floor(p));
    vec2 f = fract(p);

    vec4 accum = vec4(0.0);
    float totalW = 0.0;
    for (int dy = 0; dy <= 1; ++dy) {
        float wy = dy == 0 ? (1.0 - f.y) : f.y;
        for (int dx = 0; dx <= 1; ++dx) {
            float wx = dx == 0 ? (1.0 - f.x) : f.x;
            ivec2 nb = clamp(c0 + ivec2(dx, dy), ivec2(0), dims - 1);
            float nbH = texelFetch(uTerrain, nb, 0).r;
            if (abs(nbH - centerH) < 0.16) {
                float bw = wx * wy;
                accum += texelFetch(uTerrainWeights, nb, 0) * bw;
                totalW += bw;
            }
        }
    }
    vec4 w = totalW > 1e-4 ? (accum / totalW) : texelFetch(uTerrainWeights, centerCell, 0);

    // Gentle low-frequency world-space perturbation so stone/dirt/mineral borders weave organically.
    float macro = sin(grid.x * 1.45 + cos(grid.y * 1.25)) * cos(grid.y * 1.65 - sin(grid.x * 1.10));
    float detail = sin(grid.x * 3.70 - grid.y * 2.90) * 0.5;
    float perturb = 0.037 * macro + 0.012 * detail;
    if (w.z < 0.65) {
        w.x = max(0.0, w.x + perturb);
        w.y = max(0.0, w.y - perturb);
    }
    if (effects.x > 0.05 || effects.w > 0.05) {
        w.w += 0.28 * max(effects.x, effects.w);
    }
    float sumW = max(w.x + w.y + w.z + w.w, 1e-5);
    return w / sumW;
}

float SampleTerrainPomHeight(vec2 uv, vec4 baseW, vec4 effects) {
    if (!uTerrainPbrEnabled) {
        return TileHeight(uv, effects);
    }
    vec4 h = vec4(0.0);
    vec2 materialUv = uv * kMaterialUvScale;
    if (baseW.x > 0.005) h.x = textureLod(uTerrainNormalArray, vec3(materialUv, 0.0), 0.0).a;
    if (baseW.y > 0.005) h.y = textureLod(uTerrainNormalArray, vec3(materialUv, 1.0), 0.0).a;
    if (baseW.z > 0.005) h.z = textureLod(uTerrainNormalArray, vec3(materialUv, 2.0), 0.0).a;
    if (baseW.w > 0.005) h.w = textureLod(uTerrainNormalArray, vec3(materialUv, 3.0), 0.0).a;
    vec4 b = HeightLerpWeights(h, baseW, uHeightBlendDepth);
    float texH = dot(h, b);

    vec2 cellUv = fract(uv);
    vec2 margins = min(cellUv, 1.0 - cellUv);
    float bevel = 1.0 - smoothstep(0.002, 0.019, min(margins.x, margins.y));
    float grooves = 0.0;
    if (effects.w > 0.0) {
        grooves += 0.52 * OriginiumVeins(uv) * effects.w;
    }
    if (effects.x > 0.0) {
        grooves += 0.58 * ResonanceGroove(cellUv) * effects.x;
    }
    float edgeDepth = mix(0.065, 0.025, b.y);
    return max(0.10, texH - edgeDepth * bevel - grooves);
}

vec3 TraceTerrainPom(vec2 uv, vec3 viewTs, float relief, vec4 baseW, vec4 effects) {
    int layers = int(round(mix(float(uPomMaxLayers), float(uPomMinLayers), clamp(viewTs.z, 0.0, 1.0))));
    float stepDepth = 1.0 / float(layers);
    vec2 stepUv = -viewTs.xy * (relief * stepDepth / max(viewTs.z, 0.28));
    vec2 current = uv;
    float depth = 0.0;
    float gap = depth - (1.0 - SampleTerrainPomHeight(current, baseW, effects));
    float previousGap = gap;
    for (int i = 0; i < layers && gap < 0.0; ++i) {
        previousGap = gap;
        current += stepUv;
        depth += stepDepth;
        gap = depth - (1.0 - SampleTerrainPomHeight(current, baseW, effects));
    }
    float back = clamp(gap / max(gap - previousGap, 0.0001), 0.0, 1.0);
    return vec3(current - stepUv * back, depth - stepDepth * back);
}

float TerrainSunVisibility(vec3 hit, vec3 lightTs, float relief, vec4 baseW, vec4 effects) {
    if (!uPomSelfShadow || lightTs.z <= 0.0) {
        return 1.0;
    }
    vec2 lightSlope = lightTs.xy * (relief / max(lightTs.z, 0.20));
    float blocker = 0.0;
    for (int i = 1; i <= 5; ++i) {
        float rise = hit.z * float(i) / 6.0;
        float fieldDepth = 1.0 - SampleTerrainPomHeight(hit.xy + lightSlope * rise, baseW, effects);
        float occlusion = smoothstep(0.025, 0.16, hit.z - rise - fieldDepth);
        blocker = max(blocker, occlusion * (1.0 - 0.08 * float(i)));
    }
    return 1.0 - 0.88 * blocker;
}

vec3 TerrainReliefNormal(vec2 uv, float relief, vec4 baseW, vec4 effects) {
    const float eps = 0.009;
    float left = SampleTerrainPomHeight(uv - vec2(eps, 0.0), baseW, effects);
    float right = SampleTerrainPomHeight(uv + vec2(eps, 0.0), baseW, effects);
    float down = SampleTerrainPomHeight(uv - vec2(0.0, eps), baseW, effects);
    float up = SampleTerrainPomHeight(uv + vec2(0.0, eps), baseW, effects);
    return vec3(clamp(vec2(left - right, down - up) * (relief / (2.0 * eps)), -1.1, 1.1), 0.0);
}

vec4 ResonancePattern(vec4 resonance, vec2 grid) {
    vec2 edge = abs(fract(grid) - 0.5);
    float time = resonance.z;
    float waves = sin(dot(grid, vec2(21.0, -17.0)) + sin(grid.y * 21.0 + time) * 2.4);
    float threads = smoothstep(0.45, 0.96, waves * cos(dot(grid, vec2(15.0, 20.0)) - 0.7 * time));
    float rim = smoothstep(0.30, 0.46, max(edge.x, edge.y));
    float pulse = (0.68 + 0.18 * sin(time * 3.0 + dot(grid, vec2(3.0, 4.0)))) *
                  (0.65 + 0.35 * resonance.w);
    float glow = mix(pulse, 0.13, resonance.y);
    vec3 color = mix(vec3(0.10, 0.053, 0.24), vec3(0.26, 0.33, 0.71), threads * glow);
    color += vec3(0.18, 0.41, 0.77) * rim * glow;
    float opacity = smoothstep(0.0, 1.0, resonance.x);
    return vec4(color, opacity * (0.76 + 0.17 * rim));
}

vec3 WetnessHeatmap(float w) {
    vec3 c0 = vec3(0.04, 0.05, 0.07); // Dry
    vec3 c1 = vec3(0.06, 0.36, 0.56); // Damp
    vec3 c2 = vec3(0.14, 0.80, 0.92); // Wet
    vec3 c3 = vec3(0.75, 0.98, 1.00); // Saturated
    if (w < 0.35) return mix(c0, c1, w / 0.35);
    if (w < 0.75) return mix(c1, c2, (w - 0.35) / 0.40);
    return mix(c2, c3, (w - 0.75) / 0.25);
}

float RainHash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

vec2 RainHash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float RainValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = RainHash21(i);
    float b = RainHash21(i + vec2(1.0, 0.0));
    float c = RainHash21(i + vec2(0.0, 1.0));
    float d = RainHash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float RainPuddleMask(vec2 worldXZ, float surfaceHeight, float rainWetness) {
    float macro = RainValueNoise(worldXZ * 0.52 + vec2(1.7, -2.3));
    float mid = RainValueNoise(worldXZ * 1.32 + vec2(-4.1, 3.6));
    float fine = RainValueNoise(worldXZ * 2.85 + vec2(7.2, -1.4));
    float field = macro * 0.58 + mid * 0.30 + fine * 0.12 - (surfaceHeight - 0.5) * 0.24;
    float coverage = clamp(rainWetness * 1.32, 0.0, 1.0);
    return smoothstep(0.41, 0.59, field) * coverage;
}

vec2 RainRippleLayer(vec2 worldXZ, float scale, float speed, float timeOffset, float animTime) {
    vec2 uv = worldXZ * scale;
    vec2 cell = floor(uv);
    vec2 local = fract(uv);
    vec2 grad = vec2(0.0);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            vec2 nb = cell + vec2(float(dx), float(dy));
            vec2 rnd = RainHash22(nb + vec2(timeOffset * 13.7, timeOffset * 7.3));
            vec2 center = vec2(float(dx), float(dy)) + (0.20 + 0.60 * rnd);
            vec2 delta = local - center;
            float dist = length(delta);
            if (dist > 0.58 || dist < 1e-4) continue;
            float age = fract(animTime * speed + rnd.x * 3.7 + rnd.y * 5.3 + timeOffset);
            float radius = age * 0.46;
            float ringDist = dist - radius;
            float env = exp(-ringDist * ringDist * 190.0) * (1.0 - age) * smoothstep(0.0, 0.08, age);
            float wave = cos(ringDist * 42.0) * env;
            grad += (delta / dist) * wave;
        }
    }
    return grad;
}

vec2 RainRippleNormalOffset(vec2 worldXZ, float animTime) {
    vec2 r0 = RainRippleLayer(worldXZ, 2.15, 0.92, 0.0, animTime);
    vec2 r1 = RainRippleLayer(worldXZ + vec2(3.7, -2.1), 3.45, 1.18, 0.47, animTime);
    return r0 * 0.62 + r1 * 0.38;
}

vec3 NoDeployFinish(vec3 albedo, float surface, vec2 cellUv, bool top, float footprint) {
    bool high = surface > 1.5;
    vec3 stone = high ? vec3(0.085, 0.105, 0.135) : vec3(0.065, 0.072, 0.078);
    albedo = mix(stone, albedo, 0.20);
    if (!top) return albedo;

    vec2 edge = abs(cellUv - 0.5);
    float inset = 0.5 - max(edge.x, edge.y);
    float aa = max(footprint, 0.001);
    float frame = smoothstep(0.055 - aa, 0.055 + aa, inset) *
                  (1.0 - smoothstep(0.12 - aa, 0.12 + aa, inset));
    float stripePhase = (cellUv.x + cellUv.y) * 7.0;
    float stripeAa = clamp(footprint * 7.0, 0.01, 0.25);
    float stripe = smoothstep(-stripeAa, stripeAa, sin(stripePhase * 6.2831853));
    vec3 paint = high ? vec3(0.34, 0.21, 0.09) : vec3(0.16, 0.17, 0.18);
    return mix(albedo, paint, frame * mix(0.24, 0.85, stripe));
}

void main() {
    vec2 grid = (vWorldPosition.xz - uGrid.xy) * uGrid.z;
    vec3 lightDirection = uLightDirection;
    vec3 geometricNormal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 dxWorld = dFdx(vWorldPosition);
    vec3 dyWorld = dFdy(vWorldPosition);
    bool top = geometricNormal.y > 0.5;
    // Inset wall samples to the cell whose side is visible.
    vec2 sampleGrid = top ? grid : grid - geometricNormal.xz * 0.08;
    float footprint = length(fwidth(grid));
    ivec2 terrainCell = clamp(ivec2(floor(sampleGrid)), ivec2(0), textureSize(uTerrain, 0) - 1);
    float noDeploySurface = texelFetch(uTerrain, terrainCell, 0).b;

    if (uPbr && uLit != 0) {
        ivec2 effectCell = clamp(ivec2(floor(sampleGrid)), ivec2(0), textureSize(uGroundEffects, 0) - 1);
        vec4 effects = top ? texelFetch(uGroundEffects, effectCell, 0) : vec4(0.0);
        vec4 baseW = top ? ComputeTerrainBaseWeights(sampleGrid, effects)
                         : texelFetch(uTerrainWeights, effectCell, 0);

        vec2 texUv = (top ? grid : vec2(vWorldPosition.x + vWorldPosition.z, vWorldPosition.y)) * kMaterialUvScale;
        vec3 reliefNormal = vec3(0.0);
        float reliefFade = 0.0;
        float sunVisibility = 1.0;

        if (top && uPomEnabled && uPomDepth > 0.0) {
            vec3 toEye = uEye - vWorldPosition;
            float distanceToEye = length(toEye);
            vec3 viewTs = SafeUnit(toEye.xzy, vec3(0.0, 0.0, 1.0));
            reliefFade = (1.0 - smoothstep(10.0, 22.0, distanceToEye)) * smoothstep(0.06, 0.28, viewTs.z);
            float relief = uPomDepth * reliefFade * (uTerrainPbrEnabled ? 0.48 : 1.0);
            if (relief > 0.0005) {
                vec3 hit = TraceTerrainPom(grid, viewTs, relief, baseW, effects);
                grid = hit.xy;
                texUv = hit.xy * kMaterialUvScale;
                reliefNormal = TerrainReliefNormal(grid, relief, baseW, effects).xzy;
                sunVisibility = mix(1.0, TerrainSunVisibility(hit, uLightDirection.xzy, relief, baseW, effects), reliefFade);
            }
        }

        PbrSample m;
        m.emission = vec3(0.0);
        float blendedHeight = 0.5;

        if (uTerrainPbrEnabled) {
            // Sample 4-layer 256x256 GL_TEXTURE_2D_ARRAY (skipping negligible layers).
            vec4 nh0 = baseW.x > 0.005 ? texture(uTerrainNormalArray, vec3(texUv, 0.0)) : vec4(0.5, 0.5, 1.0, 0.0);
            vec4 nh1 = baseW.y > 0.005 ? texture(uTerrainNormalArray, vec3(texUv, 1.0)) : vec4(0.5, 0.5, 1.0, 0.0);
            vec4 nh2 = baseW.z > 0.005 ? texture(uTerrainNormalArray, vec3(texUv, 2.0)) : vec4(0.5, 0.5, 1.0, 0.0);
            vec4 nh3 = baseW.w > 0.005 ? texture(uTerrainNormalArray, vec3(texUv, 3.0)) : vec4(0.5, 0.5, 1.0, 0.0);

            vec4 heights = vec4(nh0.a, nh1.a, nh2.a, nh3.a);
            vec4 b = HeightLerpWeights(heights, baseW, uHeightBlendDepth);
            blendedHeight = dot(heights, b);

            vec3 bc = vec3(0.0);
            vec3 mr = vec3(0.0);
            vec3 tsNorm = vec3(0.0);
            if (b.x > 0.001) {
                bc += texture(uTerrainBaseColorArray, vec3(texUv, 0.0)).rgb * b.x;
                mr += texture(uTerrainMrArray, vec3(texUv, 0.0)).rgb * b.x;
                tsNorm += (nh0.xyz * 2.0 - 1.0) * b.x;
            }
            if (b.y > 0.001) {
                bc += texture(uTerrainBaseColorArray, vec3(texUv, 1.0)).rgb * b.y;
                mr += texture(uTerrainMrArray, vec3(texUv, 1.0)).rgb * b.y;
                tsNorm += (nh1.xyz * 2.0 - 1.0) * b.y;
            }
            if (b.z > 0.001) {
                bc += texture(uTerrainBaseColorArray, vec3(texUv, 2.0)).rgb * b.z;
                mr += texture(uTerrainMrArray, vec3(texUv, 2.0)).rgb * b.z;
                tsNorm += (nh2.xyz * 2.0 - 1.0) * b.z;
            }
            if (b.w > 0.001) {
                bc += texture(uTerrainBaseColorArray, vec3(texUv, 3.0)).rgb * b.w;
                mr += texture(uTerrainMrArray, vec3(texUv, 3.0)).rgb * b.w;
                tsNorm += (nh3.xyz * 2.0 - 1.0) * b.w;
            }

            // Endpoint and effect colors retain their original hue. Plain ground uses the warmer material palette.
            float preserve = clamp(uMarkerPreserve, 0.0, 1.0);
            bool marked = effects.w > 0.0 || vColor.g > 0.49 || vColor.r > 0.70;
            float tileValue = dot(vColor, vec3(0.2126, 0.7152, 0.0722));
            vec3 tint = marked ? vColor * 1.65 : mix(vec3(tileValue * 2.5), vColor * 2.5, 0.16);
            vec3 tinted = bc * tint;
            vec3 finalAlbedo = mix(bc, tinted, preserve);
            finalAlbedo *= TerrainColorDrift(sampleGrid);
            m.base = vec4(finalAlbedo * uTint.rgb, 1.0);
            m.ao = clamp(mr.r, 0.25, 1.0);
            m.roughness = clamp(mr.g, 0.045, 1.0);
            m.metallic = clamp(mr.b, 0.0, 1.0);

            // Build world-space tangent frame for top or vertical cliff faces.
            vec3 tangent = top ? vec3(1.0, 0.0, 0.0)
                               : SafeUnit(vTangent.xyz - geometricNormal * dot(geometricNormal, vTangent.xyz),
                                          vec3(1.0, 0.0, 0.0));
            vec3 bitangent = top ? vec3(0.0, 0.0, 1.0)
                                 : (cross(geometricNormal, tangent) * (vTangent.w < 0.0 ? -1.0 : 1.0));
            tsNorm.xy *= uNormalStrength;
            m.normal = SafeUnit(mat3(tangent, bitangent, geometricNormal) * SafeUnit(tsNorm, vec3(0.0, 0.0, 1.0)),
                                geometricNormal);
        } else {
            // Legacy PBR fallback (before Step 13A) for live F1 side-by-side comparison.
            m.base = vec4(vColor * uTint.rgb, 1.0);
            m.ao = 1.0;
            m.roughness = 0.78;
            m.metallic = 0.0;
            m.normal = geometricNormal;
        }

        m.normal = SafeUnit(m.normal + reliefNormal, m.normal);

        if (noDeploySurface > 0.5) {
            m.base.rgb = NoDeployFinish(m.base.rgb, noDeploySurface, fract(sampleGrid), top, footprint);
            m.roughness = max(m.roughness, 0.78);
        }

        // Frost environment ice coat on upward-facing terrain.
        if (uFrostSurface != 0) {
            float ice = smoothstep(0.1, 0.95, geometricNormal.y) * 0.52;
            m.base.rgb = mix(m.base.rgb, vec3(0.46, 0.65, 0.81), ice);
            m.roughness = mix(m.roughness, 0.27, ice);
        }

        // A shallow board edge keeps the grid readable underneath the gameplay markers.
        if (top) {
            vec2 cellUv = fract(grid);
            float edgeDist = min(min(cellUv.x, 1.0 - cellUv.x), min(cellUv.y, 1.0 - cellUv.y));
            float seam = 1.0 - (uTerrainPbrEnabled ? smoothstep(0.002, 0.014, edgeDist)
                                                   : smoothstep(0.010, 0.024, edgeDist));
            float edgeShade = uTerrainPbrEnabled ? mix(0.075, 0.025, baseW.y) : 0.24;
            float grooveShade = 1.0 - edgeShade * seam;
            if (reliefFade > 0.0) {
                float recessed = 1.0 - smoothstep(0.24, 0.80, SampleTerrainPomHeight(grid, baseW, effects));
                grooveShade *= 1.0 - (uTerrainPbrEnabled ? 0.035 : 0.20) * recessed * reliefFade;
            }
            m.base.rgb *= grooveShade;
            m.roughness = mix(m.roughness, min(1.0, m.roughness + 0.08), seam);

            if (uPortalResonance && effects.x > 0.0) {
                vec4 pattern = ResonancePattern(vec4(effects.xy, uAnimationTime, effects.z), grid);
                m.base.rgb *= 1.0 - 0.50 * pattern.a;
                m.emission += 0.36 * pattern.a * pattern.rgb;
            }
            if (effects.w > 0.0) {
                float veins = smoothstep(0.76, 0.98, sin(grid.x * 39.0 + sin(grid.y * 21.0) * 1.7) *
                                                     cos(grid.y * 33.0 - grid.x * 12.0));
                m.emission += vec3(2.0, 0.24, 0.055) * veins * effects.w;
            }
        }

        // Step 13A: SWE-coupled dynamic wetness (porous darkening + water-film specular smoothness for SSR/IBL).
        vec2 waterUv = (vWorldPosition.xz - uWaterGridMin) / max(uWaterGridSize, vec2(1e-4));
        // Keep the entire linear footprint on this tile. Rain is independent of SWE.
        vec2 halfTexel = 0.5 / vec2(textureSize(uWetnessMap, 0));
        vec2 cells = vec2(textureSize(uTerrain, 0));
        waterUv = clamp(waterUv, vec2(effectCell) / cells + halfTexel,
                        (vec2(effectCell) + 1.0) / cells - halfTexel);
        float rawWet = (uDynamicWetness || uViewWetness) ? clamp(texture(uWetnessMap, waterUv).r, 0.0, 1.0) : 0.0;
        float rainPuddle = 0.0;
        if (top && uRainWetness > 0.01) {
            rainPuddle = RainPuddleMask(vWorldPosition.xz, blendedHeight, uRainWetness);
            float rainBaseWet = mix(uRainWetness * 0.48, 1.0, rainPuddle);
            rawWet = max(rawWet, rainBaseWet);
        }
        if (!top) {
            // Keep lower cliff bases wet during/after tide, fading smoothly toward dry high-ground tops.
            rawWet *= 1.0 - smoothstep(0.14, 0.55, vWorldPosition.y);
            if (uRainWetness > 0.01) {
                rawWet = max(rawWet, uRainWetness * 0.32);
            }
        }
        // Recessed grooves/pores hold moisture slightly longer while raised ridges dry first.
        float localWet = clamp(rawWet * 1.16 - blendedHeight * 0.20 * (1.0 - rawWet), 0.0, 1.0);
        if (uDynamicWetness && localWet > 0.001) {
            if (top && uRainWetness > 0.01) {
                // Distinct material contrast: tactile damp rough concrete (>= SSR cutoff) vs glossy mirror puddles.
                float darken = mix(uWetDarken * 0.85, min(0.70, uWetDarken * 1.38), rainPuddle);
                m.base.rgb *= mix(1.0, 1.0 - darken, localWet * (1.0 - m.metallic));
                float dampRough = clamp(mix(m.roughness, 0.62, clamp(uRainWetness * 0.70, 0.0, 1.0)), 0.56, 0.82);
                float puddleRough = min(uWetMinRoughness, 0.060);
                float sweFilm = smoothstep(0.12, 0.85, clamp(texture(uWetnessMap, waterUv).r, 0.0, 1.0));
                float rainRough = mix(dampRough, puddleRough, rainPuddle);
                m.roughness = min(rainRough, mix(m.roughness, uWetMinRoughness, sweFilm));
                float flatten = max(mix(0.18, 0.96, rainPuddle), 0.58 * sweFilm);
                m.normal = SafeUnit(mix(m.normal, geometricNormal, flatten), geometricNormal);
                if (rainPuddle > 0.06) {
                    vec2 ripple = RainRippleNormalOffset(vWorldPosition.xz, uAnimationTime);
                    m.normal = SafeUnit(m.normal + vec3(ripple.x, 0.0, ripple.y) * (0.055 * rainPuddle),
                                        geometricNormal);
                }
            } else {
                m.base.rgb *= mix(1.0, 1.0 - uWetDarken, localWet * (1.0 - m.metallic));
                float wetFilm = smoothstep(0.12, 0.85, localWet);
                m.roughness = mix(m.roughness, uWetMinRoughness, wetFilm);
                m.normal = SafeUnit(mix(m.normal, geometricNormal, 0.58 * wetFilm), geometricNormal);
            }
        }

        if (uViewWetness && uWriteGBuffer) {
            FragColor = vec4(0.0, 0.0, 0.0, 1.0);
            OutNormalRoughness = vec4(geometricNormal, 1.0);
            OutEmissiveMetallic = vec4(WetnessHeatmap(localWet), 0.0);
            OutVelocity = vec4(0.0);
            return;
        }

        if (uWriteGBuffer) {
            FragColor = vec4(m.base.rgb, m.ao);
            OutNormalRoughness = vec4(m.normal * mix(0.5, 1.0, sunVisibility), m.roughness);
            OutEmissiveMetallic = vec4(m.emission, m.metallic);
            vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
            vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
            // Previous clip W is the previous view-space distance, including object/skinning motion.
            OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
        } else {
            // Portal camera renders into its own color target.
            FragColor = vec4(ShadeSurface(m, vWorldPosition, dxWorld, dyWorld, 1.0, sunVisibility), uTint.a);
        }
        return;
    }

    // Legacy non-PBR path (unchanged visual baseline).
    float diffuse = max(dot(geometricNormal, lightDirection), 0.0);
    float viewDepth = uUseCascades ? abs((uView * vec4(vWorldPosition, 1.0)).z) : 0.0;
    int layer = uUseCascades ? CascadeForDepth(viewDepth) : 0;
    float visibility = uLit != 0 ? DirectVisibility(vWorldPosition, dxWorld, dyWorld, diffuse, layer, viewDepth) : 1.0;
    float light = uLit != 0 ? 0.48 + 0.52 * diffuse * visibility : 1.0;
    vec3 albedo = vColor * uTint.rgb;
    if (noDeploySurface > 0.5) {
        albedo = NoDeployFinish(albedo, noDeploySurface, fract(sampleGrid), top, footprint);
    }
    vec3 color = albedo * light;
    if (uFrostSurface != 0) {
        float veins = sin(dot(vWorldPosition.xz, vec2(11.0, 23.0))) *
                      sin(dot(vWorldPosition.xz, vec2(-19.0, 15.0)));
        float frost = clamp(0.30 + 0.38 * geometricNormal.y + 0.13 * veins, 0.1, 0.78);
        vec3 halfway = normalize(lightDirection + normalize(uEye - vWorldPosition));
        float specular = pow(max(dot(geometricNormal, halfway), 0.0), 24.0);
        color = mix(color, vec3(0.55, 0.74, 0.86) * light, frost) +
                vec3(0.30, 0.42, 0.49) * specular * visibility;
    }
    if (uLit != 0 && uStormAtmosphere != 0) {
        vec3 haze = vec3(0.17, 0.088, 0.20);
        color = mix(color * vec3(0.84, 0.57, 0.79), haze, 0.3);
    }
    if (uLit != 0 && uDarkness != 0) {
        ivec2 cell = ivec2(floor((vWorldPosition.xz - uGrid.xy) * uGrid.z));
        cell = clamp(cell, ivec2(0), textureSize(uTerrain, 0) - 1);
        float vision = texelFetch(uTerrain, cell, 0).g;
        vec3 night = vec3(0.11, 0.15, 0.24);
        vec3 lamp = vec3(1.04, 1.03, 0.87);
        color *= mix(night, lamp, vision);
    }
    if (uLit != 0 && uVisualizeCascades) {
        color = CascadeTint(layer, viewDepth, color);
    }
    FragColor = vec4(color, uTint.a);
}
