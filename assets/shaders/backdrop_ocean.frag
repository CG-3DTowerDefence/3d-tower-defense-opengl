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

    if (uWaterStyle == 1) {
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

        // Ink-jade sky mirror: cool silver-celadon F0 reflectance reveals crisp SSR + sky IBL even from overhead RTS angles,
        // while keeping the diffuse water body deep, serene ink-jade (zero foam).
        float depthNoise = Fbm3(p * 0.30 + vec2(3.7, -2.1));
        vec3 deepInkMirror    = vec3(0.22, 0.27, 0.31);
        vec3 shallowInkMirror = vec3(0.32, 0.38, 0.42);
        vec3 mirrorAlbedo = mix(deepInkMirror, shallowInkMirror, smoothstep(0.18, 0.82, depthNoise));
        mirrorAlbedo *= mix(vec3(1.0), clamp(vColorTint.rgb, vec3(0.55), vec3(1.25)), 0.30);

        finalAlbedo = mirrorAlbedo;
        finalNormal = mirrorNormal;
        // Strict mirror roughness range [0.045, 0.078] for crisp sky/cloud/vermilion/gilded reflections.
        finalRoughness = clamp(mix(0.045, 0.070, breezeEnergy) + farHorizonFade * 0.008, 0.045, 0.078);
        finalMetallic = mix(0.60, 0.46, fresnel);
        finalEmission = vec3(0.0);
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
    vec3 skyReflect = (uWaterStyle == 1)
        ? mix(vec3(0.16, 0.20, 0.24), vec3(0.62, 0.68, 0.73), fresnel)
        : mix(vec3(0.04, 0.08, 0.14), vec3(0.16, 0.24, 0.34), fresnel);
    float skyWeight = (uWaterStyle == 1) ? 0.78 : 0.55;
    vec3 lit = finalAlbedo * (0.32 + 0.68 * ndl) + skyReflect * fresnel * (1.0 - foamMask) * skyWeight
             + vec3(0.75, 0.84, 0.92) * spec + finalEmission;
    OutAlbedoAo = vec4(lit, 1.0);
}
