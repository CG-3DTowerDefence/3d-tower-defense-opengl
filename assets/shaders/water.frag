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

vec2 Hash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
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

// Analytic value-noise height + exact partial derivatives for silky non-periodic water ripples.
vec3 ValueNoiseGrad(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    vec2 du = 6.0 * f * (1.0 - f);

    float a = Hash21(i);
    float b = Hash21(i + vec2(1.0, 0.0));
    float c = Hash21(i + vec2(0.0, 1.0));
    float d = Hash21(i + vec2(1.0, 1.0));

    float k0 = a;
    float k1 = b - a;
    float k2 = c - a;
    float k3 = a - b - c + d;

    float val = k0 + k1 * u.x + k2 * u.y + k3 * u.x * u.y;
    vec2 grad = du * vec2(k1 + k3 * u.y, k2 + k3 * u.x);
    return vec3(val, grad);
}

// Non-orthogonal rotated + domain-warped organic noise height & world-space XZ gradient with Nyquist fade.
vec3 RotatedNoiseGrad(vec2 p, mat2 rot, float freq, vec2 stretch, vec2 drift, vec2 warp,
                      float slopeWeight, vec2 footprint) {
    vec2 scale = freq * stretch;
    vec2 q = (rot * p) * scale + drift + warp;
    vec3 n = ValueNoiseGrad(q);
    float pixelSpan = max(footprint.x, footprint.y) * max(scale.x, scale.y);
    float filterWeight = 1.0 - smoothstep(0.28, 0.92, pixelSpan);
    vec2 worldGrad = (transpose(rot) * (n.yz * stretch)) * (slopeWeight * filterWeight);
    return vec3(n.x, worldGrad);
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

// Non-orthogonal rotation matrices (37, 113, 161, 64 deg) to eliminate any periodic grid or washboard patterns.
const mat2 kRot37  = mat2( 0.7986355,  0.6018150, -0.6018150,  0.7986355);
const mat2 kRot113 = mat2(-0.3907311,  0.9205049, -0.9205049, -0.3907311);
const mat2 kRot161 = mat2(-0.9455186,  0.3255682, -0.3255682, -0.9455186);
const mat2 kRot64  = mat2( 0.4383711,  0.8987940, -0.8987940,  0.4383711);

// Evaluate one phase of organic intertwined silk ripples (~0.22m - 0.85m tactical scale).
// Balanced anisotropy + domain-warped cross-swells create flowing liquid folds without straight streaks.
// Returns vec3(worldGrad.x, worldGrad.y, normalizedCrest).
vec3 OrganicRipplePhase(vec2 p, float t, float s, vec2 footprint, vec2 seedOffset) {
    vec2 pos = p + seedOffset;
    // Primary undulating liquid swell (gentle 1.6x stretch, avoids straight diagonal bands)
    vec3 n1 = RotatedNoiseGrad(pos, kRot37,  2.40 * s, vec2(0.64, 1.04), vec2( t * 0.34, -t * 0.24),
                               vec2(0.0), 0.215, footprint);
    // Intertwined cross-swell at 113 deg, strongly domain-warped into organic curving ripples
    vec3 n2 = RotatedNoiseGrad(pos, kRot113, 3.85 * s, vec2(0.62, 1.06), vec2(-t * 0.42,  t * 0.30),
                               vec2(n1.x * 1.15, -n1.x * 0.92), 0.195, footprint);
    // Mid capillary silk folds at 64 deg for delicate woven surface movement
    vec3 n3 = RotatedNoiseGrad(pos, kRot64,  5.90 * s, vec2(0.72, 1.02), vec2( t * 0.52,  t * 0.36),
                               vec2(n2.x * 0.90, n1.x * 0.78), 0.135, footprint);
    // Fine near-field liquid shimmer, cleanly Nyquist-faded
    vec3 n4 = RotatedNoiseGrad(pos, kRot161, 9.20 * s, vec2(0.80, 1.00), vec2(-t * 0.64, -t * 0.42),
                               vec2(-n3.x * 0.55, n2.x * 0.48), 0.062, footprint);

    vec2 grad = n1.yz + n2.yz + n3.yz + n4.yz;
    float crest = clamp(0.42 * n1.x + 0.36 * n2.x + 0.22 * n3.x, 0.0, 1.0);
    return vec3(grad, crest);
}

// Dual-phase Valve Flow Advection + multi-scale domain-warped organic silk ripples.
vec3 RippleGradient(vec2 p, vec2 footprint, vec2 velocity) {
    float s = max(uWaveScale, 0.20);
    float t = uTime * uWaveSpeed;

    // Gentle ambient coastal drift blends seamlessly with SWE flow velocity so calm pools stay alive.
    vec2 ambientFlow = vec2(0.16, 0.10);
    vec2 effVel = clamp(velocity, vec2(-2.5), vec2(2.5)) + ambientFlow;
    float flowSpeed = length(effVel);
    float flowRate = 0.24 + 0.08 * min(flowSpeed, 1.5);
    float p0 = fract(t * flowRate);
    float p1 = fract(t * flowRate + 0.5);
    float w = abs(2.0 * p0 - 1.0);
    vec2 advect = effVel * 0.48;

    vec3 r0 = OrganicRipplePhase(p - advect * p0, t, s, footprint, vec2(0.0));
    vec3 r1 = OrganicRipplePhase(p - advect * p1, t, s, footprint, vec2(13.7, -9.3));
    return mix(r0, r1, w);
}

// Soft, broken organic underwater caustic flecks (avoids full-screen polygonal spiderweb look).
float VoronoiCausticRidge(vec2 p, float t) {
    // Stronger organic fluid warp + amplitude break dissolves closed polygonal cell loops.
    vec2 warp = vec2(
        ValueNoise(p * 0.78 + vec2( t * 0.14, -t * 0.11)) - 0.5,
        ValueNoise(p * 0.78 + vec2(-t * 0.12,  t * 0.16) + vec2(7.3, -4.1)) - 0.5
    ) * 0.92;
    p += warp;

    vec2 n = floor(p);
    vec2 f = fract(p);
    float d1 = 8.0;
    float d2 = 8.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            vec2 g = vec2(float(i), float(j));
            vec2 h = Hash22(n + g);
            vec2 o = 0.5 + 0.38 * sin(t * 0.78 + 6.2831853 * h);
            vec2 r = g + o - f;
            float d = dot(r, r);
            if (d < d1) {
                d2 = d1;
                d1 = d;
            } else if (d < d2) {
                d2 = d;
            }
        }
    }
    float edge = sqrt(d2) - sqrt(d1);
    // Broad soft optical shimmer rather than sharp wireframe lines.
    float softBand = exp(-edge * 6.5) * smoothstep(0.42, 0.0, edge);
    float breakMask = smoothstep(0.30, 0.80, ValueNoise(p * 1.15 + vec2(-t * 0.18, t * 0.15) + vec2(3.1, 8.7)));
    return softBand * breakMask;
}

