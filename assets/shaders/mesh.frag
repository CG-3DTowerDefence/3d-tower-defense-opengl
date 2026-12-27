#version 450 core

#include "pbr_surface.glsl"
#include "shadow_sampling.glsl"
#include "scene_lighting.glsl"
#define WBOIT_WEIGHT_ONLY
#include "wboit.glsl"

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
uniform float uEmission;
uniform float uHitFlash;
uniform float uLighten;
uniform vec4 uResonance; // Opacity, suppression, animation time and spread progress.
uniform int uFrostSurface;
uniform vec3 uGrid; // World origin X/Z and reciprocal tile width.
layout(binding = 0) uniform sampler2D uTerrain;
layout(binding = 7) uniform sampler2D uBaseColor;
layout(binding = 8) uniform sampler2D uMetallicRoughness;
layout(binding = 9) uniform sampler2D uNormal;
layout(binding = 10) uniform sampler2D uOcclusion;
layout(binding = 11) uniform sampler2D uEmissive;

uniform bool uPbr;
uniform bool uLegacyBaseColor;
uniform vec4 uBaseColorFactor = vec4(1.0);
uniform vec4 uMaterialFactors; // Metallic, roughness, normal scale, AO strength.
uniform vec3 uEmissiveFactor;
uniform bool uHasEmissiveTexture;
uniform float uAlphaCutoff;
uniform float uNormalStrength;
uniform float uRainWetness = 0.0;
uniform float uAnimationTime = 0.0;

uniform bool uWriteGBuffer;
uniform bool uTowerTransparency;
uniform bool uTowerOit;
uniform int uCombatFlat;
uniform vec3 uCombatEmission;
uniform vec4 uModeEmission;
uniform bool uGlowObject;
uniform float uSssParam; // 0: non-SSS, >0: Profile 0 (Giant Jelly) * mask, <0: Profile 1 (Monster Skin) * -mask.
#ifdef TD_DEATH_GHOST
uniform float uDeathDissolve;
uniform float uDeathSeed;
uniform vec3 uDeathEdgeColor;

float DeathHash(vec3 p) {
    return fract(sin(dot(p, vec3(127.1, 311.7, 74.7))) * 43758.5453);
}

float DeathNoise(vec3 p) {
    vec3 cell = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = DeathHash(cell + vec3(0, 0, 0));
    float n100 = DeathHash(cell + vec3(1, 0, 0));
    float n010 = DeathHash(cell + vec3(0, 1, 0));
    float n110 = DeathHash(cell + vec3(1, 1, 0));
    float n001 = DeathHash(cell + vec3(0, 0, 1));
    float n101 = DeathHash(cell + vec3(1, 0, 1));
    float n011 = DeathHash(cell + vec3(0, 1, 1));
    float n111 = DeathHash(cell + vec3(1, 1, 1));
    return mix(mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
               mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y), f.z);
}
#endif

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

void WriteTowerTransparency(vec3 color, float alpha) {
    if (alpha <= 0.001) discard;
    FragColor = uTowerOit ? WeightedTransparency(color, alpha) : vec4(color, alpha);
    OutNormalRoughness = vec4(alpha);
    OutEmissiveMetallic = vec4(alpha);
}

