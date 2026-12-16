#version 450 core

in vec3 vWorldPosition;
in vec3 vLocalPosition;
in vec3 vNormal;
in vec2 vUv;
in vec3 vColor;
in vec4 vCurrClip;
in vec4 vPrevClip;

uniform vec3 uEye = vec3(0.0, 10.0, 10.0);
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);
uniform vec4 uBoardBoundsMinMax = vec4(-6.5, -4.0, 6.5, 4.0);
uniform vec4 uTint = vec4(1.0);
uniform vec4 uBaseColorFactor = vec4(1.0);
uniform float uPeakBaseY = -12.0;
uniform float uPeakTopY = 22.0;
uniform int uPartIndex = 0;
uniform bool uWriteGBuffer = true;

layout(binding = 7) uniform sampler2D uBaseColor;

layout(location = 0) out vec4 OutAlbedoAo;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

vec3 SafeUnit(vec3 v, vec3 fallback) {
    float len2 = dot(v, v);
    return len2 > 1e-10 ? (v * inversesqrt(len2)) : fallback;
}

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.53);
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
        p = rot * p * 2.04 + vec2(13.7, -9.3);
        amp *= 0.49;
    }
    return sum;
}

// Expressive calligraphic axe-cut & dry-brush ridge noise (斧劈皴 + 枯墨飞白).
float BrushRidge(vec2 p) {
    float sum = 0.0;
    float amp = 0.55;
    const mat2 rot = mat2(0.85, -0.53, 0.53, 0.85);
    for (int i = 0; i < 3; ++i) {
        float n = 1.0 - abs(ValueNoise(p) * 2.0 - 1.0);
        sum += amp * pow(n, 1.65);
        p = rot * p * 2.14 + vec2(8.3, 14.1);
        amp *= 0.48;
    }
    return sum;
}

