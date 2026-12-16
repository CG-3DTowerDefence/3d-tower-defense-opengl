#version 450 core

in vec3 vWorldPosition;
in vec2 vBaseWorldXZ;
in vec3 vNormal;
in vec4 vCurrClip;
in vec4 vPrevClip;
in vec4 vColorTint;
in float vWaveHeight;
in float vWaveCrest;

uniform vec3 uEye = vec3(0.0, 10.0, 10.0);
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);
uniform float uAnimationTime = 0.0;
uniform vec4 uBoardBoundsMinMax = vec4(-6.5, -4.0, 6.5, 4.0);
uniform float uNormalStrength = 1.0;
uniform bool uWriteGBuffer = true;
uniform int uWaterStyle = 0;
uniform int uPolarWater = 0; // 0 = Yan mirror pond / Iberia ocean, 1 = Sami black-ice glacial mirror pool

layout(location = 0) out vec4 OutAlbedoAo;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

vec3 SafeUnit(vec3 v, vec3 fallback) {
    float len2 = dot(v, v);
    return len2 > 1e-10 ? (v * inversesqrt(len2)) : fallback;
}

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

// Voronoi edge distance (F2 - F1) for crisp natural polygonal ice pressure fractures.
vec2 VoronoiCrack(vec2 p) {
    vec2 n = floor(p);
    vec2 f = fract(p);
    float d1 = 8.0;
    float d2 = 8.0;
    float cellId = 0.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            vec2 g = vec2(float(i), float(j));
            vec2 o = 0.12 + 0.76 * Hash22(n + g);
            vec2 r = g + o - f;
            float d = dot(r, r);
            if (d < d1) {
                d2 = d1;
                d1 = d;
                cellId = Hash21(n + g);
            } else if (d < d2) {
                d2 = d;
            }
        }
    }
    return vec2(sqrt(d2) - sqrt(d1), cellId);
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

float Fbm3(vec2 p) {
    float sum = 0.0;
    float amp = 0.52;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 3; ++i) {
        sum += amp * ValueNoise(p);
        p = rot * p * 2.07 + vec2(17.3, -11.9);
        amp *= 0.48;
    }
    return sum;
}

// Analytic value-noise height + partial derivatives (for organic non-periodic capillary ripples).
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

// Non-orthogonal rotated + domain-warped organic noise height & exact world-space XZ gradient.
vec3 RotatedNoiseGrad(vec2 p, mat2 rot, float freq, vec2 stretch, vec2 drift, vec2 warp,
                      float slopeWeight, vec2 footprint) {
    vec2 scale = freq * stretch;
    vec2 q = (rot * p) * scale + drift + warp;
    vec3 n = ValueNoiseGrad(q);
    float pixelSpan = max(footprint.x, footprint.y) * max(scale.x, scale.y);
    float filterWeight = 1.0 - smoothstep(0.28, 0.95, pixelSpan);
    vec2 worldGrad = (transpose(rot) * (n.yz * stretch)) * (slopeWeight * filterWeight);
    return vec3(n.x, worldGrad);
}

float BoardBoxSdf(vec2 p, vec4 boundsMinMax) {
    vec2 bMin = boundsMinMax.xy;
    vec2 bMax = boundsMinMax.zw;
    vec2 center = 0.5 * (bMin + bMax);
    vec2 halfExt = 0.5 * (bMax - bMin);
    vec2 q = abs(p - center) - halfExt;
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0);
}

