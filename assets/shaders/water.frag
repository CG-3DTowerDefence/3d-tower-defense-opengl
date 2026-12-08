#version 450 core

#include "pbr.glsl"
#include "ssr.glsl"
#include "cloud_shadow.glsl"
#include "ltc.glsl"

in vec3 vWorldPosition;
in vec3 vNormal;
in vec2 vGridUv;

layout(binding = 0) uniform sampler2D uTerrain;
layout(binding = 4) uniform samplerCube uIrradiance;
layout(binding = 5) uniform samplerCube uPrefiltered;
layout(binding = 7) uniform sampler2D uTerrainHeight;
layout(binding = 8) uniform sampler2D uWaterState;

uniform vec3 uGrid;
uniform vec3 uEye;
uniform mat4 uView;
uniform mat4 uViewProj;
uniform mat4 uInvViewProj;
uniform vec3 uLightDirection;
uniform vec3 uSunRadiance;
uniform vec3 uEnvironmentRadiance;
uniform float uTime;
uniform float uWaterHeight;
uniform float uWaveScale;
uniform float uWaveSpeed;
uniform float uFoamWidth;
uniform float uFoamBrightness;
uniform float uCascadeFoamBoost;
uniform float uDepthAbsorption;
uniform float uReflectionStrength;
uniform vec3 uShallowColor;
uniform vec3 uDeepColor;
uniform int uDepthMode;
uniform int uViewDepth;
uniform int uFluidDebugView;
uniform int uUseIbl;
uniform int uWaterSsr;
uniform float uSsrIntensity;
uniform float uSsrMaxRoughness;
uniform int uSsrViewOnly;
uniform int uSsrViewConfidence;
uniform int uHasSceneColor;
uniform float uRefractionStrength;
uniform float uCausticsIntensity;

layout(location = 0) out vec4 FragColor;
layout(location = 2) out float Reactive;

float Hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = Hash21(i);
    float b = Hash21(i + vec2(1.0, 0.0));
    float c = Hash21(i + vec2(0.0, 1.0));
    float d = Hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

// Smooth multi-directional analytical sine wave gradient (zero harsh ValueNoise creases).
vec2 SmoothWaveGrad(vec2 p, float t, float s, float spd) {
    vec2 g = vec2(0.0);
    // 4 gentle, non-collinear wave trains with analytical derivatives
    vec2 k1 = vec2(2.3, 1.1) * s;
    float a1 = dot(p, k1) - t * (1.85 * spd);
    g += k1 * cos(a1) * 0.016;

    vec2 k2 = vec2(-1.6, 2.7) * s;
    float a2 = dot(p, k2) - t * (1.55 * spd) + 1.3;
    g += k2 * cos(a2) * 0.012;

    vec2 k3 = vec2(3.8, -2.9) * s;
    float a3 = dot(p, k3) - t * (2.30 * spd) + 2.7;
    g += k3 * cos(a3) * 0.0065;

    vec2 k4 = vec2(-4.4, -3.5) * s;
    float a4 = dot(p, k4) - t * (2.75 * spd) + 4.1;
    g += k4 * cos(a4) * 0.0040;
    return g;
}

// Valve Two-Phase Periodic Flow Advection: strictly bounded UV offset for all t -> infinity.
vec3 DualLayerRippleNormal(vec2 worldXZ, vec2 flowVel, float t, float scale, float speed, vec3 baseNormal) {
    float s = max(scale, 0.1);
    float flowRate = 0.25;
    float p0 = fract(t * flowRate);
    float p1 = fract(t * flowRate + 0.5);
    float w = abs(2.0 * p0 - 1.0);
    vec2 clampedFlow = clamp(flowVel, vec2(-2.5), vec2(2.5)) * 0.35;

    vec2 g0 = SmoothWaveGrad(worldXZ - clampedFlow * p0, t, s, speed);
    vec2 g1 = SmoothWaveGrad(worldXZ - clampedFlow * p1, t, s, speed);
    vec2 totalGrad = mix(g0, g1, w);

    vec3 ripple = normalize(vec3(-totalGrad.x, 1.0, -totalGrad.y));
    return normalize(vec3(baseNormal.x + ripple.x * 0.55, baseNormal.y, baseNormal.z + ripple.z * 0.55));
}

