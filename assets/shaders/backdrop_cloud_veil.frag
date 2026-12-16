#version 450 core

layout(binding = 5) uniform sampler2D uSceneDepth;

in vec3 vWorldPosition;
in vec3 vWorldNormal;
in vec2 vUv;
in float vBillow;

uniform vec3 uEye = vec3(0.0, 10.0, 10.0);
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);
uniform float uAnimationTime = 0.0;
uniform vec4 uBoardBoundsMinMax = vec4(-6.5, -4.0, 6.5, 4.0);
uniform vec4 uTint = vec4(1.0);
uniform vec2 uProjZ = vec2(1.0, 1.0);
uniform int uLayerIndex = 0;
uniform int uVeilStyle = 0; // 0 = cloud, 1 = aurora
uniform int uPolarMode = 0; // 0 = Yan Taoyuan ink cloud, 1 = Sami polar tundra
uniform int uStratosphereMode = 0; // 1 = Rhine Lab Lonetrail sunlit stratospheric cloud sea
uniform float uSoftDepthFade = 3.2;

layout(location = 0) out vec4 FragColor;
layout(location = 2) out float Reactive;

float LinearDepth(float d) {
    return uProjZ.y / (d * 2.0 - 1.0 + uProjZ.x);
}

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 41.27);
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

float Fbm4(vec2 p) {
    float sum = 0.0;
    float amp = 0.52;
    const mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        sum += amp * ValueNoise(p);
        p = rot * p * 2.03 + vec2(11.3, -17.1);
        amp *= 0.49;
    }
    return sum;
}

float CloudDensity(vec2 xz, float t, float layerIdx) {
    vec2 driftA = vec2(0.24, 0.090) * (1.0 + 0.28 * layerIdx) * t;
    vec2 driftB = vec2(0.40, -0.135) * (1.0 + 0.22 * layerIdx) * t;
    vec2 layerShift = vec2(layerIdx * 13.7, -layerIdx * 9.4);

    // Expressive ink-scroll curling cloud ribbons visible both from overhead overview and scenic horizon angles.
    vec2 baseCoord = xz * 0.068 + layerShift;
    vec2 warp = vec2(
        Fbm4(baseCoord * 1.28 - driftA * 0.40 + vec2(3.1, -2.4)),
        Fbm4(baseCoord * 1.28 + driftA * 0.32 + vec2(-5.8, 4.7))
    ) - 0.5;

    float macroBillow = Fbm4(baseCoord + warp * 1.90 - driftA * 0.55);
    float silkTendril = Fbm4(xz * 0.148 + layerShift * 1.4 + warp * 2.35 - driftB * 0.62);
    float combined = macroBillow * 0.58 + silkTendril * 0.42;
    return clamp(combined + 0.14 * sin(macroBillow * 6.28318), 0.0, 1.0);
}