void main() {
    vec3 geomNormal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec2 p = vWorldPosition.xz;
    vec2 footprint = fwidth(p);
    vec3 viewVec = uEye - vWorldPosition;
    float viewDist = length(viewVec);
    vec3 V = SafeUnit(viewVec, vec3(0.0, 1.0, 0.0));
    vec3 L = SafeUnit(uLightDirection, normalize(vec3(-0.4, 0.8, 0.4)));
    float t = uAnimationTime;

    float distFadeMid = 1.0 - smoothstep(28.0, 86.0, viewDist);
    float distFadeFine = 1.0 - smoothstep(10.0, 36.0, viewDist);
    float farHorizonFade = smoothstep(22.0, 78.0, viewDist);

    // Non-perpendicular rotation angles: 37 deg, 113 deg, 161 deg, 64 deg, 209 deg.
    const mat2 rot37  = mat2( 0.7986355,  0.6018150, -0.6018150,  0.7986355);
    const mat2 rot113 = mat2(-0.3907311,  0.9205049, -0.9205049, -0.3907311);
    const mat2 rot161 = mat2(-0.9455186,  0.3255682, -0.3255682, -0.9455186);
    const mat2 rot64  = mat2( 0.4383711,  0.8987940, -0.8987940,  0.4383711);
    const mat2 rot209 = mat2(-0.8746197, -0.4848096,  0.4848096, -0.8746197);

    float nStrength = clamp(uNormalStrength, 0.0, 2.0);
    vec3 finalAlbedo;
    vec3 finalNormal;
    float finalRoughness;
    float finalMetallic;
    vec3 finalEmission;
    float fresnel;
    float foamMask = 0.0;

    if (uWaterStyle == 2) {
        // Endless Sami cracked black-ice mirror lake ("frozen_ice"):
        // Strictly flat vertex plane (zero waves) + ultra-low roughness [0.045, 0.090] high-fidelity SSR/IBL
        // + deep obsidian-blue thick ice + razor-sharp crisscrossing white pressure fractures
        // + dual-depth parallax-refracted dark-cyan deep ice fissures + subtle localized frost patches.
        float pixelSpan = max(footprint.x, footprint.y);
        float crackAa = clamp(pixelSpan * 0.16, 0.0020, 0.036);

        // Domain-warped non-orthogonal coordinates prevent any straight geometric tiling across 160m expanse.
        vec2 warpMacro = vec2(
            Fbm3(p * 0.11 + vec2(4.2, -7.1)),
            Fbm3(p * 0.11 + vec2(-6.3, 5.8))
        ) - 0.5;
        vec2 warpFine = vec2(
            Fbm3(p * 0.46 + vec2(-2.9, 9.4)),
            Fbm3(p * 0.46 + vec2(8.1, -3.6))
        ) - 0.5;
        float crackMod = 0.45 + 0.55 * smoothstep(0.28, 0.76, Fbm3(p * 0.22 + vec2(1.7, -5.3)));

        // Primary hairline sweeping polygonal glacial pressure fractures (Voronoi F2-F1 + jagged micro-bend).
        vec2 cMajor = VoronoiCrack((rot37 * p) * 0.205 + warpMacro * 0.64 + warpFine * 0.15);
        float majorCrack = (1.0 - smoothstep(0.0018, 0.0115 + crackAa * 0.80, cMajor.x)) * (0.62 + 0.38 * crackMod);
        float majorHalo  = 1.0 - smoothstep(0.008, 0.058 + crackAa, cMajor.x);

        // Dual-depth parallax-shifted subsurface dark-cyan refracted fissures inside the thick ice slab.
        vec2 parallaxShallow = p - V.xz * (0.11 / max(V.y, 0.30));
        vec2 parallaxDeep    = p - V.xz * (0.26 / max(V.y, 0.30));
        vec2 cShallowDeep = VoronoiCrack((rot37 * parallaxShallow) * 0.205 + warpMacro * 0.64 + warpFine * 0.15);
        vec2 cAbyssDeep   = VoronoiCrack((rot37 * parallaxDeep)    * 0.205 + warpMacro * 0.64 + warpFine * 0.15);
        float shallowFissure = (1.0 - smoothstep(0.003, 0.022 + crackAa * 0.9, cShallowDeep.x)) * (1.0 - farHorizonFade * 0.55);
        float deepFissure    = (1.0 - smoothstep(0.005, 0.036 + crackAa * 1.1, cAbyssDeep.x))   * (1.0 - farHorizonFade * 0.72);

        // Secondary crisp crisscrossing hairline stress fractures radiating off major fault lines.
        vec2 cMinor = VoronoiCrack((rot113 * p) * 0.52 + warpFine * 0.38);
        float minorCrack = (1.0 - smoothstep(0.0018, 0.0110 + crackAa * 1.1, cMinor.x))
                         * (0.34 + 0.66 * majorHalo) * distFadeMid;

        // Fine near-field hairline ice splinters & internal craze fractures.
        float splinterRaw = abs(Fbm3((rot161 * p) * 1.95 + warpFine * 1.10) - 0.5);
        float splinterCrack = pow(1.0 - smoothstep(0.0, 0.014 + crackAa * 0.35, splinterRaw), 2.5) * 0.44 * distFadeFine;

        float crispCrack = clamp(max(majorCrack, max(minorCrack * 0.80, splinterCrack)), 0.0, 1.0);

        // Localized wind-swept thin frost & hoarfrost patches (keeps broad black-ice panes mirror-clear).
        float frostNoiseA = Fbm3((rot64 * p) * 0.13 + warpMacro * 0.85);
        float frostNoiseB = Fbm3((rot209 * p) * 0.46 - warpFine * 0.65);
        float frostMottle = smoothstep(0.62, 0.88, frostNoiseA * 0.66 + frostNoiseB * 0.34);
        frostMottle = clamp(frostMottle * 0.65 + majorHalo * 0.12 * frostNoiseB, 0.0, 0.70);

        // Subtle crack-bevel micro-normal relief while keeping clear mirror panes razor-flat (normal.y >= 0.995).
        vec3 microN = RotatedNoiseGrad(p, rot113, 0.80, vec2(1.0, 0.78), vec2(0.0), warpMacro * 0.35, 0.0022, footprint);
        vec2 iceGrad = microN.yz * (0.18 + 0.82 * max(frostMottle, crispCrack)) * distFadeMid * nStrength;
        vec3 iceNormal = SafeUnit(geomNormal - vec3(iceGrad.x, 0.0, iceGrad.y), vec3(0.0, 1.0, 0.0));
        if (iceNormal.y < 0.995) {
            iceNormal = SafeUnit(vec3(iceNormal.x, 0.995, iceNormal.z), vec3(0.0, 1.0, 0.0));
        }

        float ndv = clamp(dot(iceNormal, V), 0.001, 1.0);
        fresnel = pow(1.0 - ndv, 4.0);

        // Deep obsidian black-ice mirror: low diffuse body + balanced cool-neutral F0 so overhead SSR
        // cleanly reflects the Stargate ice-blue ring, aurora mist, and purple-red polar flowers,
        // while hairline white cracks stay crisp & frosty without blowing out into neon veins.
        float plateShade = 0.88 + 0.22 * cMajor.y;
        float depthVariation = Fbm3(p * 0.085 + vec2(-3.1, 6.4));
        vec3 abyssIce       = vec3(0.068, 0.100, 0.155);
        vec3 shelfIce       = vec3(0.112, 0.158, 0.228);
        vec3 deepCyanEcho   = vec3(0.042, 0.145, 0.235);
        vec3 shallowTealRef = vec3(0.095, 0.245, 0.365);
        vec3 frostCol       = vec3(0.46, 0.56, 0.68);
        vec3 crackWhite     = vec3(0.68, 0.78, 0.88);

        vec3 iceAlbedo = mix(abyssIce, shelfIce, smoothstep(0.18, 0.84, depthVariation)) * plateShade;
        iceAlbedo = mix(iceAlbedo, deepCyanEcho, deepFissure * 0.34);
        iceAlbedo = mix(iceAlbedo, shallowTealRef, shallowFissure * 0.28);
        iceAlbedo = mix(iceAlbedo, frostCol, frostMottle * 0.20);
        iceAlbedo = mix(iceAlbedo, crackWhite, crispCrack * 0.62);
        iceAlbedo *= mix(vec3(1.0), clamp(vColorTint.rgb, vec3(0.72), vec3(1.18)), 0.20);

        // Subtle reflected northern Stargate ice-cyan & Cresson violet sky sheen (strictly AnimationTime-driven).
        vec3 R = reflect(-V, iceNormal);
        float northAlign = smoothstep(0.08, -0.42, R.z) * smoothstep(0.00, 0.16, R.y) * (1.0 - smoothstep(0.60, 0.95, R.y));
        float refAz = R.x * 2.4 + t * 0.042;
        float refRay = Fbm3(vec2(refAz * 2.2, R.y * 1.6 - t * 0.024));
        float refMask = smoothstep(0.32, 0.86, refRay) * northAlign * (1.0 - crispCrack * 0.65);
        vec3 refAuroraCol = mix(vec3(0.14, 0.70, 0.98), vec3(0.58, 0.28, 0.96), smoothstep(0.10, 0.42, R.y));
        vec3 auroraSheen = refAuroraCol * (refMask * (0.05 + 0.16 * fresnel));

        finalAlbedo = iceAlbedo;
        finalNormal = iceNormal;
        // Strictly glossy mirror range [0.045, 0.090]: clear black ice ~0.045 for razor-crisp SSR, frost/cracks up to ~0.090.
        finalRoughness = clamp(0.045 + frostMottle * 0.032 + crispCrack * 0.026 + farHorizonFade * 0.004, 0.045, 0.090);
        // Clear black ice holds strong mirror reflectivity while fine cracks stay controlled (never neon white under LTC).
        finalMetallic = clamp(mix(0.76, 0.62, fresnel) * (1.0 - frostMottle * 0.42 - crispCrack * 0.48), 0.18, 0.78);
        finalEmission = vec3(0.002, 0.007, 0.016) * (0.35 + 0.65 * fresnel) + auroraSheen;
    } else if (uWaterStyle == 1) {
        if (uPolarWater != 0) {
            // Sami black-ice glacial mirror pool: frozen glassy abyssal ice-blue mirror with crisp aurora/Cresson SSR.
            vec3 i1 = RotatedNoiseGrad(p, rot37,  0.46, vec2(1.0, 0.72), vec2(0.0), vec2(0.0), 0.0052, footprint);
            vec3 i2 = RotatedNoiseGrad(p, rot113, 1.15, vec2(1.0, 0.64), vec2(0.0),
                                       vec2(i1.x * 0.42, -i1.x * 0.35), 0.0032, footprint);
            vec2 iceGrad = (i1.yz * (0.55 + 0.45 * distFadeMid) + i2.yz * distFadeFine) * nStrength;
            vec3 iceNormal = SafeUnit(geomNormal - vec3(iceGrad.x, 0.0, iceGrad.y), geomNormal);
            if (iceNormal.y < 0.982) {
                iceNormal = SafeUnit(vec3(iceNormal.x, 0.982, iceNormal.z), vec3(0.0, 1.0, 0.0));
            }
            float iceMicro = clamp(length(iceGrad) * 28.0, 0.0, 1.0);
            float ndv = clamp(dot(iceNormal, V), 0.001, 1.0);
            fresnel = pow(1.0 - ndv, 4.0);

            // Deep translucent polar black-ice depth + crisp fine internal glacial fracture lines.
            float depthNoise = Fbm3(p * 0.36 + vec2(5.1, -3.4));
            float veinA = abs(Fbm3(p * 2.65 + vec2(i1.x * 1.15, -i2.x * 1.15)) - 0.5);
            float veinB = abs(Fbm3(p * 5.20 - vec2(i2.x * 0.85,  i1.x * 0.85)) - 0.5);
            float frostVein = max(
                pow(1.0 - smoothstep(0.0, 0.022, veinA), 2.4),
                pow(1.0 - smoothstep(0.0, 0.018, veinB), 2.6) * 0.55
            ) * distFadeMid;
            vec3 abyssBlackIce = vec3(0.024, 0.060, 0.125);
            vec3 glacialShelf  = vec3(0.062, 0.130, 0.228);
            vec3 veinTint      = vec3(0.26, 0.50, 0.68);
            vec3 iceAlbedo = mix(abyssBlackIce, glacialShelf, smoothstep(0.20, 0.84, depthNoise));
            iceAlbedo = mix(iceAlbedo, veinTint, frostVein * 0.22);
            iceAlbedo *= mix(vec3(1.0), clamp(vColorTint.rgb, vec3(0.60), vec3(1.20)), 0.32);

            // Reflected northern aurora sheen aligned to mirror reflection vector R (transparent aurora draws post-SSR).
            vec3 R = reflect(-V, iceNormal);
            float northAlign = smoothstep(-0.02, -0.45, R.z) * smoothstep(0.01, 0.18, R.y) * (1.0 - smoothstep(0.55, 0.92, R.y));
            float refAz = R.x * 2.6 + t * 0.055;
            float refRay = Fbm3(vec2(refAz * 2.4, R.y * 1.8 - t * 0.035));
            float refWave = 0.5 + 0.5 * sin(refAz * 5.2 + refRay * 3.2);
            float refMask = smoothstep(0.28, 0.82, refRay * 0.65 + refWave * 0.35) * northAlign;
            vec3 refAuroraCol = mix(vec3(0.08, 0.88, 0.72), vec3(0.52, 0.26, 0.96), smoothstep(0.10, 0.42, R.y));
            vec3 auroraReflection = refAuroraCol * (refMask * (0.14 + 0.34 * fresnel));

            finalAlbedo = iceAlbedo;
            finalNormal = iceNormal;
            finalRoughness = clamp(mix(0.045, 0.058, iceMicro) + frostVein * 0.024 + farHorizonFade * 0.005, 0.045, 0.085);
            finalMetallic = mix(0.76, 0.60, fresnel);
            finalEmission = vec3(0.006, 0.016, 0.030) * (0.45 + 0.55 * fresnel) + auroraReflection;
        } else {
            // Dahuang mirror water terrace ("天空之镜"): ultra-calm ink-jade sky-reflecting paddy surface.
            // Broad, gentle breeze ripples with zero high-frequency sparkle so SSR + sky IBL mirror stays unbroken.
            vec3 m1 = RotatedNoiseGrad(p, rot37,  0.38, vec2(1.0, 0.66), vec2( t * 0.040, -t * 0.026),
                                       vec2(0.0), 0.0085, footprint);
            vec3 m2 = RotatedNoiseGrad(p, rot113, 0.84, vec2(1.0, 0.74), vec2(-t * 0.055,  t * 0.036),
                                       vec2(m1.x * 0.45, -m1.x * 0.36), 0.0055, footprint);
            vec3 m3 = RotatedNoiseGrad(p, rot209, 1.62, vec2(1.0, 0.80), vec2( t * 0.072,  t * 0.048),
                                       vec2(-m2.x * 0.35, m1.x * 0.30), 0.0028, footprint);

            vec2 breezeGrad = (m1.yz * (0.50 + 0.50 * distFadeMid)
                             + m2.yz * distFadeMid
                             + m3.yz * distFadeFine) * nStrength;

            vec3 mirrorNormal = SafeUnit(geomNormal - vec3(breezeGrad.x, 0.0, breezeGrad.y), geomNormal);
            if (mirrorNormal.y < 0.972) {
                mirrorNormal = SafeUnit(vec3(mirrorNormal.x, 0.972, mirrorNormal.z), vec3(0.0, 1.0, 0.0));
            }

            float breezeEnergy = clamp(length(breezeGrad) * 24.0, 0.0, 1.0);
            float ndv = clamp(dot(mirrorNormal, V), 0.001, 1.0);
            fresnel = pow(1.0 - ndv, 4.0);

            // Ink-stone mirror pond ("映枫水镜池"): deep calm ink-slate water body maximizes crisp SSR reflections
            // of white walls, dark tiles, crimson maples, and drifting cloud veils from RTS overhead angles.
            float depthNoise = Fbm3(p * 0.30 + vec2(3.7, -2.1));
            vec3 deepInkMirror    = vec3(0.14, 0.18, 0.22);
            vec3 shallowInkMirror = vec3(0.22, 0.27, 0.31);
            vec3 mirrorAlbedo = mix(deepInkMirror, shallowInkMirror, smoothstep(0.18, 0.82, depthNoise));
            mirrorAlbedo *= mix(vec3(1.0), clamp(vColorTint.rgb, vec3(0.55), vec3(1.25)), 0.30);

            finalAlbedo = mirrorAlbedo;
            finalNormal = mirrorNormal;
            // Strict mirror roughness range [0.045, 0.068] for razor-crisp maple/eaves/cloud reflections.
            finalRoughness = clamp(mix(0.045, 0.062, breezeEnergy) + farHorizonFade * 0.006, 0.045, 0.068);
            finalMetallic = mix(0.68, 0.54, fresnel);
            finalEmission = vec3(0.0);
        }
    } else {
        // 1) Multi-scale non-orthogonal rotated + domain-warped organic ocean gradient noise (zero periodic sine grid).
        // Layer 1: Broad wind swells (~2.2m - 6.0m scale) suited for overview & bay reflections.
        vec3 n1a = RotatedNoiseGrad(p, rot37,  0.36, vec2(1.0, 0.64), vec2( t * 0.26, -t * 0.15),
                                    vec2(0.0), 0.120, footprint);
        vec3 n1b = RotatedNoiseGrad(p, rot113, 0.60, vec2(1.0, 0.72), vec2(-t * 0.30,  t * 0.22),
                                    vec2(n1a.x * 0.65, -n1a.x * 0.48), 0.094, footprint);
        vec2 gLayer1 = n1a.yz + n1b.yz;

        // Layer 2: Organic mid-scale chop (~0.8m - 1.5m), domain-warped by broad swell height.
        vec3 n2a = RotatedNoiseGrad(p, rot161, 1.28, vec2(1.0, 0.70), vec2( t * 0.44,  t * 0.30),
                                    vec2(n1a.x * 0.78, n1b.x * 0.68), 0.060, footprint);
        vec3 n2b = RotatedNoiseGrad(p, rot64,  1.68, vec2(1.0, 0.76), vec2(-t * 0.50, -t * 0.26),
                                    vec2(-n1b.x * 0.68, n2a.x * 0.56), 0.042, footprint);
        vec2 gLayer2 = n2a.yz + n2b.yz;

        // Layer 3: Subtle near-field micro-ripples (light slope + smooth distance/Nyquist fade).
        vec3 n3 = RotatedNoiseGrad(p, rot209, 3.05, vec2(1.0, 0.82), vec2( t * 0.62, -t * 0.44),
                                   vec2(n2a.x * 0.55, -n2b.x * 0.48), 0.018, footprint);
        vec2 gLayer3 = n3.yz;

        vec2 rippleGrad = (gLayer1 * (0.42 + 0.58 * distFadeMid)
                         + gLayer2 * distFadeMid
                         + gLayer3 * distFadeFine) * nStrength;

        vec3 waterNormal = SafeUnit(geomNormal - vec3(rippleGrad.x, 0.0, rippleGrad.y), geomNormal);
        if (waterNormal.y < 0.30) {
            waterNormal = SafeUnit(vec3(waterNormal.x, 0.30, waterNormal.z), vec3(0.0, 1.0, 0.0));
        }

        float chopEnergy = clamp(length(rippleGrad) * 3.0, 0.0, 1.0);

        // 2) Deep Iberian ocean optics: Fresnel response + wave-crest teal subsurface scattering approximation.
        vec2 bCenter = 0.5 * (uBoardBoundsMinMax.xy + uBoardBoundsMinMax.zw);
        float radialDist = length(p - bCenter);
        float abyssFade = smoothstep(14.0, 66.0, radialDist);

        float ndv = clamp(dot(waterNormal, V), 0.001, 1.0);
        fresnel = pow(1.0 - ndv, 4.0);

        vec3 abyssColor = vec3(0.007, 0.022, 0.040);
        vec3 bodyColor  = vec3(0.014, 0.052, 0.084);
        vec3 sssColor   = vec3(0.028, 0.160, 0.178);

        float crestHeight = smoothstep(-0.35, 0.88, vWaveHeight);
        float backScatter = pow(clamp(dot(V, -L), 0.0, 1.0), 3.0);
        float sssFactor = crestHeight * (0.28 + 0.46 * fresnel + 0.36 * backScatter) * (1.0 - 0.55 * abyssFade);

        vec3 waterAlbedo = mix(abyssColor, bodyColor, (0.36 + 0.64 * crestHeight) * (1.0 - 0.45 * abyssFade));
        waterAlbedo = mix(waterAlbedo, sssColor, clamp(sssFactor * 0.58, 0.0, 0.62));
        // Softly blend instance tint without introducing a hard ring jump across tiled edges.
        waterAlbedo *= mix(vec3(1.0), clamp(vColorTint.rgb, vec3(0.45), vec3(1.25)), 0.22);
        waterAlbedo *= mix(1.0, 0.72, fresnel);

        // 3) Dynamic shoreline breaking foam (around board breakwater) + open-ocean Gerstner crest whitecaps.
        float boardSdf = BoardBoxSdf(p, uBoardBoundsMinMax);

        float lacyLarge = Fbm3(p * 1.10 + vec2(t * 0.24, -t * 0.18));
        float lacyFine  = Fbm3(p * 4.40 + vec2(-t * 0.42, t * 0.34) + vec2(lacyLarge * 1.65, -lacyLarge * 1.25));
        float lacyWeb   = smoothstep(0.42, 0.78, lacyFine * 0.74 + lacyLarge * 0.26);

        // Shoreline band spans both inset seawall faces (boardSdf ~ -0.5) and outer breakwater apron (boardSdf ~ +0.0..+1.8).
        float shoreEnvelope = smoothstep(-1.05, -0.45, boardSdf) * (1.0 - smoothstep(0.05, 1.75, boardSdf));
        float wallContact   = smoothstep(-0.92, -0.44, boardSdf) * (1.0 - smoothstep(-0.18, 0.62, boardSdf));

        // Animated surging wash fronts rolling inward and breaking into crisp lacy streaks along the stone seawall.
        float surgeA = 0.5 + 0.5 * sin(boardSdf * 5.4 + t * 2.25 + lacyLarge * 3.8);
        float surgeB = 0.5 + 0.5 * sin(boardSdf * 9.2 + t * 3.20 - lacyFine * 2.8 + 1.9);
        float surgeFront = smoothstep(0.24, 0.86, 0.60 * surgeA + 0.40 * surgeB);

        float shoreFoam = clamp(
            wallContact * (0.28 + 0.72 * lacyWeb) * (0.65 + 0.35 * surgeA) +
            shoreEnvelope * surgeFront * lacyWeb * 0.92,
            0.0, 1.0
        );

        // Open-ocean Gerstner crest foam streaks (forming on steep rolling crests, fading gracefully at horizon).
        float crestLacy = smoothstep(0.40, 0.80, lacyFine * 0.76 + lacyLarge * 0.24);
        float crestFoam = smoothstep(0.38, 0.88, vWaveCrest) * crestLacy * 0.62 * (1.0 - farHorizonFade * 0.72);

        // Subtle swirling harbor foam wisps near mid-bay chop.
        float chopWhisp = smoothstep(0.62, 0.94, vWaveCrest * 0.62 + n2a.x * 0.42) * lacyWeb * 0.20 * (1.0 - farHorizonFade);

        foamMask = clamp(max(shoreFoam * 0.84, max(crestFoam, chopWhisp)), 0.0, 0.88);

        vec3 foamAlbedo = vec3(0.54, 0.68, 0.74);
        finalAlbedo = mix(waterAlbedo, foamAlbedo, foamMask);

        // Broad glossy water roughness (0.115..0.195) yields cohesive flowing reflection ribbons without dotted noise;
        // foam rises to matte 0.74 (in 0.65..0.80 range).
        float waterRoughness = clamp(mix(0.118, 0.192, chopEnergy) + farHorizonFade * 0.042, 0.115, 0.24);
        finalRoughness = mix(waterRoughness, 0.74, foamMask);
        finalMetallic  = mix(0.02, 0.0, foamMask);

        // Keep foam froth slightly softer in micro-normal slope than glossy liquid water.
        finalNormal = SafeUnit(mix(waterNormal, geomNormal, foamMask * 0.42), geomNormal);

        // Restrained subsurface crest lift (strictly below Bloom threshold so crests glow organically without blooming).
        finalEmission = sssColor * (sssFactor * 0.13 * (1.0 - foamMask));
    }

    if (uWriteGBuffer) {
        OutAlbedoAo = vec4(finalAlbedo, 1.0);
        OutNormalRoughness = vec4(finalNormal, finalRoughness);
        OutEmissiveMetallic = vec4(finalEmission, finalMetallic);

        vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
        vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
        OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
        return;
    }

    // Forward / Portal capture fallback path (self-contained, zero extra sampler dependencies).
    vec3 H = SafeUnit(V + L, finalNormal);
    float ndl = max(dot(finalNormal, L), 0.0);
    float ndh = max(dot(finalNormal, H), 0.0);
    float specPow = mix(96.0, 12.0, finalRoughness);
    float spec = pow(ndh, specPow) * mix(0.55, 0.08, finalRoughness) * ndl;
    vec3 skyReflect = (uWaterStyle == 2)
        ? mix(vec3(0.05, 0.13, 0.25), vec3(0.30, 0.54, 0.78), fresnel)
        : ((uWaterStyle == 1)
            ? ((uPolarWater != 0)
                ? mix(vec3(0.06, 0.14, 0.26), vec3(0.24, 0.52, 0.68), fresnel)
                : mix(vec3(0.16, 0.20, 0.24), vec3(0.62, 0.68, 0.73), fresnel))
            : mix(vec3(0.04, 0.08, 0.14), vec3(0.16, 0.24, 0.34), fresnel));
    float skyWeight = (uWaterStyle == 2) ? 0.84 : ((uWaterStyle == 1) ? 0.78 : 0.55);
    vec3 lit = finalAlbedo * (0.32 + 0.68 * ndl) + skyReflect * fresnel * (1.0 - foamMask) * skyWeight
             + vec3(0.75, 0.84, 0.92) * spec + finalEmission;
    OutAlbedoAo = vec4(lit, 1.0);
}