// Soft, broad underwater caustics using Valve Two-Phase Periodic Flow Advection.
float SoftCausticsLayer(vec2 p, float t) {
    float w1 = sin(p.x * 2.4 + sin(p.y * 1.9 + t * 0.85) * 0.8 + t * 0.70);
    float w2 = sin(p.y * 2.7 + sin(p.x * 2.1 - t * 0.75) * 0.8 - t * 0.65);
    float w3 = sin((p.x + p.y) * 1.85 - t * 0.90);
    float v = 0.5 + 0.5 * (0.42 * w1 + 0.42 * w2 + 0.16 * w3);
    return smoothstep(0.55, 0.96, v);
}

float UnderwaterCaustics(vec2 floorXZ, vec2 flowVel, float t, float scale) {
    float s = max(scale, 0.25);
    float flowRate = 0.25;
    float p0 = fract(t * flowRate);
    float p1 = fract(t * flowRate + 0.5);
    float w = abs(2.0 * p0 - 1.0);
    vec2 clampedFlow = clamp(flowVel, vec2(-2.5), vec2(2.5)) * 0.35;

    float c0 = SoftCausticsLayer((floorXZ - clampedFlow * p0) * s, t);
    float c1 = SoftCausticsLayer((floorXZ - clampedFlow * p1) * s + vec2(3.7, -2.3), t);
    return mix(c0, c1, w);
}

vec3 ReconstructWorld(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 world = uInvViewProj * clip;
    return world.xyz / max(world.w, 1e-6);
}

