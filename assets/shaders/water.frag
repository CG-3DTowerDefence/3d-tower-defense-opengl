#version 450 core
#include "water_domain.glsl"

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
uniform vec2 uGridSize;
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
uniform bool uSweWater;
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

bool Finite3(vec3 v) {
    return !any(isnan(v)) && !any(isinf(v));
}

float Unit(float v) {
    return isnan(v) || isinf(v) ? 0.0 : clamp(v, 0.0, 1.0);
}

vec3 Hdr(vec3 c) {
    // Reject the whole sample to avoid channel-dependent magenta highlights.
    return Finite3(c) ? clamp(c, vec3(0.0), vec3(65504.0)) : vec3(0.0);
}

vec3 WaterUnit(vec3 v, vec3 fallback) {
    float n = dot(v, v);
    return n > 1e-10 && !isinf(n) ? v * inversesqrt(n) : fallback;
}

// Gradient of A sin(dot(k, p) - wt). Fade before the projected phase reaches Nyquist.
vec2 Wave(vec2 p, vec2 k, float phase, float amplitude, vec2 footprint) {
    float filterWeight = 1.0 - smoothstep(0.9, 3.0, dot(abs(k), footprint));
    return k * (amplitude * filterWeight * cos(dot(p, k) - phase));
}

vec2 RippleGradient(vec2 p, vec2 footprint, vec2 velocity) {
    float s = max(uWaveScale, 0.1);
    float t = uTime * uWaveSpeed;
    vec2 swell = Wave(p, vec2(3.2, 1.3) * s, 1.85*t, 0.012, footprint)
               + Wave(p, vec2(-2.1, 5.6) * s, 2.4*t + 1.3, 0.005, footprint);
    vec2 drift = clamp(velocity, vec2(-2.5), vec2(2.5)) * 0.035 * sin(t);
    vec2 micro = Wave(p - drift, vec2(24, -17) * s, 4.7*t, 0.00075, footprint)
               + Wave(p - drift, vec2(14, 43) * s, 6.2*t + 2.1, 0.00038, footprint)
               + Wave(p - drift, vec2(-68, 21) * s, 7.3*t, 0.00016, footprint);
    return swell + micro;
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

// Depth and color copies have the same pixel grid. Reject sky and foreground
// before any color read, including the unshifted fallback.
bool Submerged(ivec2 pixel, ivec2 size, float surfaceZ, out vec3 pos) {
    float d = texelFetch(uSceneDepth, pixel, 0).r;
    if (!(d >= 0.0 && d < 1.0)) return false;
    vec2 uv = (vec2(pixel) + 0.5) / vec2(size);
    vec4 h = uInvViewProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    if (!(h.w > 1e-6) || isinf(h.w)) return false;
    pos = h.xyz / h.w;
    float z = -(uView * vec4(pos, 1.0)).z;
    return Finite3(pos) && !isinf(z) && z > surfaceZ + 0.0001 && pos.y < vWorldPosition.y;
}

bool Refracted(vec2 uv, ivec2 size, float surfaceZ, out vec3 color, out vec3 pos) {
    vec2 grid = uv * vec2(size) - 0.5;
    ivec2 base = ivec2(floor(grid));
    if (any(lessThan(base, ivec2(0))) || any(greaterThanEqual(base + 1, size))) return false;
    vec2 f = fract(grid);
    pos = vec3(0);
    color = vec3(0);
    for (int i = 0; i < 4; ++i) {
        ivec2 offset = ivec2(i & 1, i >> 1);
        ivec2 q = base + offset;
        vec3 hit;
        if (!Submerged(q, size, surfaceZ, hit)) return false;
        vec3 c = texelFetch(uSceneColor, q, 0).rgb;
        if (!Finite3(c) || any(lessThan(c, vec3(0)))) return false;
        vec2 w = mix(1.0 - f, f, vec2(offset));
        pos += hit * (w.x * w.y);
        color += c * (w.x * w.y);
    }
    return Finite3(color) && Finite3(pos);
}

// Continuous distance to the actual tile face. Neither drains nor ordinary
// same-height seams are banks. Obstacle masks are handled by contact foam.
float BankDistance(vec2 samplePos, ivec2 dims) {
    ivec2 span = dims / ivec2(uGridSize);
    ivec2 origin = (ivec2(samplePos) / span) * span;
    vec2 local = (samplePos - vec2(origin)) / vec2(span);
    vec4 distances = vec4(local, 1.0 - local);
    const ivec2 dirs[4] = ivec2[4](ivec2(-1,0), ivec2(0,-1), ivec2(1,0), ivec2(0,1));
    float nearest = 1.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 q = origin + span / 2 + dirs[i] * span;
        if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, dims))) continue;
        vec4 b = texelFetch(uTerrainHeight, q, 0);
        if (b.a == WaterWall || (b.b == 0.0 && b.r >= vWorldPosition.y))
            nearest = min(nearest, distances[i]);
    }
    return nearest;
}