PbrSample SampleMaterial(vec3 geometricNormal) {
    PbrSample material;
    material.base = texture(uBaseColor, vBaseMrUv.xy) * uBaseColorFactor * vec4(vColor, vAlpha);
    material.base.rgb *= uTint.rgb;
    vec2 channels = texture(uMetallicRoughness, vBaseMrUv.zw).gb;
    material.roughness = clamp(channels.x * uMaterialFactors.y, 0.045, 1.0);
    material.metallic = clamp(channels.y * uMaterialFactors.x, 0.0, 1.0);
    material.ao = mix(1.0, texture(uOcclusion, vNormalAoUv.zw).r, uMaterialFactors.w);
    material.emission = uEmissiveFactor;
    if (uHasEmissiveTexture) {
        material.emission *= texture(uEmissive, vEmissiveUv).rgb;
    }
    material.emission *= uTint.rgb;
    material.normal = geometricNormal;
    float normalScale = uMaterialFactors.z * uNormalStrength;
    if (normalScale != 0.0) {
        vec3 tangent = vTangent.xyz - geometricNormal * dot(geometricNormal, vTangent.xyz);
        vec3 axis = abs(geometricNormal.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
        tangent = SafeUnit(tangent, normalize(cross(axis, geometricNormal)));
        vec3 bitangent = cross(geometricNormal, tangent) * (vTangent.w < 0.0 ? -1.0 : 1.0);
        vec3 tangentNormal = texture(uNormal, vNormalAoUv.xy).xyz * 2.0 - 1.0;
        tangentNormal.xy *= normalScale;
        material.normal = SafeUnit(mat3(tangent, bitangent, geometricNormal) * tangentNormal, geometricNormal);
    }
    if (uFrostSurface != 0) {
        float ice = smoothstep(0.1, 0.95, geometricNormal.y) * 0.52;
        material.base.rgb = mix(material.base.rgb, vec3(0.46, 0.65, 0.81), ice);
        material.roughness = mix(material.roughness, 0.27, ice);
    }
    if (uRainWetness > 0.01 && dot(material.emission, material.emission) < 0.02) {
        // Keep already-glossy non-metallic water surfaces (e.g. outer sea expanse) untouched by land wetting.
        float wetSurfaceMask = mix(smoothstep(0.20, 0.34, material.roughness), 1.0, smoothstep(0.15, 0.35, material.metallic));
        float wet = clamp(uRainWetness, 0.0, 1.0) * wetSurfaceMask;
        float rainDropMask = smoothstep(0.55, 0.68, wet);
        float upward = smoothstep(0.55, 0.92, geometricNormal.y);
        if (upward > 0.01 && wet > 0.01) {
            vec2 p0 = vWorldPosition.xz * 0.46 + vec2(2.3, -1.7);
            vec2 i0 = floor(p0);
            vec2 f0 = fract(p0);
            vec2 u0 = f0 * f0 * (3.0 - 2.0 * f0);
            float h00 = fract(sin(dot(i0, vec2(127.1, 311.7))) * 43758.5453);
            float h10 = fract(sin(dot(i0 + vec2(1.0, 0.0), vec2(127.1, 311.7))) * 43758.5453);
            float h01 = fract(sin(dot(i0 + vec2(0.0, 1.0), vec2(127.1, 311.7))) * 43758.5453);
            float h11 = fract(sin(dot(i0 + vec2(1.0, 1.0), vec2(127.1, 311.7))) * 43758.5453);
            float n0 = mix(mix(h00, h10, u0.x), mix(h01, h11, u0.x), u0.y);
            float puddle = smoothstep(0.42, 0.72, n0) * wet * upward;
            material.base.rgb *= mix(1.0, 0.52, (0.38 * wet * upward + 0.62 * puddle) * (1.0 - material.metallic));
            float dampR = min(material.roughness, mix(material.roughness, clamp(material.roughness, 0.52, 0.72), wet * upward));
            material.roughness = mix(dampR, 0.070, puddle);
            material.normal = SafeUnit(mix(material.normal, geometricNormal, 0.84 * puddle), geometricNormal);
            if (puddle > 0.12 && rainDropMask > 0.01) {
                vec2 cell = fract(vWorldPosition.xz * 2.5) - 0.5;
                float r = length(cell);
                float phase = uAnimationTime * 4.2 + fract(sin(dot(floor(vWorldPosition.xz * 2.5), vec2(127.1, 311.7))) * 43758.5453) * 6.28318;
                float ripple = cos((r - fract(phase * 0.16) * 0.42) * 34.0) * exp(-r * r * 14.0) * 0.032 * puddle * rainDropMask;
                material.normal = SafeUnit(material.normal + vec3(cell.x, 0.0, cell.y) * ripple, geometricNormal);
            }
        }
        float wallWet = (1.0 - upward) * wet;
        if (wallWet > 0.01) {
            material.base.rgb *= mix(1.0, 0.68, wallWet * (1.0 - material.metallic));
            material.roughness = mix(material.roughness, max(0.24, material.roughness * 0.64), wallWet * 0.75);
        }
    }
    return material;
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

void ApplySurfaceEffects(inout PbrSample m) {
    if (uGlowObject) {
        m.emission += 1.65 * m.base.rgb;
    }
    float cyan = uLighten * 0.68;
    vec3 feedback = mix(uTint.rgb * uEmission, vec3(0.22, 0.93, 1.0), cyan);
    m.base.rgb *= (1.0 - uEmission) * (1.0 - cyan) * (1.0 - uHitFlash);
    m.emission = mix(m.emission + feedback, vec3(1.0, 0.99, 0.94), uHitFlash);
}

void main() {
    vec2 grid = (vWorldPosition.xz - uGrid.xy) * uGrid.z;
#ifdef TD_DEATH_GHOST
    float deathNoise = DeathNoise(vWorldPosition * 11.0 + vec3(uDeathSeed * 0.173, uDeathSeed * 0.319, uDeathSeed * 0.237));
    if (deathNoise < uDeathDissolve) discard;
    float deathEdge = (1.0 - smoothstep(0.0, 0.085, abs(deathNoise - uDeathDissolve))) *
                      step(0.001, uDeathDissolve) * (1.0 - step(0.999, uDeathDissolve));
#endif
    if (uResonance.x > 0.0) {
        FragColor = ResonancePattern(uResonance, grid);
        return;
    }
    if (uCombatFlat != 0) {
        vec3 normal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
        if (uCombatFlat == 2) {
            // Holographic Fresnel shading for phantom steeds: deep translucent core + crisp rim
            // prevents dense overlapping steeds from washing out to solid white in WBOIT.
            vec3 viewDir = SafeUnit(uEye - vWorldPosition, vec3(0.0, 1.0, 0.0));
            float ndv = abs(dot(normal, viewDir));
            float fresnel = pow(clamp(1.0 - ndv, 0.0, 1.0), 2.1);
            float topShade = 0.24 + 0.34 * max(normal.y, 0.0);
            vec3 core = vColor * uTint.rgb * topShade;
            vec3 rim = uCombatEmission * (0.14 + 1.18 * fresnel);
            float alpha = uTint.a * mix(0.32, 0.96, fresnel);
            WriteTowerTransparency(core + rim, alpha);
            return;
        }
        vec3 color = vColor * (uTint.rgb * (0.68 + 0.32 * abs(normal.y)) + uCombatEmission);
        WriteTowerTransparency(color, uTint.a);
        return;
    }
    vec3 lightDirection = uLightDirection;
    vec3 normal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 dxWorld = dFdx(vWorldPosition);
    vec3 dyWorld = dFdy(vWorldPosition);
    if (uPbr && uLit != 0) {
        PbrSample m = SampleMaterial(normal);
        if (m.base.a < uAlphaCutoff) {
            discard;
        }
        ApplySurfaceEffects(m);
#ifdef TD_DEATH_GHOST
        m.emission += uDeathEdgeColor * (deathEdge * 2.4);
#endif
        if (uModeEmission.a > 0.0) {
            m.emission = uModeEmission.rgb * (uModeEmission.a + 0.26 * length(m.emission));
        }
        m.emission += uCombatEmission;
        if (uWriteGBuffer) {
            FragColor = vec4(m.base.rgb, m.ao);
            OutNormalRoughness = vec4(m.normal, m.roughness);
            OutEmissiveMetallic = vec4(m.emission, m.metallic);
            vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
            vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
            // Previous clip W is the previous view-space distance, including object/skinning motion.
            // RT3.a packs signed SSS profile & mask without touching RT3.b (Step 16A TAA disocclusion depth).
            OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), uSssParam);
        } else {
            // Shared by portal captures and the simple translucent ice shell.
            vec3 shaded = ShadeSurface(m, vWorldPosition, dxWorld, dyWorld, 1.0, 1.0);
            if (uTowerTransparency) WriteTowerTransparency(shaded, m.base.a * uTint.a);
            else FragColor = vec4(shaded, uTint.a);
        }
        return;
    }

    float diffuse = max(dot(normal, lightDirection), 0.0);
    float viewDepth = uUseCascades ? abs((uView * vec4(vWorldPosition, 1.0)).z) : 0.0;
    int layer = uUseCascades ? CascadeForDepth(viewDepth) : 0;
    float visibility = uLit != 0 ? DirectVisibility(vWorldPosition, dxWorld, dyWorld, diffuse, layer, viewDepth) : 1.0;
    float light = uLit != 0 ? 0.48 + 0.52 * diffuse * visibility : 1.0;
    vec3 color = vColor * uBaseColorFactor.rgb * uTint.rgb * light;
    if (uLegacyBaseColor) color *= texture(uBaseColor, vBaseMrUv.xy).rgb;
    float alpha = uTint.a;
    if (uFrostSurface != 0) {
        float veins = sin(dot(vWorldPosition.xz, vec2(11.0, 23.0))) *
                      sin(dot(vWorldPosition.xz, vec2(-19.0, 15.0)));
        float frost = clamp(0.30 + 0.38 * normal.y + 0.13 * veins, 0.1, 0.78);
        vec3 halfway = normalize(lightDirection + normalize(uEye - vWorldPosition));
        float specular = pow(max(dot(normal, halfway), 0.0), 24.0);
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
    color = mix(color, uTint.rgb, uEmission);
    color = mix(color, vec3(0.22, 0.93, 1.0), uLighten * (0.64 + 0.19 * diffuse));
    color = mix(color, vec3(1.0, 0.99, 0.94), uHitFlash);
    if (uLit != 0 && uVisualizeCascades) {
        color = CascadeTint(layer, viewDepth, color);
    }
    color += uCombatEmission + uModeEmission.rgb * uModeEmission.a;
#ifdef TD_DEATH_GHOST
    color += uDeathEdgeColor * (deathEdge * 1.8);
#endif
    if (uTowerTransparency) WriteTowerTransparency(color, alpha * uBaseColorFactor.a * vAlpha);
    else FragColor = vec4(color, alpha);
}