void main() {
    Reactive = 0.0;
    if (uDepthMode == 0) {
        ivec2 cell = ivec2(floor((vWorldPosition.xz - uGrid.xy) * uGrid.z));
        cell = clamp(cell, ivec2(0), textureSize(uTerrain, 0) - 1);
        float depth = vWorldPosition.y - texelFetch(uTerrain, cell, 0).r;
        if (depth <= 0.0) {
            discard;
        }
        vec3 normal = normalize(vNormal);
        vec3 view = normalize(uEye - vWorldPosition);
        vec3 halfWay = normalize(view + normalize(vec3(-0.5, 1.0, 0.7)));
        float highlight = pow(max(dot(normal, halfWay), 0.0), 42.0);
        float angle = 1.0 - max(dot(normal, view), 0.0);
        float depthMix = smoothstep(0.0, 0.62, depth);
        vec3 color = mix(vec3(0.27, 0.80, 0.74), vec3(0.035, 0.36, 0.57), depthMix);
        color += vec3(0.62, 0.86, 0.92) * (0.64 * highlight + 0.22 * angle * angle);
        float alpha = mix(0.23, 0.62, depthMix) * smoothstep(0.0, 0.045, depth);
        Reactive = 0.10 * smoothstep(0.0, 0.20, alpha);
        FragColor = vec4(color, alpha);
        return;
    }

    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 extent = textureSize(uSceneDepth, 0);
    vec2 uv = (vec2(pixel) + 0.5) / vec2(extent);
    float sceneDepth = texelFetch(uSceneDepth, clamp(pixel, ivec2(0), extent - 1), 0).r;

    float waterDepth = 2.5;
    float sweDepth = 2.5;
    float obstacleFade = 1.0;
    float wallContact = 1.0;
    vec2 flowVel = vec2(0.0);
    float sweFoam = 0.0;
    if (uDepthMode == 2) {
        vec4 terr = texture(uTerrainHeight, vGridUv);
        if (terr.g > 0.85 || terr.r > vWorldPosition.y + 0.02) {
            discard;
        }
        obstacleFade = 1.0;
        vec4 st = texture(uWaterState, vGridUv);
        sweDepth = max(0.0, st.r);
        waterDepth = sweDepth;
        flowVel = st.gb;
        sweFoam = clamp(st.a, 0.0, 1.0);
        if (sweDepth < 0.002) {
            discard;
        }
        if (uFluidDebugView == 1) {
            float d = clamp(waterDepth / 0.85, 0.0, 1.0);
            vec3 vis = mix(vec3(0.08, 0.25, 0.45), vec3(0.30, 0.95, 1.0), sqrt(d));
            FragColor = vec4(vis, smoothstep(0.004, 0.035, sweDepth) * obstacleFade);
            return;
        }
        if (uFluidDebugView == 2) {
            vec2 vn = clamp(flowVel * 0.45, vec2(-1.0), vec2(1.0));
            vec3 vis = vec3(0.5 + 0.5 * vn.x, 0.5 + 0.5 * vn.y, clamp(length(flowVel) * 0.5, 0.0, 1.0));
            FragColor = vec4(vis, smoothstep(0.004, 0.035, sweDepth) * obstacleFade);
            return;
        }
        if (uFluidDebugView == 3) {
            vec3 vis = mix(vec3(0.02, 0.05, 0.10), vec3(0.75, 0.82, 0.88), clamp(sweFoam * uCascadeFoamBoost, 0.0, 1.0));
            FragColor = vec4(vis, smoothstep(0.004, 0.035, sweDepth) * obstacleFade);
            return;
        }
        // Detect real high-ground wall, obstacle, or pit-rim proximity so flat road seams never get fake foam.
        vec2 texel = 2.0 / vec2(textureSize(uTerrainHeight, 0));
        vec4 tL = texture(uTerrainHeight, clamp(vGridUv - vec2(texel.x, 0.0), vec2(0.002), vec2(0.998)));
        vec4 tR = texture(uTerrainHeight, clamp(vGridUv + vec2(texel.x, 0.0), vec2(0.002), vec2(0.998)));
        vec4 tT = texture(uTerrainHeight, clamp(vGridUv - vec2(0.0, texel.y), vec2(0.002), vec2(0.998)));
        vec4 tB = texture(uTerrainHeight, clamp(vGridUv + vec2(0.0, texel.y), vec2(0.002), vec2(0.998)));
        float maxBedDiff = max(max(abs(tL.r - terr.r), abs(tR.r - terr.r)),
                               max(abs(tT.r - terr.r), abs(tB.r - terr.r)));
        float nearObstacle = max(max(tL.g, tR.g), max(tT.g, tB.g));
        float nearPitEdge = max(terr.b, max(max(tL.b, tR.b), max(tT.b, tB.b)));
        wallContact = clamp(smoothstep(0.08, 0.25, maxBedDiff) + smoothstep(0.05, 0.30, nearObstacle) +
                            nearPitEdge * 0.85, 0.0, 1.0);
        // Also incorporate scene depth so underwater obstacles (towers/enemies/pads) sharpen contact foam.
        if (sceneDepth < 0.99999) {
            vec3 floorPos = ReconstructWorld(uv, sceneDepth);
            waterDepth = min(waterDepth, max(0.0, vWorldPosition.y - floorPos.y));
        }
    } else {
        if (sceneDepth < 0.99999) {
            vec3 floorPos = ReconstructWorld(uv, sceneDepth);
            waterDepth = max(0.0, vWorldPosition.y - floorPos.y);
        }
        if (waterDepth <= 0.0005) {
            discard;
        }
    }

    if (uViewDepth != 0) {
        float normDepth = clamp(waterDepth / 1.4, 0.0, 1.0);
        vec3 vis = mix(vec3(0.88, 0.98, 1.0), vec3(0.02, 0.14, 0.36), sqrt(normDepth));
        FragColor = vec4(vis, 1.0);
        return;
    }

    vec3 baseN = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 rippleN = DualLayerRippleNormal(vWorldPosition.xz, flowVel, uTime, uWaveScale, uWaveSpeed, baseN);
    vec3 N = SafeUnit(mix(baseN, rippleN, smoothstep(0.006, 0.045, sweDepth)), vec3(0.0, 1.0, 0.0));
    vec3 V = SafeUnit(uEye - vWorldPosition, vec3(0.0, 1.0, 0.0));
    vec3 L = SafeUnit(uLightDirection, normalize(vec3(-0.5, 1.0, 0.7)));
    float nDotV = max(dot(N, V), 0.001);
    float nDotL = max(dot(N, L), 0.0);
    const float roughness = 0.068;
    vec3 areaSpecular = LtcLighting(vWorldPosition, N, V, roughness, vec3(0.02), vec3(0));
    float edgeFade = (uDepthMode == 2 ? smoothstep(0.004, 0.032, sweDepth) * obstacleFade
                                      : smoothstep(0.0, 0.018, waterDepth));
    if (uViewLtcOnly) {
        FragColor = vec4(areaSpecular, edgeFade);
        return;
    }

    // Translucent Beer-Lambert absorption tuned for half-level clear water (shallow reveals floor, deep stays rich navy).
    vec3 transmittance = exp(-waterDepth * max(uDepthAbsorption, 0.1) * vec3(1.6, 0.65, 0.35));
    vec3 waterSun = uSunRadiance * CloudSunVisibility(vWorldPosition);
    vec3 diffuseLit = waterSun * (0.20 + 0.65 * nDotL) + uEnvironmentRadiance * 0.32;
    vec3 waterBody = mix(uDeepColor, uShallowColor, transmittance) * max(diffuseLit, vec3(0.18));

    // Industry-standard zero-mean symmetric view-space ripple refraction (UE5 style):
    // zero static DC offset eliminates any L-shaped border behind foreground blocks,
    // while grazing-angle viewBoost amplifies lively wave refraction as camera tilts.
    bool useRefraction = uHasSceneColor != 0 && uSsrViewOnly == 0 && uSsrViewConfidence == 0;
    vec3 transmittedBody = waterBody;
    if (useRefraction) {
        float refrScale = clamp(uRefractionStrength, 0.0, 1.5);
        vec2 finalRefractUv = uv;
        vec3 floorPos = (sceneDepth < 0.99999) ? ReconstructWorld(uv, sceneDepth)
                                               : (vWorldPosition - vec3(0.0, waterDepth, 0.0));
        float validMask = 0.0;
        if (refrScale > 0.001) {
            vec3 normalVS = SafeUnit(mat3(uView) * N, vec3(0.0, 1.0, 0.0));
            float viewBoost = 0.40 + 1.10 * (1.0 - nDotV);
            vec2 deltaUv = normalVS.xy * (0.028 * refrScale * viewBoost * min(waterDepth, 0.55));
            vec2 targetUv = clamp(uv + deltaUv, vec2(0.002), vec2(0.998));

            // Single smooth underwater depth guard to prevent dry pillar/block bleeding.
            float refDepth = textureLod(uSceneDepth, targetUv, 0.0).r;
            if (refDepth < 0.99999 && refDepth > gl_FragCoord.z + 1e-5) {
                vec3 refFloor = ReconstructWorld(targetUv, refDepth);
                validMask = smoothstep(0.005, 0.04, vWorldPosition.y - refFloor.y);
                if (validMask > 0.001) {
                    finalRefractUv = mix(uv, targetUv, validMask);
                    floorPos = mix(floorPos, refFloor, validMask);
                }
            }
        }
        // Subtle optical chromatic dispersion scaled by validMask^2 (zero dry-edge artifacts).
        vec2 refractDelta = finalRefractUv - uv;
        float deltaLen = length(refractDelta);
        vec3 underwaterColor = textureLod(uSceneColor, finalRefractUv, 0.0).rgb;
        float dispWeight = validMask * validMask;
        if (dispWeight > 0.05 && deltaLen > 1e-5) {
            vec2 disp = (refractDelta / deltaLen) * min(0.0006 * refrScale, deltaLen * 0.25) * dispWeight;
            vec2 uvR = clamp(finalRefractUv + disp, vec2(0.002), vec2(0.998));
            vec2 uvB = clamp(finalRefractUv - disp, vec2(0.002), vec2(0.998));
            float dR = textureLod(uSceneDepth, uvR, 0.0).r;
            float dB = textureLod(uSceneDepth, uvB, 0.0).r;
            if (dR < 0.99999 && dR > gl_FragCoord.z + 1e-5 && ReconstructWorld(uvR, dR).y < vWorldPosition.y - 0.005) {
                underwaterColor.r = textureLod(uSceneColor, uvR, 0.0).r;
            }
            if (dB < 0.99999 && dB > gl_FragCoord.z + 1e-5 && ReconstructWorld(uvB, dB).y < vWorldPosition.y - 0.005) {
                underwaterColor.b = textureLod(uSceneColor, uvB, 0.0).b;
            }
        }
        // Unified clear azure/teal water tint & slight brightness moderation even in shallow water (h ~ 0.15).
        float shallowTint = 1.0 - exp(-waterDepth * 3.8);
        vec3 tintedFloor = underwaterColor * vec3(0.54, 0.78, 0.90) + uShallowColor * 0.45;
        underwaterColor = mix(underwaterColor, tintedFloor, 0.58 * shallowTint);
        if (uCausticsIntensity > 0.001) {
            float causticsMask = smoothstep(0.015, 0.085, waterDepth) * exp(-waterDepth * 1.55);
            float caustics = UnderwaterCaustics(floorPos.xz, flowVel, uTime, uWaveScale);
            vec3 causticTint = max(waterSun, vec3(0.30)) * vec3(0.52, 0.82, 0.94);
            underwaterColor += causticTint * (caustics * causticsMask * uCausticsIntensity * 0.11);
        }
        transmittedBody = underwaterColor * transmittance + waterBody * (1.0 - transmittance);
    }

    // Step 3 IBL environment specular reflection (restrained at top-down angles to avoid white glare).
    vec3 R = reflect(-V, N);
    vec3 iblReflection = vec3(0.025, 0.06, 0.10) * max(uEnvironmentRadiance, vec3(0.18));
    if (uUseIbl != 0) {
        iblReflection = textureLod(uPrefiltered, R, 0.40).rgb * uEnvironmentRadiance * 0.42;
    }

    // Step 7A Water SSR with gentle wave-perturbed normal.
    vec3 finalReflection = iblReflection;
    vec4 ssr = vec4(0.0);
    float waterRoughness = uSsrSmoothConfidence != 0 ? roughness : 0.03;
    float roughnessFade = uSsrSmoothConfidence != 0 ? SsrRoughnessFade(waterRoughness, uSsrMaxRoughness) : 1.0;
    if (uWaterSsr != 0 && roughnessFade > 0.0) {
        vec3 fragPosVS = (uView * vec4(vWorldPosition, 1.0)).xyz;
        vec3 normalVS = SafeUnit(mat3(uView) * N, vec3(0.0, 1.0, 0.0));
        ssr = TraceSsr(fragPosVS, normalVS, waterRoughness);
        ssr.a *= roughnessFade;
        finalReflection = mix(iblReflection, ssr.rgb, clamp(ssr.a * uSsrIntensity, 0.0, 1.0));
    }

    if (uSsrViewConfidence != 0) {
        FragColor = vec4(vec3(ssr.a), 1.0);
        return;
    }
    if (uSsrViewOnly != 0) {
        FragColor = vec4(ssr.rgb * clamp(ssr.a * uSsrIntensity, 0.0, 1.0), 1.0);
        return;
    }

    // Energy-conserving Schlick Fresnel (real water F0 = 0.02) via mix().
    vec3 F = FresnelSchlick(nDotV, vec3(0.02));
    float fresnel = clamp(F.r * uReflectionStrength, 0.0, 0.90);

    // Softened directional sun GGX specular highlight (roughness 0.068 avoids harsh white plastic film).
    vec3 H = SafeUnit(V + L, N);
    float nDotH = max(dot(N, H), 0.0);
    float alphaG = roughness * roughness;
    float k = (alphaG + 1.0) * (alphaG + 1.0) / 8.0;
    vec3 specF = FresnelSchlick(max(dot(H, V), 0.0), vec3(0.02));
    float D = DistributionGGX(nDotH, alphaG);
    float G = GeometrySmith(nDotV, max(nDotL, 0.001), k);
    vec3 sunSpecular = specF * (D * G / max(4.0 * nDotV * max(nDotL, 0.001), 0.001)) * nDotL * waterSun * 0.20;

    vec3 color = mix(transmittedBody, finalReflection, fresnel) + sunSpecular;

    // Crisp, lacy high-frequency foam mask using Valve Two-Phase Periodic Flow Advection.
    float foamDepthGate = smoothstep(0.022, 0.065, sweDepth);
    float narrowRim = (1.0 - smoothstep(0.0, max(uFoamWidth, 0.005), waterDepth)) * foamDepthGate * wallContact;
    float fP0 = fract(uTime * 0.25);
    float fP1 = fract(uTime * 0.25 + 0.5);
    float fW = abs(2.0 * fP0 - 1.0);
    vec2 fFlow = clamp(flowVel, vec2(-2.5), vec2(2.5)) * 0.35;
    vec2 foamUv0 = vWorldPosition.xz - fFlow * fP0;
    vec2 foamUv1 = vWorldPosition.xz - fFlow * fP1;
    float lacy0 = ValueNoise(foamUv0 * (9.5 * max(uWaveScale, 0.25)) + vec2(0.45, -0.30) * (uTime * uWaveSpeed));
    float lacy1 = ValueNoise(foamUv1 * (9.5 * max(uWaveScale, 0.25)) + vec2(0.45, -0.30) * (uTime * uWaveSpeed) + vec2(5.1, 3.7));
    float lacyNoise = mix(lacy0, lacy1, fW);
    float shorelineLace = smoothstep(0.56, 0.72, narrowRim * 0.65 + lacyNoise * narrowRim * 0.95);
    float cascadeBase = sweFoam * uCascadeFoamBoost * foamDepthGate;
    float cascadeLace = smoothstep(0.32, 0.68, cascadeBase * (0.55 + 0.85 * lacyNoise));
    float foamMask = clamp(max(shorelineLace, cascadeLace), 0.0, 0.88);
    vec3 foamTint = mix(vec3(0.62, 0.76, 0.82), clamp(uEnvironmentRadiance, vec3(0.30), vec3(0.72)), 0.28);
    // Keep linear foam strictly below Bloom threshold (<= 0.64) so it stays crisp and never blooms into mist.
    vec3 foamColor = min(foamTint * clamp(uFoamBrightness, 0.05, 0.72), vec3(0.64));
    color = mix(color, foamColor, foamMask * 0.82);

    // When screen-space refraction is active, transmittedBody already includes the underwater scene,
    // so blend cleanly at the wet/dry contour edge without double-darkening.
    float depthAlpha = 1.0 - exp(-waterDepth * (max(uDepthAbsorption, 0.1) * 1.45 + 0.65));
    float alpha = useRefraction
        ? edgeFade
        : clamp(max(mix(0.24, 0.94, depthAlpha), max(fresnel * 0.85, foamMask * 0.82)), 0.0, 0.96) * edgeFade;

    Reactive = mix(0.10, 0.45, max(smoothstep(0.06, 1.2, length(flowVel)), foamMask))
             * smoothstep(0.0, 0.20, alpha);
    FragColor = vec4(color + areaSpecular * (1.0 - foamMask), alpha);
}