void main() {
    vec3 p = vWorldPosition;
    vec3 N = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 viewVec = uEye - p;
    vec3 V = SafeUnit(viewVec, vec3(0.0, 1.0, 0.0));
    vec3 L = SafeUnit(uLightDirection, normalize(vec3(-0.4, 0.8, 0.4)));

    vec2 bCenter = 0.5 * (uBoardBoundsMinMax.xy + uBoardBoundsMinMax.zw);
    float radialDist = length(p.xz - bCenter);

    // Seamless continuous world-space normalized peak height (zero sub-part cap seams).
    float peakSpan = max(uPeakTopY - uPeakBaseY, 6.0);
    float h = clamp((p.y - uPeakBaseY) / peakSpan, 0.0, 1.0);
    float steepness = smoothstep(0.14, 0.74, 1.0 - clamp(abs(N.y), 0.0, 1.0));

    // World-space triplanar calligraphic brush plane.
    vec2 projA = vec2(p.x * 0.81 + p.z * 0.59, p.y);
    vec2 projB = vec2(-p.x * 0.52 + p.z * 0.85, p.y);
    vec2 brushPlane = mix(projA, projB, smoothstep(0.28, 0.72, abs(N.x)));

    // 36 deg slanted axe-cut stroke field (斧劈皴) + dry-brush bristle grain (枯墨飞白).
    const mat2 rotBrush = mat2(0.809, -0.588, 0.588, 0.809);
    vec2 warp = vec2(Fbm4(brushPlane * 0.075 + vec2(2.3, -4.1)),
                     Fbm4(brushPlane * 0.075 + vec2(-6.7, 5.2))) - 0.5;
    vec2 strokeUV = rotBrush * (brushPlane + warp * 3.4);

    float inkBleed = Fbm4(strokeUV * vec2(0.10, 0.068) + vec2(1.7, -2.9));
    float axeCut = BrushRidge(strokeUV * vec2(0.28, 0.12) + warp * 1.2);
    float dryBristle = BrushRidge(vec2(strokeUV.x * 0.82, strokeUV.y * 0.19) + warp * 1.5);
    float bristleBreak = Fbm4(strokeUV * vec2(0.52, 0.36) + vec2(-9.2, 4.8));
    float paperTooth = ValueNoise(brushPlane * 1.45) * 0.55 + ValueNoise(brushPlane * 3.40) * 0.45;

    // 1) Bold Pine-Soot Ink Stratification (松烟浓墨 -> 青黛墨韵 -> 淡墨青岚).
    float ndl = dot(N, L);
    float sunFace = smoothstep(-0.14, 0.64, ndl);
    float rim = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 2.1);

    vec3 deepPineInk     = vec3(0.032, 0.044, 0.066);
    vec3 midIndigoInk    = vec3(0.115, 0.148, 0.198);
    vec3 paleSlateWash   = vec3(0.320, 0.368, 0.432);
    vec3 xuanFeibaiWhite = vec3(0.89, 0.91, 0.93);

    // Rich calligraphic contrast: deep velvety pine-soot dark ink on shadowed cliffs & upper dramatic ridges.
    float washVal = clamp(inkBleed * 0.50 + h * 0.24 + sunFace * 0.24 - steepness * 0.28, 0.0, 1.0);
    vec3 inkColor = mix(deepPineInk, midIndigoInk, smoothstep(0.14, 0.60, washVal));
    inkColor = mix(inkColor, paleSlateWash, smoothstep(0.58, 0.94, washVal));

    // Deep dark pine-soot axe-cut strokes carved into steep shadowed cliffs.
    float darkCleft = smoothstep(0.24, 0.68, 1.0 - axeCut) * steepness * (0.48 + 0.52 * (1.0 - sunFace));
    inkColor = mix(inkColor, deepPineInk * 0.58, darkCleft * 0.72);

    // 2) Crisp Dry-Brush Feibai Streaks & Sunlit Calligraphic Ridge Contours (干笔飞白 + 宣纸留白峰脊).
    float upperZone = smoothstep(0.20, 0.72, h);
    float brokenDryBrush = smoothstep(0.52, 0.84, dryBristle * 0.66 + axeCut * 0.34)
                         * smoothstep(0.32, 0.70, bristleBreak);
    float steepFeibai = brokenDryBrush * steepness * upperZone * (0.42 + 0.58 * sunFace);
    float sunlitRidge = sunFace * (0.36 + 0.64 * rim) * smoothstep(0.28, 0.80, h)
                      * smoothstep(0.26, 0.72, dryBristle * 0.58 + inkBleed * 0.42);
    float feibaiMask = clamp(steepFeibai * 0.76 + sunlitRidge * 0.82, 0.0, 0.92);
    feibaiMask *= mix(0.80, 1.0, paperTooth);

    inkColor = mix(inkColor, xuanFeibaiWhite, feibaiMask * 0.86);

    // 3) Peak Foot Dissolution into Xuan-Paper Cloud Sea (峰脚溶入宣纸雾海，中上峰体保持清晰水墨笔力).
    float mistWave = (Fbm4(p.xz * 0.036 + vec2(3.1, -5.4)) - 0.5) * 4.8;
    float worldFootMist = 1.0 - smoothstep(-5.0 + mistWave, 3.2 + mistWave, p.y);
    float localFootMist = 1.0 - smoothstep(0.02, 0.35, h + mistWave * 0.015);
    float footMist = clamp(max(worldFootMist, localFootMist * 0.85), 0.0, 1.0);
    footMist = footMist * footMist * (3.0 - 2.0 * footMist);

    // 4) Three-Tier Distance Aerial Perspective (近峰浓墨 -> 中峰淡黛青 -> 远峰水墨淡影).
    float distFade = smoothstep(34.0, 92.0, radialDist);
    float midWash = smoothstep(28.0, 62.0, radialDist);

    float sunAlign = pow(clamp(dot(normalize(-viewVec), L), 0.0, 1.0), 3.6);
    vec3 xuanPaperMist = vec3(0.60, 0.64, 0.69) + vec3(0.085, 0.062, 0.024) * sunAlign;
    vec3 midIndigoTint = vec3(0.24, 0.30, 0.39);

    inkColor = mix(inkColor, mix(midIndigoTint, xuanFeibaiWhite * 0.86, feibaiMask * 0.58), midWash * 0.46);
    inkColor *= mix(vec3(1.0), clamp(uTint.rgb, vec3(0.88), vec3(1.10)), 0.25);

    float totalMist = clamp(max(footMist * 0.96, distFade * 0.78), 0.0, 0.96);

    // Ultra-matte Xuan-paper ink pigment (zero plastic sheen).
    vec3 finalAlbedo = mix(inkColor, vec3(0.22, 0.25, 0.30), totalMist * 0.76);
    float ao = mix(0.72, 1.0, clamp(h * 0.62 + 0.38 * (1.0 - darkCleft), 0.0, 1.0));
    ao = mix(ao, 1.0, totalMist);

    vec3 inkNormal = SafeUnit(mix(N, vec3(0.0, 1.0, 0.0), clamp(0.22 + 0.46 * distFade + 0.36 * footMist, 0.0, 0.90)), vec3(0.0, 1.0, 0.0));
    float roughness = mix(0.94, 0.99, clamp(totalMist + 0.20 * paperTooth, 0.0, 1.0));

    // Self-lit Xuan-paper atmospheric mist veil + crisp dry-brush silver-white feibai highlights (strictly below Bloom).
    vec3 feibaiLift = (vec3(0.42, 0.44, 0.47) + vec3(0.065, 0.045, 0.015) * sunFace)
                    * feibaiMask * (1.0 - footMist * 0.74) * (1.0 - distFade * 0.42);
    vec3 mistRadiance = xuanPaperMist * totalMist * 0.88;
    vec3 finalEmission = min(mistRadiance + feibaiLift, vec3(0.82, 0.85, 0.88));

    if (uWriteGBuffer) {
        OutAlbedoAo = vec4(finalAlbedo, ao);
        OutNormalRoughness = vec4(inkNormal, roughness);
        OutEmissiveMetallic = vec4(finalEmission, 0.0);

        vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
        vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
        OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
        return;
    }

    // Forward / Portal capture fallback path.
    float wrapDiff = clamp((dot(inkNormal, L) + 0.45) / 1.45, 0.0, 1.0);
    vec3 ambient = mix(vec3(0.30, 0.34, 0.39), vec3(0.50, 0.54, 0.60), 0.5 + 0.5 * inkNormal.y) * ao;
    vec3 lit = finalAlbedo * (ambient + vec3(0.76, 0.72, 0.65) * wrapDiff * 0.48) + finalEmission;
    OutAlbedoAo = vec4(lit, 1.0);
}