// Dual-layer counter-drifting broken caustic shimmer; focuses softly only where wave lenses overlap.
float CausticWebDual(vec2 p, float t) {
    vec2 pA = (kRot37  * p) * 1.18 + vec2( t * 0.16, -t * 0.11);
    vec2 pB = (kRot113 * p) * 1.72 + vec2(-t * 0.14,  t * 0.18);
    float a = VoronoiCausticRidge(pA, t);
    float b = VoronoiCausticRidge(pB, t * 1.08 + 2.7);
    // Favor broken overlapping light flecks instead of continuous dual spiderwebs.
    return clamp(0.24 * a + 0.20 * b + 0.85 * (a * b), 0.0, 1.0);
}

// Restrained underwater caustics with Valve Two-Phase flow advection & large-scale organic patch breakup.
vec3 UnderwaterCaustics(vec2 floorXZ, vec2 flowVel, vec2 waveGrad, float t, float scale) {
    float s = max(scale, 0.25);
    float flowRate = 0.18;
    float p0 = fract(t * flowRate);
    float p1 = fract(t * flowRate + 0.5);
    float w = abs(2.0 * p0 - 1.0);
    vec2 clampedFlow = (clamp(flowVel, vec2(-2.5), vec2(2.5)) + vec2(0.12, 0.08)) * 0.36;

    vec2 base0 = (floorXZ - clampedFlow * p0 + waveGrad * 0.18) * s;
    vec2 base1 = (floorXZ - clampedFlow * p1 + waveGrad * 0.18) * s + vec2(4.7, -3.1);

    // Subtle prism shift only on soft optical flecks.
    vec2 disp = (vec2(0.008, -0.006) + waveGrad * 0.015) * s;

    float g0 = CausticWebDual(base0, t);
    float g1 = CausticWebDual(base1, t);
    float cG = mix(g0, g1, w);

    vec2 pA0 = (kRot37 * (base0 + disp)) * 1.18 + vec2( t * 0.16, -t * 0.11);
    vec2 pA1 = (kRot37 * (base1 + disp)) * 1.18 + vec2( t * 0.16, -t * 0.11);
    float rShift = mix(VoronoiCausticRidge(pA0, t), VoronoiCausticRidge(pA1, t), w);

    vec2 pB0 = (kRot37 * (base0 - disp)) * 1.18 + vec2( t * 0.16, -t * 0.11);
    vec2 pB1 = (kRot37 * (base1 - disp)) * 1.18 + vec2( t * 0.16, -t * 0.11);
    float bShift = mix(VoronoiCausticRidge(pB0, t), VoronoiCausticRidge(pB1, t), w);

    // Large organic cloud-like patch modulation leaves quiet pools between sunlit caustic patches.
    float patchA = ValueNoise((kRot64 * floorXZ) * (0.48 * s) + vec2(t * 0.08, -t * 0.06));
    float patchB = ValueNoise((kRot161 * floorXZ) * (0.95 * s) + vec2(-t * 0.07, t * 0.09) + vec2(5.4, -2.9));
    float lightPatch = smoothstep(0.28, 0.82, 0.65 * patchA + 0.35 * patchB);

    float cR = mix(cG, rShift, 0.25);
    float cB = mix(cG, bShift, 0.28);
    return vec3(cR, cG, cB) * lightPatch;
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
    float bankDist = BankDistance(samplePos, dims);
    // Organic shoreline noise warps bank distance so walls never receive a straight mathematical stripe.
    float shoreTime = uTime * uWaveSpeed;
    float shoreWarpA = ValueNoise((kRot37  * vWorldPosition.xz) * 2.6 + vec2( 0.18, -0.14) * shoreTime);
    float shoreWarpB = ValueNoise((kRot113 * vWorldPosition.xz) * 5.8 + vec2(-0.24,  0.20) * shoreTime);
    float shoreWarp = 0.62 * shoreWarpA + 0.38 * shoreWarpB;
    float warpedBankDist = bankDist + (shoreWarp - 0.50) * 0.065;
    float bank = 1.0 - smoothstep(0.0, max(0.015, uFoamWidth * 0.95), warpedBankDist);
    // The solid interior of a standing pillar or box has no drawable water.
    // Its filtered mask supplies the outer half of the contact band, broken up organically.
    float solidEdge = textureLod(uTerrainHeight, vGridUv, 0.0).g;
    float contactRaw = hasFloor ? smoothstep(0.010, 0.045, floorPos.y - terr.r)
                     * (1.0 - smoothstep(0.0, 0.055, waterDepth)) : 0.0;
    contactRaw = max(contactRaw, smoothstep(0.05, 0.55, solidEdge));
    // Break contact edge with multi-scale organic noise so straight walls stay soft & natural.
    float contact = contactRaw * smoothstep(0.32, 0.78, shoreWarp);
    // Wall proximity factor (smooth, un-noised) for subtle wet-wall meniscus AO and shore lap ripples.
    float wallNear = max(1.0 - smoothstep(0.0, 0.15, bankDist), smoothstep(0.02, 0.45, solidEdge));

    if (uViewDepth != 0) {
        float normDepth = clamp(waterDepth / 1.4, 0.0, 1.0);
        vec3 vis = mix(vec3(0.88, 0.98, 1.0), vec3(0.02, 0.14, 0.36), sqrt(normDepth));
        FragColor = vec4(vis, 1.0);
        return;
    }

    vec3 baseN = WaterUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 ripple = RippleGradient(vWorldPosition.xz, footprint, flowVel);
    vec2 grad = ripple.xy;
    float waveCrest = ripple.z;

    // Gentle animated lapping micro-ripple near platform walls (adds liquid meniscus light/dark transition).
    float lapPhase = bankDist * 40.0 - shoreTime * 2.4 + shoreWarpA * 5.2;
    float lapEnvelope = (1.0 - smoothstep(0.01, 0.17, bankDist)) * smoothstep(0.012, 0.045, sweDepth)
                      * (0.45 + 0.55 * shoreWarpB);
    vec2 bankGradDir = normalize(vec2(shoreWarpA - 0.5, shoreWarpB - 0.5) + vec2(0.01, 0.01));
    grad += bankGradDir * (sin(lapPhase) * 0.038 * lapEnvelope);

    vec3 N = WaterUnit(baseN - vec3(grad.x, 0.0, grad.y) * smoothstep(0.005, 0.040, sweDepth), baseN);
    if (N.y < 0.42) {
        N = WaterUnit(vec3(N.x, 0.42, N.z), baseN);
    }
    vec3 V = WaterUnit(uEye - vWorldPosition, vec3(0.0, 1.0, 0.0));
    vec3 L = WaterUnit(uLightDirection, normalize(vec3(-0.5, 1.0, 0.7)));
    float nDotV = clamp(dot(N, V), 0.001, 1.0);
    float nDotL = Unit(dot(N, L));
    const float roughness = 0.105;
    // The sharp rectangle boundary aliases against the micro slopes at gates.
    // Integrate that slope spread into LTC roughness, keeping the SWE orientation.
    const float areaRoughness = 0.20;
    vec3 areaSpecular = Hdr(LtcLighting(vWorldPosition, baseN, V, areaRoughness, vec3(0.022), vec3(0)));
    float edgeFade = smoothstep(0.004, 0.032, sweDepth);
    if (uViewLtcOnly) {
        FragColor = vec4(areaSpecular, edgeFade);
        return;
    }

    vec3 waterSun = Hdr(uSunRadiance * CloudSunVisibility(vWorldPosition));
    vec3 envRad = Hdr(uEnvironmentRadiance);
    vec3 diffuseLit = waterSun * (0.22 + 0.68 * nDotL) + max(envRad, vec3(0.20)) * 0.38;
    bool useRefraction = hasFloor && uHasSceneColor != 0 && uSsrViewOnly == 0 && uSsrViewConfidence == 0;
    vec3 floorColor = vec3(0);
    if (useRefraction) {
        floorColor = texelFetch(uSceneColor, pixel, 0).rgb;
        useRefraction = Finite3(floorColor) && all(greaterThanEqual(floorColor, vec3(0)));
    }
    if (useRefraction && uRefractionStrength > 0.001) {
        vec2 border = min(uv, 1.0 - uv);
        float fade = smoothstep(0.0, 0.045, min(border.x, border.y));
        vec2 slope = (mat3(uView) * (N - vec3(0.0, 1.0, 0.0))).xy;
        // Restrained physical refraction: subtle liquid shimmer without funhouse distortion of tiles/gates.
        float refractDepth = smoothstep(0.015, 0.26, waterDepth) * min(waterDepth, 0.55);
        vec2 shift = slope * vec2(float(extent.y) / float(extent.x), 1.0)
                   * (0.125 * min(uRefractionStrength, 1.5) * refractDepth * fade);
        float shiftLen = length(shift);
        if (shiftLen > 0.0125) {
            shift *= (0.0125 / shiftLen);
        }
        vec3 hit, sampleColor;
        if (Refracted(uv + shift, extent, -fragPosVS.z, sampleColor, hit)) {
            floorColor = sampleColor;
            floorPos = hit;
        } else if (Refracted(uv + shift * 0.45, extent, -fragPosVS.z, sampleColor, hit)) {
            floorColor = sampleColor;
            floorPos = hit;
        }
    }

    float path = useRefraction ? length(floorPos - vWorldPosition) : sweDepth / max(nDotV, 0.15);
    // Low-saturation cinematic cool slate-teal Beer-Lambert absorption (clear rim, grounded dark-teal volume).
    float absorption = max(uDepthAbsorption, 0.0);
    vec3 transmittance = exp(-path * absorption * vec3(1.55, 0.82, 0.62));
    vec3 shallowTint = mix(uShallowColor, vec3(0.030, 0.088, 0.108), 0.58);
    vec3 deepTint = mix(uDeepColor, vec3(0.010, 0.036, 0.056), 0.58);
    float slopeRelief = clamp(length(grad) * 2.2, 0.0, 1.0);
    // Very restrained subsurface translucency on sunlit wave crests (no neon pool glow).
    vec3 crestSss = vec3(0.022, 0.072, 0.088) * (waveCrest * (0.30 + 0.70 * slopeRelief))
                  * (0.35 + 0.65 * nDotL) * smoothstep(0.05, 0.28, waterDepth)
                  * max(waterSun * 0.45 + envRad * 0.35, vec3(0.18));
    vec3 scattering = Hdr(mix(deepTint, shallowTint, transmittance) * max(diffuseLit, vec3(0.20)) + crestSss);
    vec3 transmittedBody = scattering;
    if (useRefraction) {
        vec3 rawFloor = Hdr(floorColor);
        // Gate caustics by actual underwater floor illumination so shadowed tiles NEVER glow with fake webs.
        float floorLuma = dot(rawFloor, vec3(0.2126, 0.7152, 0.0722));
        float floorLitMask = smoothstep(0.06, 0.32, floorLuma);
        float wallRise = max(floorPos.y - terr.r, 0.0);
        float floorFlatness = 1.0 - smoothstep(0.025, 0.12, wallRise);
        vec2 causticPos = floorPos.xz + wallRise * vec2(0.40, 0.30);
        float causticsMask = smoothstep(0.03, 0.14, waterDepth) * exp(-max(path - 0.10, 0.0) * 1.45)
                           * mix(0.18, 1.0, floorFlatness) * floorLitMask;
        vec3 causticsRgb = UnderwaterCaustics(causticPos, flowVel, grad, uTime * uWaveSpeed, uWaveScale);
        vec3 causticsTint = mix(max(waterSun, vec3(0.35)), vec3(0.76, 0.90, 0.94), 0.32);
        vec3 causticsAdd = causticsRgb * causticsTint * (causticsMask * uCausticsIntensity * 0.175);
        floorColor = min(rawFloor + Hdr(causticsAdd), max(rawFloor, vec3(0.74)));
        // Keep submerged floor natural and grounded with only a hint of cool-slate water tint.
        vec3 clearFloor = floorColor * mix(vec3(1.0), vec3(0.90, 0.97, 0.99), smoothstep(0.05, 0.38, waterDepth));
        transmittedBody = mix(scattering, clearFloor, transmittance);
    }
    // Subtle realistic wet-wall meniscus shadow right where water seats against vertical platform walls.
    float meniscusAo = 1.0 - 0.18 * wallNear * smoothstep(0.02, 0.12, sweDepth);
    transmittedBody *= meniscusAo;

    // Directional sky-dome gradient reflection: wave facets tilted toward bright horizon sky catch cool pale-slate
    // silk sheen while opposing facets dip into deeper slate-blue, sculpting unmistakable liquid surface relief.
    vec3 R = reflect(-V, N);
    vec3 skyLightDir = WaterUnit(vec3(L.x * 0.70, 0.42, L.z * 0.70), vec3(-0.5, 0.42, 0.5));
    float skyAzimuth = 0.5 + 0.5 * dot(WaterUnit(vec3(R.x, 0.0, R.z), vec3(0.0, 0.0, 1.0)),
                                       WaterUnit(vec3(skyLightDir.x, 0.0, skyLightDir.z), vec3(0.0, 0.0, 1.0)));
    float horizonGlow = pow(1.0 - clamp(R.y, 0.0, 1.0), 1.65) * (0.45 + 0.55 * skyAzimuth);
    float facetLight = clamp(dot(N, skyLightDir) * 1.15 - 0.12, 0.0, 1.0);
    vec3 skyTroughCol = vec3(0.036, 0.082, 0.108);
    vec3 skyRidgeCol  = vec3(0.210, 0.315, 0.360);
    vec3 directionalSky = mix(skyTroughCol, skyRidgeCol, clamp(0.35 * horizonGlow + 0.65 * facetLight, 0.0, 1.0))
                        * max(envRad, vec3(0.26));
    vec3 iblReflection = directionalSky;
    if (uUseIbl != 0) {
        vec3 pref = textureLod(uPrefiltered, R, 0.85).rgb * max(envRad, vec3(0.26));
        // Modulate uniform zenith IBL with physical wave-facet sky gradient so silk ripples read crisply top-down.
        float waveMod = mix(0.68, 1.38, clamp(0.35 * horizonGlow + 0.65 * facetLight, 0.0, 1.0));
        iblReflection = mix(directionalSky, pref * waveMod, 0.60);
    }

    // Water SSR with wind-stretched ripple normal: softly mirrors high-ground silhouettes, arches, gates & warm lamps.
    iblReflection = Hdr(iblReflection);
    vec3 finalReflection = iblReflection;
    vec4 ssr = vec4(0.0);
    float waterRoughness = uSsrSmoothConfidence != 0 ? roughness : 0.06;
    float roughnessFade = uSsrSmoothConfidence != 0 ? SsrRoughnessFade(waterRoughness, uSsrMaxRoughness) : 1.0;
    if (uWaterSsr != 0 && roughnessFade > 0.0) {
        vec3 normalVS = WaterUnit(mat3(uView) * N, vec3(0.0, 1.0, 0.0));
        ssr = TraceSsr(fragPosVS, normalVS, waterRoughness);
        if (!Finite3(ssr.rgb) || any(lessThan(ssr.rgb, vec3(0)))) ssr = vec4(0);
        float confidence = Unit(ssr.a * roughnessFade);
        // Only suppress SSR at ultra-thin wet contour (<0.05m); allow clean reflections right up to platform walls.
        float thinEdge = 1.0 - smoothstep(0.015, 0.065, waterDepth);
        ssr.a = confidence * smoothstep(mix(0.04, 0.35, thinEdge), mix(0.26, 0.72, thinEdge), confidence);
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

    // Silk-wave reflection balance: translucent clear troughs + luminous cool-slate silk wave slopes & SSR mirrors.
    float f0 = 0.044;
    float grazing = pow(1.0 - nDotV, 3.5);
    float ssrBoost = ssr.a * 0.24;
    // Balanced wave-facet contrast keeps water crystalline and transparent while clearly revealing woven ripples.
    float waveSlopeContrast = smoothstep(0.05, 0.28, length(grad)) * (0.08 + 0.16 * facetLight + 0.08 * waveCrest);
    float fresnel = Unit(clamp(f0 + (1.0 - f0) * grazing + waveSlopeContrast + ssrBoost, 0.044, 0.74));
    finalReflection = Hdr(finalReflection * uReflectionStrength);

    // Silky, restrained GGX sun sheen + broad liquid silk ridge highlights (never harsh pinpoint dots).
    vec3 H = WaterUnit(V + L, N);
    float nDotH = Unit(dot(N, H));
    float alphaG = roughness * roughness;
    float k = (alphaG + 1.0) * (alphaG + 1.0) / 8.0;
    vec3 specF = FresnelSchlick(max(dot(H, V), 0.0), vec3(0.04));
    float D = DistributionGGX(nDotH, alphaG);
    float G = GeometrySmith(nDotV, max(nDotL, 0.001), k);
    vec3 sunSpecular = specF * (D * G / max(4.0 * nDotV * max(nDotL, 0.001), 0.001)) * nDotL * waterSun * 0.32;
    sunSpecular = min(Hdr(sunSpecular), vec3(0.72));
    // Soft broad silk sheen tracing sunlit wind-wave crests in cool pale slate.
    float broadSpec = pow(nDotH, 14.0) * (0.06 + 0.11 * waveCrest) * (0.35 + 0.65 * nDotL);
    vec3 ridgeSheen = mix(vec3(0.46, 0.62, 0.70), max(waterSun, vec3(0.36)), 0.34) * broadSpec;

    vec3 color = mix(transmittedBody, finalReflection, fresnel) + sunSpecular + Hdr(ridgeSheen);

    // Organic, restrained broken shoreline lace & genuine rapid/cascade whitewater (zero straight white tape).
    float foamDepthGate = smoothstep(0.022, 0.065, sweDepth);
    float fP0 = fract(uTime * 0.25);
    float fP1 = fract(uTime * 0.25 + 0.5);
    float fW = abs(2.0 * fP0 - 1.0);
    vec2 fFlow = (clamp(flowVel, vec2(-2.5), vec2(2.5)) + vec2(0.10, 0.06)) * 0.35;
    vec2 foamUv0 = vWorldPosition.xz - fFlow * fP0;
    vec2 foamUv1 = vWorldPosition.xz - fFlow * fP1;
    float fScale = max(uWaveScale, 0.25);
    float lacy0 = 0.60 * ValueNoise((kRot37  * foamUv0) * (7.8 * fScale) + vec2(0.35, -0.25) * shoreTime)
                + 0.40 * ValueNoise((kRot161 * foamUv0) * (15.5 * fScale) - vec2(0.28,  0.42) * shoreTime);
    float lacy1 = 0.60 * ValueNoise((kRot37  * foamUv1) * (7.8 * fScale) + vec2(0.35, -0.25) * shoreTime + vec2(5.1, 3.7))
                + 0.40 * ValueNoise((kRot161 * foamUv1) * (15.5 * fScale) - vec2(0.28,  0.42) * shoreTime + vec2(-4.3, 6.2));
    float lacyNoise = mix(lacy0, lacy1, fW);

    // Delicate, broken, semi-transparent waterline wisps modulated by gentle shore lap pulse (never solid or straight).
    float lapCrest = smoothstep(0.20, 0.92, 0.5 + 0.5 * sin(lapPhase));
    float wispyLace = smoothstep(0.50, 0.84, lacyNoise) * smoothstep(0.36, 0.78, shoreWarp);
    float rim = bank * wispyLace * (0.28 + 0.38 * lapCrest);
    float collar = contact * smoothstep(0.48, 0.82, lacyNoise) * 0.34;
    // Subtle translucent shore waterline blend (max ~0.26 opacity in sparse broken wisps).
    float shoreFoam = Unit(max(rim, collar) * foamDepthGate);

    // Genuine rapid / waterfall foam only when SWE turbulence & real flow speed are high.
    float rapid = sweFoam * uCascadeFoamBoost * smoothstep(0.22, 0.95, length(flowVel));
    float spray = smoothstep(0.24, 0.78, rapid * (0.28 + 0.96 * lacyNoise)) * foamDepthGate;

    float foamMask = Unit(max(shoreFoam, spray));
    vec3 shoreFoamTint = mix(vec3(0.56, 0.78, 0.84), clamp(envRad, vec3(0.30), vec3(0.70)), 0.30);
    vec3 rapidFoamTint = mix(vec3(0.68, 0.82, 0.86), clamp(envRad, vec3(0.35), vec3(0.75)), 0.26);
    float brightClamp = clamp(uFoamBrightness, 0.05, 0.78);
    vec3 shoreFoamColor = min(shoreFoamTint * brightClamp * 1.15, vec3(0.60));
    vec3 rapidFoamColor = min(rapidFoamTint * brightClamp * 1.35, vec3(0.68));
    // Apply subtle airy shore wisps first, then crisp cascade spray where flow is genuinely rapid.
    color = mix(color, shoreFoamColor, shoreFoam * 0.34);
    color = mix(color, rapidFoamColor, spray * 0.78);

    // When screen-space refraction is active, transmittedBody already includes the underwater scene,
    // so blend cleanly at the wet/dry contour edge without double-darkening.
    float depthAlpha = 1.0 - exp(-waterDepth * (max(uDepthAbsorption, 0.1) * 1.45 + 0.65));
    float alpha = useRefraction
        ? edgeFade
        : clamp(max(mix(0.24, 0.94, depthAlpha), max(fresnel * 0.85, foamMask * 0.75)), 0.0, 0.96) * edgeFade;

    Reactive = Unit(mix(0.10, 0.45, max(smoothstep(0.06, 1.2, length(flowVel)), max(spray, shoreFoam * 0.5)))
             * smoothstep(0.0, 0.20, alpha));
    FragColor = vec4(Hdr(color + areaSpecular * (1.0 - spray * 0.85)), Unit(alpha));
}
