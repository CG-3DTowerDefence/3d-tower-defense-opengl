#version 450 core

in vec3 vWorldPosition;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUv;
in vec3 vColor;
in vec4 vCurrClip;
in vec4 vPrevClip;

uniform vec3 uEye = vec3(0.0, 10.0, 10.0);
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);
uniform float uNormalStrength = 1.0;
uniform bool uWriteGBuffer = true;
uniform int uIsLeafPart = 1;
uniform int uFoliageStyle = 0; // 0 = Yan red maple, 1 = Sami silver-frost fir, 2 = Sami polar purple-red flower sea

uniform vec4 uTint = vec4(1.0);
uniform vec4 uBaseColorFactor = vec4(1.0);
uniform vec4 uMaterialFactors = vec4(0.0, 0.65, 1.0, 1.0); // metallic, roughness, normalScale, occlusionStrength
uniform vec3 uEmissiveFactor = vec3(0.0);
uniform bool uHasEmissiveTexture = false;
uniform float uAlphaCutoff = -1.0;

layout(binding = 7) uniform sampler2D uBaseColor;
layout(binding = 8) uniform sampler2D uMetallicRoughness;
layout(binding = 9) uniform sampler2D uNormal;
layout(binding = 10) uniform sampler2D uOcclusion;
layout(binding = 11) uniform sampler2D uEmissive;

layout(location = 0) out vec4 OutAlbedoAo;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

vec3 SafeUnit(vec3 v, vec3 fallback) {
    float len2 = dot(v, v);
    return len2 > 1e-10 ? (v * inversesqrt(len2)) : fallback;
}

