#version 450 core
#include "wboit.glsl"

// MaterialLibrary::Bind units: 7=BaseColor, 8=MetallicRoughness, 9=NormalMap, 10=Occlusion, 11=Emissive
layout(binding = 7) uniform sampler2D uBaseColor;
layout(binding = 8) uniform sampler2D uMetallicRoughness;
layout(binding = 9) uniform sampler2D uNormalMap;
layout(binding = 11) uniform sampler2D uEmissiveMap;

in vec3 vWorldPosition;
in vec3 vLocalPosition;
in vec3 vWorldNormal;
in vec2 vUv;
in vec4 vWorldTangent;

uniform vec3 uEye = vec3(0.0, 10.0, 10.0);
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);
uniform vec3 uSunColor = vec3(2.8, 2.75, 2.68);
uniform float uAnimationTime = 0.0;
uniform vec4 uTint = vec4(1.0);
uniform vec4 uBaseColorFactor = vec4(1.0);
uniform vec4 uMaterialFactors = vec4(0.0, 0.15, 1.0, 1.0);
uniform vec3 uEmissiveFactor = vec3(0.0);
uniform int uHasEmissiveTexture = 0;
uniform int uHasEmissiveOverride = 0;
uniform vec3 uEmissiveOverride = vec3(0.0);
uniform int uHoloStyle = 0;   // 0 = holo_ring (orbital ring / data screen), 1 = glass_curtain (vacuum optical glass)
uniform int uHoloSubKind = 0; // 0 = orbital ring, 1 = floating RHINE LAB data screen
uniform float uPulse = 1.0;
uniform float uPulsePhase = 0.0;
uniform int uPartIndex = 0;

vec3 SafeNorm(vec3 v, vec3 fallback) {
    float l2 = dot(v, v);
    return l2 > 1e-10 ? (v * inversesqrt(l2)) : fallback;
}

vec3 UnpackWorldNormal(vec3 geomN) {
    vec3 n = SafeNorm(geomN, vec3(0.0, 1.0, 0.0));
    vec3 t = vWorldTangent.xyz - n * dot(n, vWorldTangent.xyz);
    if (dot(t, t) < 1e-8) {
        return n;
    }
    t = normalize(t);
    vec3 b = cross(n, t) * (vWorldTangent.w < 0.0 ? -1.0 : 1.0);
    vec3 m = texture(uNormalMap, vUv).xyz * 2.0 - 1.0;
    float scale = clamp(uMaterialFactors.z, 0.0, 1.5);
    m.xy *= scale;
    return SafeNorm(t * m.x + b * m.y + n * max(m.z, 0.25), n);
}

// Antialiased hairline centered at dist == 0 with half-width hw and derivative fw.
float AaLine(float dist, float hw, float fw) {
    float w = max(fw * 1.15, 1e-4);
    return 1.0 - smoothstep(max(hw - w, 0.0), hw + w, abs(dist));
}

// Antialiased grid line at integer boundaries of coord.
float AaGrid(float coord, float hw, float fw) {
    float f = fract(coord);
    float d = min(f, 1.0 - f);
    float w = max(fw * 1.15, 1e-4);
    return 1.0 - smoothstep(max(hw - w, 0.0), hw + w, d);
}