void main() {
    vec3 p = vWorldPosition;
    vec3 viewVec = uEye - p;
    float viewDist = length(viewVec);
    vec3 V = viewDist > 1e-4 ? (viewVec / viewDist) : vec3(0.0, 1.0, 0.0);
    vec3 L = normalize(uLightDirection);

    if (uVeilStyle == 1) {
        // Flowing Sami x Cresson Northern Aurora Curtain (strictly driven by uAnimationTime, additive blended).
        float layerIdx = float(uLayerIndex);
        float t = uAnimationTime;
        float u = clamp(vUv.x, 0.0, 1.0);
        float v = clamp(vUv.y, 0.0, 1.0);

        // 1) Organic feathering at left/right ribbon ends (guaranteed 0 at u=0,1 -> zero rectangular polygon edges).
        float endWisp = (Fbm4(vec2(u * 3.4 + layerIdx * 2.1, t * 0.035 + v * 0.6)) - 0.5) * 0.14;
        float sideFade = smoothstep(0.0, 0.24, u + endWisp) * smoothstep(1.0, 0.76, u - endWisp);
        sideFade *= smoothstep(0.0, 0.065, u) * smoothstep(1.0, 0.935, u);
        if (sideFade <= 0.002) {
            discard;
        }

        // 2) Undulating lower ionization skirt (no straight bottom line) + multi-frequency horizontal fold warp.
        float baseWave = 0.048 * sin(u * 10.4 + t * 0.16 + layerIdx * 2.3)
                       + 0.028 * cos(u * 18.8 - t * 0.11 + layerIdx * 1.1)
                       + 0.016 * sin(u * 31.4 + t * 0.21 - layerIdx * 0.8);
        float skirtStart = 0.055 + baseWave;
        float vNorm = clamp((v - skirtStart) / max(1.0 - skirtStart, 0.25), 0.0, 1.0);
        float bottomFade = smoothstep(0.0, 0.13, vNorm) * smoothstep(0.0, 0.045, v);
        float topHardFade = smoothstep(1.0, 0.84, v);
        if (bottomFade * topHardFade <= 0.002) {
            discard;
        }

        // 3) Vertically stretched magnetospheric curtain rays drifting slowly along horizontal wave folds.
        float driftSpeed = 0.052 + 0.016 * layerIdx;
        float foldWarp = Fbm4(vec2(u * 3.8 + t * driftSpeed + layerIdx * 3.7, vNorm * 0.45 - t * 0.022));
        float waveShift = sin(u * 12.56637 + foldWarp * 3.4 + t * 0.14 + layerIdx * 1.9) * 0.042;
        float uFold = u + (foldWarp - 0.5) * 0.17 + waveShift;

        // Multi-scale vertical plasma rays (high U freq, very low V freq -> true vertical falling curtain pillars).
        float macroSheet = Fbm4(vec2(uFold * 7.8 + t * (0.048 + 0.012 * layerIdx) + layerIdx * 4.9,
                                     vNorm * 0.36 - t * 0.032));
        float midRays    = Fbm4(vec2(uFold * 21.0 - t * (0.072 + 0.015 * layerIdx) + layerIdx * 8.3,
                                     vNorm * 0.62 - t * 0.055));
        float fineRays   = ValueNoise(vec2(uFold * 54.0 + t * 0.11 + layerIdx * 13.1,
                                           vNorm * 1.15 - t * 0.095));
        float shimmer    = 0.86 + 0.14 * sin(uFold * 38.0 - vNorm * 5.5 + t * 0.65 + layerIdx * 2.4);

        float rayCore = macroSheet * 0.40 + pow(clamp(midRays, 0.0, 1.0), 1.25) * 0.42
                      + pow(clamp(fineRays, 0.0, 1.0), 1.55) * 0.18;
        float curtainMask = smoothstep(0.22, 0.78, rayCore);
        float rayStreaks = pow(smoothstep(0.36, 0.88, midRays * 0.64 + fineRays * 0.36), 1.45);

        // Tall rays extend gracefully higher into the polar zenith while gaps dissolve lower down.
        float rayCeiling = mix(0.56, 0.96, curtainMask * 0.75 + rayStreaks * 0.25);
        float topFade = pow(1.0 - smoothstep(0.14, rayCeiling, vNorm), 1.38) * topHardFade;
        float lowerRim = exp(-pow((vNorm - 0.12) / 0.105, 2.0)) * (0.42 + 0.58 * curtainMask);

        // Soft optical-depth boost along tangential curtain folds without any sharp edge artifacts.
        vec3 N = normalize(vWorldNormal);
        float ndv = abs(dot(N, V));
        float foldThickness = 1.0 + 0.38 * pow(1.0 - ndv, 1.5) * smoothstep(0.02, 0.18, ndv);

        // 4) Soft depth blending against distant glaciers and monoliths.
        ivec2 depthSize = textureSize(uSceneDepth, 0);
        ivec2 px = clamp(ivec2(gl_FragCoord.xy), ivec2(0), depthSize - ivec2(1));
        float sceneRaw = texelFetch(uSceneDepth, px, 0).r;
        float softDepth = 1.0;
        if (sceneRaw < 0.99999) {
            float sceneZ = LinearDepth(sceneRaw);
            float fragZ = LinearDepth(gl_FragCoord.z);
            float depthDiff = sceneZ - fragZ;
            if (depthDiff <= 0.001) {
                discard;
            }
            softDepth = smoothstep(0.0, max(uSoftDepthFade * 2.2, 2.5), depthDiff);
        }

        float envelope = sideFade * bottomFade * topFade * softDepth;
        float density = (curtainMask * 0.62 + rayStreaks * 0.52 + lowerRim * 0.50) * shimmer * foldThickness;
        float layerWeight = (uLayerIndex == 0) ? 0.68 : ((uLayerIndex == 1) ? 0.50 : 0.34);
        float alpha = clamp(envelope * density * layerWeight, 0.0, 0.90);
        if (alpha <= 0.002) {
            discard;
        }

        // 5) Three-stage Sami x Cresson polar aurora spectrum:
        //    Lower rim: luminous ice-cyan / aqua-teal -> Mid curtain: glacial electric blue -> Upper veil: pale Cresson violet.
        vec3 auroraIceTeal = vec3(0.10, 0.92, 0.86);
        vec3 auroraIceBlue = vec3(0.18, 0.64, 1.00);
        vec3 auroraViolet  = vec3(0.66, 0.32, 1.00);

        float midBlend = smoothstep(0.10, 0.42, vNorm);
        float topBlend = smoothstep(0.34, 0.76, vNorm);
        vec3 spectrum = mix(auroraIceTeal, auroraIceBlue, midBlend);
        spectrum = mix(spectrum, auroraViolet, topBlend);

        // Subtle per-layer chromatic richness (layer 1 accentuates Cresson violet veil; layer 0 emphasizes ice-cyan skirt).
        if (uLayerIndex == 1) {
            spectrum = mix(spectrum, auroraViolet, 0.34 + 0.24 * vNorm);
        } else if (uLayerIndex == 2) {
            spectrum = mix(spectrum, auroraIceBlue, 0.26);
        }

        // Restrained HDR radiance: luminous filigree rays softly kiss Bloom without ever blowing out to white.
        float violetLift = smoothstep(0.35, 0.80, vNorm) * 0.22;
        float radiance = 0.72 + 0.50 * rayStreaks + 0.34 * lowerRim + violetLift;
        vec3 color = spectrum * radiance * clamp(uTint.rgb, vec3(0.62), vec3(1.25));
        color = min(color, vec3(1.22, 1.32, 1.42));

        Reactive = clamp(alpha * 0.55, 0.0, 0.45);
        FragColor = vec4(color, alpha);
        return;
    }

    // 1) Smooth elliptical + border feathering -> zero visible rectangular sheet edges.
    vec2 centeredUv = (vUv - 0.5) * 2.0;
    float radialFade = 1.0 - smoothstep(0.26, 0.98, length(centeredUv));
    float borderFade = smoothstep(0.0, 0.16, vUv.x) * smoothstep(1.0, 0.84, vUv.x)
                     * smoothstep(0.0, 0.16, vUv.y) * smoothstep(1.0, 0.84, vUv.y);
    float shapeMask = radialFade * borderFade;
    if (shapeMask <= 0.002) {
        discard;
    }

    // 2) Multi-layer curling cloud sea density driven strictly by AnimationTime().
    float layerIdx = float(uLayerIndex);
    float densityRaw = CloudDensity(p.xz, uAnimationTime, layerIdx);
    float lowCut = mix(0.26, 0.38, clamp(layerIdx * 0.5, 0.0, 1.0));
    float highCut = mix(0.72, 0.82, clamp(layerIdx * 0.5, 0.0, 1.0));
    if (uStratosphereMode != 0) {
        // Sculpted billowing stratospheric cumulus puffs with crisp gaps revealing deep azure cloud valleys.
        float cumulusDetail = Fbm4(p.xz * 0.155 - vec2(uAnimationTime * 0.085, -uAnimationTime * 0.032) + vec2(layerIdx * 6.3, 2.7));
        densityRaw = clamp(densityRaw * 0.68 + cumulusDetail * 0.42, 0.0, 1.0);
        lowCut = mix(0.34, 0.44, clamp(layerIdx * 0.5, 0.0, 1.0));
        highCut = mix(0.70, 0.80, clamp(layerIdx * 0.5, 0.0, 1.0));
    }
    float cloudMask = smoothstep(lowCut, highCut, densityRaw);
    if (cloudMask <= 0.002) {
        discard;
    }

    // 3) Soft depth fade against sceneDepthCopy -> 100% eliminates hard cliff/peak intersection seams!
    ivec2 depthSize = textureSize(uSceneDepth, 0);
    ivec2 px = clamp(ivec2(gl_FragCoord.xy), ivec2(0), depthSize - ivec2(1));
    float sceneRaw = texelFetch(uSceneDepth, px, 0).r;
    float softDepth = 1.0;
    if (sceneRaw < 0.99999) {
        float sceneZ = LinearDepth(sceneRaw);
        float fragZ = LinearDepth(gl_FragCoord.z);
        float depthDiff = sceneZ - fragZ;
        if (depthDiff <= 0.001) {
            discard;
        }
        softDepth = smoothstep(0.0, max(uSoftDepthFade, 0.5), depthDiff);
        softDepth = softDepth * softDepth * (3.0 - 2.0 * softDepth);
    }

    // Gentle grazing fade keeps low-angle peak-waist cloud veils lush while avoiding strict edge-on aliasing.
    float grazingFade = smoothstep(0.012, 0.11, abs(V.y));

    float farFade = 1.0 - smoothstep(75.0, 145.0, viewDist) * 0.34;

    float layerOpacity = (uLayerIndex == 0) ? 0.74 : ((uLayerIndex == 1) ? 0.54 : 0.38);
    float alpha = cloudMask * shapeMask * softDepth * grazingFade * farFade * layerOpacity;
    if (alpha <= 0.002) {
        discard;
    }

    // 4) Sculpted Xuan-paper ink-wash cloud lighting: cool celadon-slate shadow troughs + luminous pearl-ivory crests.
    vec2 sunStepXZ = normalize(L.xz + vec2(1e-4, 0.0)) * 2.6;
    float densityTowardSun = CloudDensity(p.xz + sunStepXZ, uAnimationTime, layerIdx);
    float selfLit = clamp(0.48 + (densityRaw - densityTowardSun) * 3.4 + vBillow * 0.45, 0.0, 1.0);
    float sunForward = pow(clamp(dot(-V, L), 0.0, 1.0), 2.8);

    vec3 coolCloudBelly  = (uStratosphereMode != 0)
        ? vec3(0.32, 0.54, 0.84)
        : ((uPolarMode != 0) ? vec3(0.15, 0.22, 0.38) : vec3(0.30, 0.37, 0.48));
    vec3 pearlCloudCrest = (uStratosphereMode != 0)
        ? (vec3(1.06, 1.04, 1.00) + vec3(0.08, 0.06, 0.03) * (0.35 + 0.65 * sunForward))
        : ((uPolarMode != 0)
            ? (vec3(0.72, 0.82, 0.94) + vec3(0.05, 0.09, 0.12) * (0.35 + 0.65 * sunForward))
            : (vec3(0.90, 0.92, 0.94) + vec3(0.08, 0.06, 0.025) * (0.35 + 0.65 * sunForward)));

    float lightMix = clamp(selfLit * 0.64 + layerIdx * 0.18 + (1.0 - cloudMask) * 0.18, 0.0, 1.0);
    if (uStratosphereMode != 0) {
        // High-contrast sunlit cumulus domes (warm-bright tops vs. crisp stratospheric blue shadow troughs).
        float puffRelief = clamp(0.38 + (densityRaw - densityTowardSun) * 7.8 + vBillow * 0.65 + (densityRaw - 0.50) * 1.10, 0.0, 1.0);
        lightMix = smoothstep(0.10, 0.84, puffRelief);
    }
    vec3 color = mix(coolCloudBelly, pearlCloudCrest, lightMix);

    if (uPolarMode != 0) {
        // Ethereal ice-cyan & pale Cresson violet aurora dust drifting lightly through cold-white polar mist
        // (strictly AnimationTime-driven, airy low saturation, never turns into a heavy opaque purple blob).
        vec2 auroraUv = p.xz * 0.042 + vec2(uAnimationTime * 0.016, -uAnimationTime * 0.010);
        float auroraBand = Fbm4(auroraUv + vec2(layerIdx * 3.1, -layerIdx * 2.4));
        float cyanWisp   = smoothstep(0.32, 0.78, auroraBand);
        float violetWisp = smoothstep(0.38, 0.82, Fbm4(auroraUv * 1.45 - vec2(uAnimationTime * 0.014, 4.7)));
        vec3 iceCyanDust = vec3(0.34, 0.80, 0.98);
        vec3 violetDust  = vec3(0.64, 0.44, 0.96);
        // Stronger cyan near Stargate/east, subtle violet drift toward west slope & upper veil wisps.
        float westBias = smoothstep(10.0, -16.0, p.x);
        vec3 auroraMistTint = mix(iceCyanDust, violetDust, clamp(violetWisp * 0.62 + westBias * 0.38, 0.0, 1.0));
        float auroraWeight = (0.18 + 0.28 * max(cyanWisp, violetWisp)) * (0.45 + 0.55 * lightMix);
        color = mix(color, auroraMistTint, clamp(auroraWeight, 0.0, 0.44));
    }

    color *= mix(vec3(1.0), clamp(uTint.rgb, vec3(0.84), vec3(1.08)), 0.38);

    // Clamp cleanly below Bloom blowout so clouds/spindrift stay silky matte mist.
    color = (uStratosphereMode != 0)
        ? min(color, vec3(1.06, 1.05, 1.03))
        : ((uPolarMode != 0) ? min(color, vec3(0.82, 0.90, 0.98)) : min(color, vec3(0.92, 0.93, 0.95)));
    if (uPolarMode != 0) {
        alpha *= 0.64;
    } else if (uStratosphereMode != 0) {
        alpha = clamp(alpha * 1.12, 0.0, 0.86);
    }

    Reactive = clamp(alpha * 0.45, 0.0, 0.34);
    FragColor = vec4(color, alpha);
}
