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
uniform vec4 uBaseColorFactor = vec4(1.0);
uniform vec4 uMaterialFactors; // Metallic, roughness, normal scale, AO strength.
uniform vec3 uEmissiveFactor;
uniform bool uHasEmissiveTexture;
uniform float uAlphaCutoff;
uniform float uNormalStrength;

uniform bool uWriteGBuffer;
uniform bool uGround;
uniform bool uGlowObject;
uniform float uAnimationTime;
uniform float uSssParam; // 0: non-SSS, >0: Profile 0 (Giant Jelly) * mask, <0: Profile 1 (Monster Skin) * -mask.
layout(binding = 1) uniform sampler2D uGroundEffects;

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

PbrSample SampleMaterial(vec3 geometricNormal, vec2 uvOffset) {
    PbrSample material;
    material.base = texture(uBaseColor, vBaseMrUv.xy + uvOffset) * uBaseColorFactor * vec4(vColor, vAlpha);
    material.base.rgb *= uTint.rgb;
    vec2 channels = texture(uMetallicRoughness, vBaseMrUv.zw + uvOffset).gb;
    material.roughness = clamp(channels.x * uMaterialFactors.y, 0.045, 1.0);
    material.metallic = clamp(channels.y * uMaterialFactors.x, 0.0, 1.0);
    material.ao = mix(1.0, texture(uOcclusion, vNormalAoUv.zw + uvOffset).r, uMaterialFactors.w);
    material.emission = uEmissiveFactor;
    if (uHasEmissiveTexture) {
        material.emission *= texture(uEmissive, vEmissiveUv + uvOffset).rgb;
    }
    material.emission *= uTint.rgb;
    material.normal = geometricNormal;
    float normalScale = uMaterialFactors.z * uNormalStrength;
    if (normalScale != 0.0) {
        vec3 tangent = vTangent.xyz - geometricNormal * dot(geometricNormal, vTangent.xyz);
        vec3 axis = abs(geometricNormal.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
        tangent = SafeUnit(tangent, normalize(cross(axis, geometricNormal)));
        vec3 bitangent = cross(geometricNormal, tangent) * (vTangent.w < 0.0 ? -1.0 : 1.0);
        vec3 tangentNormal = texture(uNormal, vNormalAoUv.xy + uvOffset).xyz * 2.0 - 1.0;
        tangentNormal.xy *= normalScale;
        material.normal = SafeUnit(mat3(tangent, bitangent, geometricNormal) * tangentNormal, geometricNormal);
    }
    if (uFrostSurface != 0) {
        float ice = smoothstep(0.1, 0.95, geometricNormal.y) * 0.52;
        material.base.rgb = mix(material.base.rgb, vec3(0.46, 0.65, 0.81), ice);
        material.roughness = mix(material.roughness, 0.27, ice);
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

void ApplySurfaceEffects(inout PbrSample m, bool tileTop, vec2 grid, vec4 effects, float reliefFade) {
    if (tileTop) {
        // Subtle flat-painted tile gridlines (pure visual shading, zero geometric gaps).
        vec2 cellUv = fract(grid);
        float edgeDist = min(min(cellUv.x, 1.0 - cellUv.x), min(cellUv.y, 1.0 - cellUv.y));
        float seam = 1.0 - smoothstep(0.012, 0.026, edgeDist);
        float grooveShade = 1.0 - 0.28 * seam;
        if (reliefFade > 0.0) {
            float recessed = 1.0 - smoothstep(0.26, 0.82, TileHeight(grid, effects));
            grooveShade *= 1.0 - 0.22 * recessed * reliefFade;
        }
        m.base.rgb *= grooveShade;
        m.roughness = mix(m.roughness, min(1.0, m.roughness + 0.10), seam);

        if (effects.x > 0.0) {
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
    if (uResonance.x > 0.0) {
        FragColor = ResonancePattern(uResonance, grid);
        return;
    }
    vec3 lightDirection = uLightDirection;
    vec3 normal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 dxWorld = dFdx(vWorldPosition);
    vec3 dyWorld = dFdy(vWorldPosition);
    if (uPbr && uLit != 0) {
        bool top = uGround && normal.y > 0.5;
        vec4 effects = vec4(0.0);
        if (top) {
            // Determine the special tile from real geometry, before shifting the material UV.
            ivec2 cell = clamp(ivec2(floor(grid)), ivec2(0), textureSize(uGroundEffects, 0) - 1);
            effects = texelFetch(uGroundEffects, cell, 0);
        }
        vec2 offset = vec2(0.0);
        vec3 reliefNormal = vec3(0.0);
        float reliefFade = 0.0;
        float sunVisibility = 1.0;
        if (top && uPomEnabled && uPomDepth > 0.0) {
            vec3 toEye = uEye - vWorldPosition;
            float distanceToEye = length(toEye);
            vec3 viewTs = SafeUnit(toEye.xzy, vec3(0.0, 0.0, 1.0));
            reliefFade = (1.0 - smoothstep(10.0, 22.0, distanceToEye)) * smoothstep(0.06, 0.28, viewTs.z);
            float relief = uPomDepth * reliefFade;
            if (relief > 0.0005) {
                vec3 hit = TraceTilePom(grid, viewTs, relief, effects);
                offset = hit.xy - grid;
                grid = hit.xy;
                reliefNormal = TileReliefNormal(grid, relief, effects).xzy;
                sunVisibility = mix(1.0, TileSunVisibility(hit, uLightDirection.xzy, relief, effects), reliefFade);
            }
        }
        PbrSample m = SampleMaterial(normal, offset);
        if (m.base.a < uAlphaCutoff) {
            discard;
        }
        m.normal = SafeUnit(m.normal + reliefNormal, m.normal);
        ApplySurfaceEffects(m, top, grid, effects, reliefFade);
        if (uWriteGBuffer) {
            FragColor = vec4(m.base.rgb, m.ao);
            // The normal length carries sun visibility without growing the three-target G-Buffer.
            OutNormalRoughness = vec4(m.normal * mix(0.5, 1.0, sunVisibility), m.roughness);
            OutEmissiveMetallic = vec4(m.emission, m.metallic);
            vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
            vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
            // Previous clip W is the previous view-space distance, including object/skinning motion.
            // RT3.a packs signed SSS profile & mask without touching RT3.b (Step 16A TAA disocclusion depth).
            OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), uSssParam);
        } else {
            FragColor = vec4(ShadeSurface(m, vWorldPosition, dxWorld, dyWorld, 1.0, sunVisibility), uTint.a);
        }
        return;
    }

    float diffuse = max(dot(normal, lightDirection), 0.0);
    float viewDepth = uUseCascades ? abs((uView * vec4(vWorldPosition, 1.0)).z) : 0.0;
    int layer = uUseCascades ? CascadeForDepth(viewDepth) : 0;
    float visibility = uLit != 0 ? DirectVisibility(vWorldPosition, dxWorld, dyWorld, diffuse, layer, viewDepth) : 1.0;
    float light = uLit != 0 ? 0.48 + 0.52 * diffuse * visibility : 1.0;
    vec3 color = vColor * uBaseColorFactor.rgb * uTint.rgb * light;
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
    FragColor = vec4(color, alpha);
}