void main() {
    vec3 V = SafeNorm(uEye - vWorldPosition, vec3(0.0, 1.0, 0.0));
    vec3 L = SafeNorm(uLightDirection, vec3(0.0, 1.0, 0.0));
    vec3 rawN = UnpackWorldNormal(vWorldNormal);
    vec3 N = gl_FrontFacing ? rawN : -rawN;
    float ndv = clamp(abs(dot(N, V)), 0.001, 1.0);

    vec3 texBase = texture(uBaseColor, vUv).rgb * uBaseColorFactor.rgb * uTint.rgb;
    vec3 texEmissive = (uHasEmissiveTexture != 0) ? texture(uEmissiveMap, vUv).rgb : vec3(0.0);
    float emLuma = max(texEmissive.r, max(texEmissive.g, texEmissive.b));

    if (uHoloStyle == 1) {
        // =====================================================================
        // Style 1: Rhine Lab Vacuum Optical Glass Curtain Wall & Dome Skylight
        // Physical Schlick Fresnel (F0 = 0.04): crystal-clear straight-on view,
        // luminous stratospheric cold-blue & sharp solar glint at grazing angles,
        // micro-antialiased architectural panel seams & cool-cyan edge refraction.
        // =====================================================================
        const float kF0 = 0.04;
        float oneMinusNdv = 1.0 - ndv;
        float fresnel = kF0 + (1.0 - kF0) * pow(oneMinusNdv, 5.0);
        float edgeGlow = pow(oneMinusNdv, 2.6);

        // Outer-space deep-cosmos & subtle red/gold/azure nebula horizon bounce reflection on vacuum glass.
        vec3 R = reflect(-V, N);
        float skyUp = smoothstep(-0.25, 0.55, R.y);
        float horizonBand = exp(-pow((R.y + 0.08) * 4.5, 2.0));
        vec3 nebulaBounce = vec3(0.22, 0.14, 0.24);
        vec3 spaceRim     = vec3(0.16, 0.34, 0.62);
        vec3 spaceZenith  = vec3(0.015, 0.025, 0.055);
        vec3 envRefl = mix(nebulaBounce, spaceZenith, skyUp);
        envRefl = mix(envRefl, spaceRim, horizonBand * 0.52);
        // Razor-sharp solar Mie glint in reflection direction.
        float rDotL = max(dot(R, L), 0.0);
        envRefl += vec3(1.00, 0.94, 0.84) * pow(rDotL, 28.0) * 0.36;

        // Sharp architectural vacuum glass solar specular reflection (dual-lobe).
        vec3 H = SafeNorm(L + V, N);
        float ndh = max(dot(N, H), 0.0);
        float specPinpoint = pow(ndh, 360.0) * 2.40;
        float specSheen    = pow(ndh, 44.0) * 0.16;
        vec3 sunSafe = min(uSunColor, vec3(3.10));
        vec3 sunSpec = sunSafe * (specPinpoint + specSheen * (0.45 + 0.55 * fresnel));

        // Ultra-fine antialiased architectural panel mullion/silicone gasket micro-seams + crisp star-blue edge refraction.
        float du = max(fwidth(vUv.x), 1e-4);
        float dv = max(fwidth(vUv.y), 1e-4);
        float seamU = AaGrid(vUv.x * 2.0, 0.011, du * 2.0);
        float seamV = AaGrid(vUv.y * 3.0, 0.012, dv * 3.0);
        float seamMask = clamp(max(seamU, seamV), 0.0, 1.0);

        float haloU = AaGrid(vUv.x * 2.0, 0.032, du * 2.0);
        float haloV = AaGrid(vUv.y * 3.0, 0.034, dv * 3.0);
        float bevelBlueHalo = clamp(max(haloU, haloV) - seamMask, 0.0, 1.0);

        // Dark-space anti-reflective optical tint (crystal clear in vacuum).
        vec3 arTint = mix(vec3(0.24, 0.44, 0.72), texBase, 0.28);
        vec3 azureRefract = vec3(0.26, 0.68, 1.00);
        vec3 gasketColor = vec3(0.10, 0.12, 0.16);

        vec3 reflColor = mix(arTint * 0.38, envRefl * 1.15, clamp(0.32 + fresnel * 1.25, 0.0, 1.0));
        vec3 glassColor = reflColor
                        + sunSpec * 1.20
                        + azureRefract * (edgeGlow * 0.28 + bevelBlueHalo * 0.26 + emLuma * 0.12);
        glassColor = mix(glassColor, gasketColor, seamMask * 0.76);

        // Straight-on stays crystal transparent (~0.065) against pitch-black space;
        // grazing Fresnel edges, dark titanium mullions, and solar glints define crisp curvature.
        float alpha = mix(0.065, 0.58, clamp(fresnel * 1.20, 0.0, 1.0))
                    + edgeGlow * 0.06
                    + seamMask * 0.28
                    + bevelBlueHalo * 0.05
                    + clamp(specPinpoint * 0.26, 0.0, 0.28);
        alpha = clamp(alpha, 0.06, 0.76);
        WriteTransparent(min(glassColor, vec3(3.2)), alpha, clamp(alpha * 0.26, 0.05, 0.22));
        return;
    }

    // =========================================================================
    // Style 0: Rhine Lab Lonetrail Precision Swiss Sci-Fi Holograms
    // Strictly AnimationTime-driven (exact zero pause drift).
    // =========================================================================
    float t = uAnimationTime;
    float partF = float(uPartIndex);
    float du = max(fwidth(vUv.x), 1e-4);
    float dv = max(fwidth(vUv.y), 1e-4);
    float fresnel = pow(1.0 - ndv, 1.85);
    float pulse = clamp(uPulse, 0.68, 1.24);

    // Signature Rhine Lab Lonetrail Tri-Color Deep-Space Palette (zero greenish tint!):
    // Radiant Amber-Gold primary vernier + pure Deep-Space Ice-Blue orbital tracks + razor Crimson-Red alignment marks.
    const vec3 kAmberGold   = vec3(1.00, 0.75, 0.24);
    const vec3 kIvoryGold   = vec3(1.00, 0.93, 0.74);
    const vec3 kIceAzure    = vec3(0.20, 0.68, 1.00);
    const vec3 kCrimsonRed  = vec3(1.00, 0.24, 0.16);

    if (uHoloSubKind == 1) {
        // ---------------------------------------------------------------------
        // Sub-kind 1: Floating Curved RHINE LAB Transparent Telemetry Data Screen
        // ---------------------------------------------------------------------
        float u = clamp(vUv.x, 0.0, 1.0);
        float v = clamp(vUv.y, 0.0, 1.0);

        if (uPartIndex == 2) {
            // Top & bottom Lonetrail vermilion-crimson structural bracket rails.
            float coreRail = AaLine(v - 0.5, 0.12, dv);
            float endBracket = smoothstep(0.14, 0.08, u) + smoothstep(0.86, 0.92, u);
            float dashTick = AaGrid(u * 28.0 - t * 0.18, 0.08, du * 28.0) * smoothstep(0.18, 0.35, v) * smoothstep(0.82, 0.65, v);
            float scan = exp(-pow((fract(u - t * 0.14 + uPulsePhase * 0.2) - 0.5) * 6.0, 2.0));
            vec3 railColor = mix(kCrimsonRed, kIvoryGold, clamp(coreRail * 0.40 + scan * 0.42, 0.0, 0.82));
            float lineWeight = clamp(0.28 + coreRail * 0.72 + endBracket * 0.32 + dashTick * 0.22, 0.0, 1.35);
            vec3 color = railColor * (0.98 + 0.35 * fresnel + 0.45 * scan) * pulse;
            float alpha = clamp(0.14 + lineWeight * 0.52 + fresnel * 0.10, 0.10, 0.84);
            WriteTransparent(min(color, vec3(2.15)), alpha, clamp(alpha * 0.55, 0.10, 0.48));
            return;
        }

        // Precision outer double-border frame & Swiss coordinate grid.
        float borderOuter = max(AaLine(u - 0.015, 0.005, du), AaLine(u - 0.985, 0.005, du));
        borderOuter = max(borderOuter, max(AaLine(v - 0.025, 0.006, dv), AaLine(v - 0.975, 0.006, dv)));
        float borderInner = max(AaLine(u - 0.036, 0.0025, du), AaLine(u - 0.964, 0.0025, du)) * 0.52;
        borderInner = max(borderInner, max(AaLine(v - 0.055, 0.003, dv), AaLine(v - 0.945, 0.003, dv)) * 0.52);

        // Subtle optical grid + fine latitude/longitude vernier graduation ticks along top & bottom edges.
        float gridU = AaGrid(u * 12.0, 0.012, du * 12.0);
        float gridV = AaGrid(v * 7.0, 0.014, dv * 7.0);
        float fineGrid = max(gridU, gridV) * 0.15;

        float rulerBand = step(0.03, v) * step(v, 0.10) + step(0.90, v) * step(v, 0.97);
        float vernier = AaGrid(u * 48.0, 0.07, du * 48.0) * clamp(rulerBand, 0.0, 1.0);
        float majorTick = AaGrid(u * 8.0, 0.032, du * 8.0) * (step(0.03, v) * step(v, 0.14) + step(0.86, v) * step(v, 0.97));

        // Precision orbital crosshair reticle on left telemetry bay (u ~ 0.28, v ~ 0.52).
        vec2 rc = (vec2(u, v) - vec2(0.28, 0.52)) * vec2(1.65, 1.0);
        float rDist = length(rc);
        float rAng = atan(rc.y, rc.x);
        float retRing = AaLine(rDist - 0.24, 0.0055, max(du, dv) * 1.4);
        float retDash = AaLine(rDist - 0.17, 0.004, max(du, dv) * 1.4) * step(0.0, sin(rAng * 12.0 + t * 0.65));
        float crossH = AaLine(rc.y, 0.0035, dv) * smoothstep(0.32, 0.30, abs(rc.x)) * smoothstep(0.04, 0.06, abs(rc.x));
        float crossV = AaLine(rc.x, 0.0035, du * 1.65) * smoothstep(0.32, 0.30, abs(rc.y)) * smoothstep(0.04, 0.06, abs(rc.y));
        float reticle = clamp(retRing + retDash * 0.8 + crossH + crossV, 0.0, 1.0);

        // Live orbital altitude waveform trace in lower-right bay.
        float inWaveBox = step(0.46, u) * step(u, 0.93) * step(0.16, v) * step(v, 0.42);
        float waveY = 0.29 + 0.065 * sin(u * 26.0 - t * 1.35 + uPulsePhase)
                           + 0.025 * cos(u * 54.0 + t * 0.85);
        float waveLine = AaLine(v - waveY, 0.0055, dv) * inWaveBox;

        // Smooth horizontal radar telemetry sweep bar.
        float sweepPos = fract(t * 0.13 + uPulsePhase * 0.27);
        float sweepBand = exp(-pow((u - sweepPos) * 18.0, 2.0));
        float microScan = 0.92 + 0.08 * sin(v * 180.0 - t * 2.2);

        // Crisp crimson telemetry lock-on accent ticks on reticle & corner markers.
        float crimsonAccent = clamp(
            AaLine(rDist - 0.24, 0.0075, max(du, dv) * 1.4) * step(0.86, cos(rAng * 4.0 - t * 0.45)) +
            majorTick * 0.45 * step(0.86, v),
            0.0, 1.0
        );

        vec3 baseTone = (uPartIndex == 1) ? kAmberGold : kIceAzure;
        vec3 holoTone = baseTone * clamp(uTint.rgb, vec3(0.70), vec3(1.25));

        float graphic = clamp(
            borderOuter * 0.95 + borderInner + fineGrid + vernier * 0.45 + majorTick * 0.72 +
            reticle * 0.92 + waveLine * 0.96 + emLuma * 0.55,
            0.0, 1.45
        );
        vec3 color = mix(holoTone * 0.45, holoTone, clamp(graphic, 0.0, 1.0));
        color = mix(color, kAmberGold, clamp(borderOuter * 0.65 + retRing * 0.75 + majorTick * 0.45, 0.0, 0.88));
        color = mix(color, kIvoryGold, clamp(waveLine * 0.42 + borderOuter * 0.20, 0.0, 0.55));
        color = mix(color, kCrimsonRed, crimsonAccent * 0.92);
        color *= (0.84 + 0.40 * fresnel + 0.48 * sweepBand) * microScan * pulse;

        // Ultra-sheer dark-space optical film (0.042) with razor-sharp glowing etched lines (~0.76).
        float alpha = clamp((0.042 + graphic * 0.52 + sweepBand * 0.09 + fresnel * 0.12) * microScan, 0.035, 0.80);
        WriteTransparent(min(color, vec3(2.05)), alpha, clamp(alpha * 0.52, 0.08, 0.45));
        return;
    }

    // -------------------------------------------------------------------------
    // Sub-kind 0: Razor-Thin Lonetrail Tri-Color Suspended Orbital Holo Rings
    //   Part 0 = Amber-Gold main vernier graduation ring
    //   Part 1 = Pure Ice-Blue counter-drifting dashed orbital star-track
    //   Part 2 = Razor Crimson-Red alignment scale & cardinal reticles
    // -------------------------------------------------------------------------
    float v = clamp(vUv.y, 0.0, 1.0);
    float u = vUv.x;

    // 1) Ultra-fine antialiased outer/inner orbital hairline rails (crisp & slender, zero blurry bloom).
    float outerRails = max(AaLine(v - 0.04, 0.016, dv), AaLine(v - 0.96, 0.016, dv));
    float innerRails = max(AaLine(v - 0.22, 0.010, dv), AaLine(v - 0.78, 0.010, dv));

    // 2) Fine Swiss astronomical degree vernier ruler along orbital edges (96 minor / 24 mid / 8 major).
    float edgeZone = step(0.04, v) * step(v, 0.24) + step(0.76, v) * step(v, 0.96);
    float midZone  = step(0.04, v) * step(v, 0.34) + step(0.66, v) * step(v, 0.96);
    float minorTicks = AaGrid(u * 96.0, 0.08, du * 96.0) * clamp(edgeZone, 0.0, 1.0);
    float midTicks   = AaGrid(u * 24.0, 0.05, du * 24.0) * clamp(midZone, 0.0, 1.0);
    float majorTicks = AaGrid(u * 8.0, 0.028, du * 8.0) * step(0.04, v) * step(v, 0.96);

    // 3) Counter-drifting dashed orbital star-track arcs along mid-band (v = 0.38 & 0.62).
    float trackA = AaLine(v - 0.38, 0.013, dv);
    float dashA  = smoothstep(0.16, 0.22, fract(u * 20.0 + t * 0.052 + partF * 0.31))
                 * smoothstep(0.82, 0.76, fract(u * 20.0 + t * 0.052 + partF * 0.31));
    float trackB = AaLine(v - 0.62, 0.012, dv);
    float dashB  = smoothstep(0.14, 0.20, fract(u * 32.0 - t * 0.068 - partF * 0.19))
                 * smoothstep(0.64, 0.58, fract(u * 32.0 - t * 0.068 - partF * 0.19));
    float dashedTracks = max(trackA * dashA, trackB * dashB);

    // 4) Precision alignment crosshairs (+) centered at 8 orbital stations along v = 0.50.
    float cellU = fract(u * 8.0) - 0.5;
    float cellV = v - 0.5;
    float chBarV = AaLine(cellU, 0.020, du * 8.0) * smoothstep(0.24, 0.20, abs(cellV)) * smoothstep(0.04, 0.07, abs(cellV));
    float chBarH = AaLine(cellV, 0.015, dv) * smoothstep(0.15, 0.11, abs(cellU)) * smoothstep(0.025, 0.045, abs(cellU));
    float chDot  = smoothstep(0.032, 0.012, length(vec2(cellU * 1.4, cellV)));
    float crosshair = clamp(chBarV + chBarH + chDot * 0.90, 0.0, 1.0);

    // 5) Smooth dual-lobe orbital telemetry sweep light band.
    float sweepPhase = fract(u * 2.0 - t * 0.080 + uPulsePhase * 0.19 + partF * 0.37);
    float sweepBand = exp(-pow((sweepPhase - 0.5) * 9.5, 2.0));
    float fineScan = 0.94 + 0.06 * sin(v * 113.097 - t * 1.9 + partF * 1.2);

    // 6) Crisp Lonetrail Tri-Color tier assignment:
    //    Part 0 = Amber-Gold main vernier ring
    //    Part 1 = Pure Ice-Blue orbital dashed track
    //    Part 2 = Razor Crimson-Red alignment scale
    vec3 primaryTone = (uPartIndex == 2) ? kCrimsonRed : ((uPartIndex == 1) ? kIceAzure : kAmberGold);
    if (uHasEmissiveOverride != 0) {
        primaryTone = uEmissiveOverride;
    }
    primaryTone *= clamp(uTint.rgb, vec3(0.75), vec3(1.25));

    // Fine cross-tier accents: ivory-gold core highlights + pinpoint crimson station marks + ice-blue sub-track.
    float ivoryCoreMask = clamp(outerRails * 0.45 + crosshair * 0.50, 0.0, 1.0);
    float crimsonMarkMask = (uPartIndex == 2)
        ? 0.0
        : clamp(majorTicks * 0.85 + chDot * 0.95, 0.0, 1.0);
    float azureTrackMask = (uPartIndex == 0) ? (trackB * dashB * 0.85) : 0.0;

    float lineMask = clamp(
        outerRails * 1.15 + innerRails * 0.62 +
        minorTicks * 0.58 + midTicks * 0.82 + majorTicks * 1.05 +
        dashedTracks * 0.95 + crosshair * 1.00,
        0.0, 1.55
    );

    vec3 color = primaryTone * (0.72 + 0.56 * clamp(lineMask, 0.0, 1.25));
    color = mix(color, kIceAzure, azureTrackMask);
    color = mix(color, kIvoryGold, ivoryCoreMask * 0.40);
    color = mix(color, kCrimsonRed, crimsonMarkMask * 0.92);
    float radiance = (0.94 + 0.42 * fresnel + 0.62 * sweepBand) * fineScan * pulse;
    color *= radiance;

    // Ultra-sheer vacuum transparency: virtually invisible background sheet (0.022) so rings never look milky/blurry,
    // while razor-sharp hairlines, vernier ticks, and dashed tracks etch crisply (~0.70..0.90) against pitch-black space!
    float alpha = (0.022 + lineMask * 0.62 + sweepBand * 0.09 + fresnel * 0.06) * fineScan;
    alpha = clamp(alpha, 0.018, 0.90);
    WriteTransparent(min(color, vec3(2.15)), alpha, clamp(alpha * 0.58, 0.08, 0.56));
}