void main() {
    Reactive = 0.0;
    vec2 footprint = fwidth(vWorldPosition.xz);
    if (!Finite3(vWorldPosition) || !Finite3(uEye)) discard;
    if (!uSweWater) {
        ivec2 cell = ivec2(floor((vWorldPosition.xz - uGrid.xy) * uGrid.z));
        cell = clamp(cell, ivec2(0), textureSize(uTerrain, 0) - 1);
        float bed = texelFetch(uTerrain, cell, 0).r;
        if (bed < -1.0 || bed >= uWaterHeight) discard; // Void sentinel and dry beds.
        float depth = vWorldPosition.y - bed;
        if (!(depth > 0.0) || isinf(depth)) {
            discard;
        }
        vec3 normal = WaterUnit(vNormal, vec3(0,1,0));
        vec3 view = WaterUnit(uEye - vWorldPosition, normal);
        vec3 halfWay = WaterUnit(view + normalize(vec3(-0.5, 1.0, 0.7)), normal);
        float highlight = pow(max(dot(normal, halfWay), 0.0), 42.0);
        float angle = 1.0 - max(dot(normal, view), 0.0);
        float depthMix = smoothstep(0.0, 0.62, depth);
        vec3 color = mix(vec3(0.27, 0.80, 0.74), vec3(0.035, 0.36, 0.57), depthMix);
        color += vec3(0.62, 0.86, 0.92) * (0.64 * highlight + 0.22 * angle * angle);
        float alpha = mix(0.23, 0.62, depthMix) * smoothstep(0.0, 0.045, depth);
        Reactive = 0.10 * smoothstep(0.0, 0.20, alpha);
        FragColor = vec4(Hdr(color), Unit(alpha));
        return;
    }

    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 extent = textureSize(uSceneDepth, 0);
    vec2 uv = (vec2(pixel) + 0.5) / vec2(extent);
    vec3 fragPosVS = (uView * vec4(vWorldPosition, 1.0)).xyz;
    if (!Finite3(fragPosVS) || fragPosVS.z >= -1e-5 || !Finite3(vec3(vGridUv, 0))) discard;

    ivec2 dims = textureSize(uWaterState, 0);
    vec2 samplePos = vGridUv * vec2(dims);
    ivec2 cell = ivec2(floor(samplePos));
    if (any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, dims))) discard;
    vec4 terr = texelFetch(uTerrainHeight, cell, 0);
    vec4 exact = texelFetch(uWaterState, cell, 0);
    if (!Finite3(exact.rgb) || !WetSurface(terr, exact.r) || vWorldPosition.y <= terr.r) discard;

    // Only filter inside the wet domain. Never interpolate coverage or bed elevations.
    ivec2 base = ivec2(floor(samplePos - 0.5));
    vec2 f = fract(samplePos - 0.5);
    vec4 st = vec4(0.0);
    float weight = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 offset = ivec2(i & 1, i >> 1);
        ivec2 p = clamp(base + offset, ivec2(0), dims - 1);
        vec4 neighbor = texelFetch(uWaterState, p, 0);
        if (!SameWaterBed(terr, texelFetch(uTerrainHeight, p, 0)) || !Finite3(neighbor.rgb) || neighbor.r < WaterMinDepth ||
            !WetBridge(uTerrainHeight, uWaterState, terr, cell, p)) continue;
        vec2 w = mix(1.0 - f, f, vec2(offset));
        weight += w.x * w.y;
        st += neighbor * (w.x * w.y);
    }
    st = weight > 0.0 ? st / weight : exact;
    if (!Finite3(st.rgb)) discard;
    float sweDepth = st.r;
    float waterDepth = sweDepth;
    vec2 flowVel = st.gb;
    float sweFoam = Unit(st.a);
    if (uFluidDebugView == 1) {
        float d = clamp(waterDepth / 0.85, 0.0, 1.0);
        vec3 vis = mix(vec3(0.08, 0.25, 0.45), vec3(0.30, 0.95, 1.0), sqrt(d));
        FragColor = vec4(vis, smoothstep(0.004, 0.035, sweDepth));
        return;
    }
    if (uFluidDebugView == 2) {
        vec2 vn = clamp(flowVel * 0.45, vec2(-1.0), vec2(1.0));
        vec3 vis = vec3(0.5 + 0.5 * vn.x, 0.5 + 0.5 * vn.y, clamp(length(flowVel) * 0.5, 0.0, 1.0));
        FragColor = vec4(vis, smoothstep(0.004, 0.035, sweDepth));
        return;
    }
    if (uFluidDebugView == 3) {
        vec3 vis = mix(vec3(0.02, 0.05, 0.10), vec3(0.75, 0.82, 0.88), Unit(sweFoam * uCascadeFoamBoost));
        FragColor = vec4(vis, smoothstep(0.004, 0.035, sweDepth));
        return;
    }
    vec3 floorPos;
    bool hasFloor = Submerged(pixel, extent, -fragPosVS.z, floorPos);
    if (hasFloor) waterDepth = min(waterDepth, vWorldPosition.y - floorPos.y);
    float bank = 1.0 - smoothstep(0.0, max(0.005, uFoamWidth), BankDistance(samplePos, dims));
    // The solid interior of a standing pillar or box has no drawable water.
    // Its filtered mask supplies the outer half of the contact band.
    float solidEdge = textureLod(uTerrainHeight, vGridUv, 0.0).g;
    float contact = hasFloor ? smoothstep(0.008, 0.04, floorPos.y - terr.r)
                  * (1.0 - smoothstep(0.0, 0.065, waterDepth)) : 0.0;

    contact = max(contact, smoothstep(0.0, 0.5, solidEdge));

    if (uViewDepth != 0) {
        float normDepth = clamp(waterDepth / 1.4, 0.0, 1.0);
        vec3 vis = mix(vec3(0.88, 0.98, 1.0), vec3(0.02, 0.14, 0.36), sqrt(normDepth));
        FragColor = vec4(vis, 1.0);
        return;
    }

    vec3 baseN = WaterUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec2 grad = RippleGradient(vWorldPosition.xz, footprint, flowVel);
    vec3 N = WaterUnit(baseN - vec3(grad.x, 0, grad.y) * smoothstep(0.006, 0.045, sweDepth), baseN);
    vec3 V = WaterUnit(uEye - vWorldPosition, vec3(0.0, 1.0, 0.0));
    vec3 L = WaterUnit(uLightDirection, normalize(vec3(-0.5, 1.0, 0.7)));
    float nDotV = clamp(dot(N, V), 0.001, 1.0);
    float nDotL = Unit(dot(N, L));
    const float roughness = 0.068;
    // The sharp rectangle boundary aliases against the micro slopes at gates.
    // Integrate that slope spread into LTC roughness, keeping the SWE orientation.
    const float areaRoughness = 0.18;
    vec3 areaSpecular = Hdr(LtcLighting(vWorldPosition, baseN, V, areaRoughness, vec3(0.02), vec3(0)));
    float edgeFade = smoothstep(0.004, 0.032, sweDepth);
    if (uViewLtcOnly) {
        FragColor = vec4(areaSpecular, edgeFade);
        return;
    }

    vec3 waterSun = Hdr(uSunRadiance * CloudSunVisibility(vWorldPosition));
    vec3 diffuseLit = waterSun * (0.20 + 0.65 * nDotL) + Hdr(uEnvironmentRadiance) * 0.32;
    bool useRefraction = hasFloor && uHasSceneColor != 0 && uSsrViewOnly == 0 && uSsrViewConfidence == 0;
    vec3 floorColor = vec3(0);
    if (useRefraction) {
        floorColor = texelFetch(uSceneColor, pixel, 0).rgb;
        useRefraction = Finite3(floorColor) && all(greaterThanEqual(floorColor, vec3(0)));
    }
    if (useRefraction && uRefractionStrength > 0.001) {
        vec2 border = min(uv, 1.0 - uv);
        float fade = smoothstep(0.0, 0.045, min(border.x, border.y));
        vec2 slope = (mat3(uView) * (N - vec3(0,1,0))).xy;
        vec2 shift = slope * vec2(float(extent.y) / float(extent.x), 1.0)
                   * (0.16 * min(uRefractionStrength, 1.5) * min(waterDepth, 0.65) * fade);
        vec3 hit, sampleColor;
        if (Refracted(uv + shift, extent, -fragPosVS.z, sampleColor, hit)) {
            floorColor = sampleColor;
            floorPos = hit;
        }
    }

    float path = useRefraction ? length(floorPos - vWorldPosition) : sweDepth / max(nDotV, 0.15);
    vec3 transmittance = exp(-path * max(uDepthAbsorption, 0.0) * vec3(1.6, 0.65, 0.35));
    vec3 scattering = Hdr(mix(uDeepColor, uShallowColor, transmittance) * max(diffuseLit, vec3(0.18)));
    vec3 transmittedBody = scattering;
    if (useRefraction) {
        float causticsMask = smoothstep(0.015, 0.085, path) * exp(-path * 1.55);
        float caustics = UnderwaterCaustics(floorPos.xz, flowVel, uTime, uWaveScale);
        floorColor += max(waterSun, vec3(0.30)) * (caustics * causticsMask * uCausticsIntensity * 0.11);
        transmittedBody = mix(scattering, Hdr(floorColor), transmittance);
    }

    // Step 3 IBL environment specular reflection (restrained at top-down angles to avoid white glare).
    vec3 R = reflect(-V, N);
    vec3 iblReflection = vec3(0.025, 0.06, 0.10) * max(uEnvironmentRadiance, vec3(0.18));
    if (uUseIbl != 0) {
        iblReflection = textureLod(uPrefiltered, R, 0.40).rgb * uEnvironmentRadiance * 0.42;
    }

    // Step 7A Water SSR with gentle wave-perturbed normal.
    iblReflection = Hdr(iblReflection);
    vec3 finalReflection = iblReflection;
    vec4 ssr = vec4(0.0);
    float waterRoughness = uSsrSmoothConfidence != 0 ? roughness : 0.03;
    float roughnessFade = uSsrSmoothConfidence != 0 ? SsrRoughnessFade(waterRoughness, uSsrMaxRoughness) : 1.0;
    if (uWaterSsr != 0 && roughnessFade > 0.0) {
        vec3 normalVS = WaterUnit(mat3(uView) * N, vec3(0.0, 1.0, 0.0));
        ssr = TraceSsr(fragPosVS, normalVS, waterRoughness);
        if (!Finite3(ssr.rgb) || any(lessThan(ssr.rgb, vec3(0)))) ssr = vec4(0);
        float confidence = Unit(ssr.a * roughnessFade);
        float shore = max(max(bank, contact), 1.0 - smoothstep(0.02, 0.14, waterDepth));
        ssr.a = confidence * smoothstep(mix(0.08, 0.4, shore), mix(0.40, 0.82, shore), confidence);
        ssr.rgb = Hdr(ssr.rgb);
        finalReflection = mix(iblReflection, ssr.rgb, Unit(ssr.a * uSsrIntensity));
    }

    if (uSsrViewConfidence != 0) {
        FragColor = vec4(vec3(ssr.a), 1.0);
        return;
    }
    if (uSsrViewOnly != 0) {
        FragColor = vec4(ssr.rgb * Unit(ssr.a * uSsrIntensity), 1.0);
        return;
    }

    // Energy-conserving Schlick Fresnel (real water F0 = 0.02) via mix().
    vec3 F = FresnelSchlick(nDotV, vec3(0.02));
    float fresnel = Unit(F.r);
    finalReflection = Hdr(finalReflection * uReflectionStrength);

    // Softened directional sun GGX specular highlight (roughness 0.068 avoids harsh white plastic film).
    vec3 H = WaterUnit(V + L, N);
    float nDotH = Unit(dot(N, H));
    float alphaG = roughness * roughness;
    float k = (alphaG + 1.0) * (alphaG + 1.0) / 8.0;
    vec3 specF = FresnelSchlick(max(dot(H, V), 0.0), vec3(0.02));
    float D = DistributionGGX(nDotH, alphaG);
    float G = GeometrySmith(nDotV, max(nDotL, 0.001), k);
    vec3 sunSpecular = specF * (D * G / max(4.0 * nDotV * max(nDotL, 0.001), 0.001)) * nDotL * waterSun * 0.20;

    vec3 color = mix(transmittedBody, finalReflection, fresnel) + Hdr(sunSpecular);

    // Crisp, lacy high-frequency foam mask using Valve Two-Phase Periodic Flow Advection.
    float foamDepthGate = smoothstep(0.022, 0.065, sweDepth);
    float fP0 = fract(uTime * 0.25);
    float fP1 = fract(uTime * 0.25 + 0.5);
    float fW = abs(2.0 * fP0 - 1.0);
    vec2 fFlow = clamp(flowVel, vec2(-2.5), vec2(2.5)) * 0.35;
    vec2 foamUv0 = vWorldPosition.xz - fFlow * fP0;
    vec2 foamUv1 = vWorldPosition.xz - fFlow * fP1;
    float lacy0 = ValueNoise(foamUv0 * (9.5 * max(uWaveScale, 0.25)) + vec2(0.45, -0.30) * (uTime * uWaveSpeed));
    float lacy1 = ValueNoise(foamUv1 * (9.5 * max(uWaveScale, 0.25)) + vec2(0.45, -0.30) * (uTime * uWaveSpeed) + vec2(5.1, 3.7));
    float lacyNoise = mix(lacy0, lacy1, fW);
    float rim = bank * smoothstep(0.26, 0.75, lacyNoise) * 0.55;
    float collar = contact * (0.45 + 0.55 * lacyNoise);
    float rapid = sweFoam * uCascadeFoamBoost * smoothstep(0.15, 0.85, length(flowVel));
    float spray = smoothstep(0.20, 0.78, rapid * (0.28 + 0.95 * lacyNoise));
    float foamMask = Unit(max(max(rim, collar), spray) * foamDepthGate);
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

    Reactive = Unit(mix(0.10, 0.45, max(smoothstep(0.06, 1.2, length(flowVel)), foamMask))
             * smoothstep(0.0, 0.20, alpha));
    FragColor = vec4(Hdr(color + areaSpecular * (1.0 - foamMask)), Unit(alpha));
}