void main() {
    vec4 baseSample = texture(uBaseColor, vUv) * uBaseColorFactor;
    if (uAlphaCutoff > 0.0 && baseSample.a < uAlphaCutoff) {
        discard;
    }

    vec3 geomNormal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    if (uIsLeafPart != 0 && !gl_FrontFacing) {
        geomNormal = -geomNormal;
    }

    vec3 N = geomNormal;
    float normalScale = uMaterialFactors.z * clamp(uNormalStrength, 0.0, 2.0);
    if (normalScale != 0.0) {
        vec3 tangent = vTangent.xyz - geomNormal * dot(geomNormal, vTangent.xyz);
        vec3 axis = abs(geomNormal.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        tangent = SafeUnit(tangent, normalize(cross(axis, geomNormal)));
        vec3 bitangent = cross(geomNormal, tangent) * (vTangent.w < 0.0 ? -1.0 : 1.0);
        vec3 tangentNormal = texture(uNormal, vUv).xyz * 2.0 - 1.0;
        tangentNormal.xy *= normalScale;
        N = SafeUnit(mat3(tangent, bitangent, geomNormal) * tangentNormal, geomNormal);
    }

    vec2 mrSample = texture(uMetallicRoughness, vUv).gb;
    float roughness = clamp(mrSample.x * uMaterialFactors.y, 0.045, 1.0);
    float metallic = clamp(mrSample.y * uMaterialFactors.x, 0.0, 1.0);
    float ao = mix(1.0, texture(uOcclusion, vUv).r, uMaterialFactors.w);

    vec3 albedo = baseSample.rgb * vColor * uTint.rgb;
    vec3 emission = uEmissiveFactor;
    if (uHasEmissiveTexture) {
        emission *= texture(uEmissive, vUv).rgb;
    }
    emission *= uTint.rgb;

    vec3 V = SafeUnit(uEye - vWorldPosition, vec3(0.0, 1.0, 0.0));
    vec3 L = SafeUnit(uLightDirection, normalize(vec3(-0.4, 0.8, 0.4)));

    if (uIsLeafPart != 0) {
        float backView = pow(clamp(dot(V, -L), 0.0, 1.0), 2.0);
        float wrapNdl = clamp((dot(N, L) + 0.50) / 1.50, 0.0, 1.0);
        float thinBack = clamp(dot(-N, L) * 0.65 + 0.35, 0.0, 1.0);
        float sunFade = smoothstep(-0.08, 0.14, L.y);

        if (uFoliageStyle == 2) {
            // Sami polar purple-red flower sea: rich deep amaranth-crimson / rose-magenta petal saturation
            // with jewel-like backlit subsurface translucency (never pale pastel pink, never grey/muddy).
            float petalMask = smoothstep(0.05, 0.22, albedo.r - albedo.g * 0.86);
            float crownTip = clamp((max(vColor.r, vColor.b) - 0.54) / 0.46, 0.0, 1.0);
            ao *= mix(0.42, 0.98, crownTip * 0.72 + petalMask * 0.28);

            // Deepen chroma into velvety polar crimson-magenta & royal purple-red (suppresses pastel green wash).
            vec3 richPetal = vec3(albedo.r * 0.94, albedo.g * 0.46, albedo.b * 0.82);
            albedo = mix(albedo, richPetal, petalMask * 0.78);

            vec3 petalSssTint = mix(vec3(0.90, 0.07, 0.46), vec3(1.06, 0.18, 0.68), crownTip);
            vec3 stemFrostTint = vec3(0.24, 0.46, 0.72);
            vec3 sssTint = mix(stemFrostTint, petalSssTint, petalMask);

            float skyCatch = 0.5 + 0.5 * N.y;
            float transWeight = (0.18 * wrapNdl + 0.36 * backView * thinBack + 0.10 * skyCatch)
                              * (0.42 + 0.58 * sunFade);
            transWeight *= mix(0.28, 0.48 + 0.52 * crownTip, petalMask);
            vec3 backlight = min(albedo * sssTint * (transWeight * 1.28), vec3(0.28, 0.06, 0.20));
            emission += backlight;
        } else if (uFoliageStyle == 1) {
            // Sami silver-frost ancient fir: deep boreal conifer interior shade + crisp cold silver-ice rim translucency.
            float crownTip = clamp((vColor.b - 0.52) / 0.48, 0.0, 1.0);
            ao *= mix(0.50, 1.05, crownTip);

            vec3 frostTint = mix(vec3(0.24, 0.60, 0.82), vec3(0.76, 0.93, 1.05), crownTip);
            float transWeight = (0.14 * wrapNdl + 0.28 * backView * thinBack + 0.12 * crownTip * wrapNdl)
                              * (0.35 + 0.65 * sunFade);
            transWeight *= (0.45 + 0.55 * crownTip);
            vec3 backlight = min(albedo * frostTint * (transWeight * 1.05), vec3(0.18, 0.28, 0.38));
            emission += backlight;
        } else {
            // Crown depth shade: inner crown cards hold deep wine-crimson shade, outer tips catch vivid sunlit ruby translucency.
            float crownTip = clamp((vColor.r - 0.50) / 0.56, 0.0, 1.0);
            ao *= mix(0.44, 1.04, crownTip);

            // Ruby-agate backlight subsurface translucency (vivid scarlet crown depth, strictly below Bloom whiteout).
            vec3 rubyTint = mix(vec3(0.84, 0.08, 0.040), vec3(1.08, 0.22, 0.065), crownTip);
            float transWeight = (0.19 * wrapNdl + 0.34 * backView * thinBack + 0.14 * crownTip * wrapNdl) * sunFade;
            transWeight *= (0.40 + 0.60 * crownTip);
            vec3 backlight = min(albedo * rubyTint * (transWeight * 1.72), vec3(0.50, 0.13, 0.048));
            emission += backlight;
        }
    }

    if (uWriteGBuffer) {
        OutAlbedoAo = vec4(albedo, ao);
        OutNormalRoughness = vec4(N, roughness);
        OutEmissiveMetallic = vec4(emission, metallic);

        vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
        vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
        OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
        return;
    }

    // Forward / Portal capture fallback path.
    float ndl = max(dot(N, L), 0.0);
    float wrapDiff = uIsLeafPart != 0 ? clamp((dot(N, L) + 0.38) / 1.38, 0.0, 1.0) : ndl;
    vec3 H = SafeUnit(V + L, N);
    float ndh = max(dot(N, H), 0.0);
    float spec = pow(ndh, mix(48.0, 10.0, roughness)) * mix(0.24, 0.04, roughness) * ndl;
    vec3 ambient = (uFoliageStyle >= 1)
        ? mix(vec3(0.14, 0.22, 0.34), vec3(0.32, 0.44, 0.58), 0.5 + 0.5 * N.y) * ao
        : mix(vec3(0.24, 0.22, 0.23), vec3(0.46, 0.44, 0.42), 0.5 + 0.5 * N.y) * ao;
    vec3 directCol = (uFoliageStyle >= 1) ? vec3(0.72, 0.84, 0.98) : vec3(0.95, 0.84, 0.72);
    vec3 specCol   = (uFoliageStyle >= 1) ? vec3(0.78, 0.88, 1.00) : vec3(0.95, 0.86, 0.76);
    vec3 lit = albedo * (ambient + directCol * wrapDiff * 0.72)
             + specCol * spec + emission;
    OutAlbedoAo = vec4(lit, 1.0);
}
