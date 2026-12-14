#version 450 core

// Strict 64-byte std430-aligned material entry matching C++ GpuDrivenRenderer::GpuMaterial.
struct GpuMaterial {
    vec4 baseColorFactor;
    vec4 emissiveAndStrength; // rgb = emissiveFactor, a = emissiveStrength
    vec4 pbrParams;           // x = metallic, y = roughness, z = normalScale, w = occlusionStrength
    ivec4 texLayers;          // x = baseColorLayer, y = normalLayer, z = mrLayer, w = emissiveLayer
};

layout(std430, binding = 2) readonly buffer MaterialBuffer {
    GpuMaterial materials[];
};

layout(binding = 7) uniform sampler2DArray uMdiBaseColorArray;
layout(binding = 8) uniform sampler2DArray uMdiNormalArray;
layout(binding = 9) uniform sampler2DArray uMdiMrArray;
layout(binding = 10) uniform sampler2DArray uMdiEmissiveArray;

uniform float uNormalStrength = 1.0;
uniform float uRainWetness = 0.0;
uniform float uAnimationTime = 0.0;

in vec3 vColor;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUv;
in vec3 vWorldPosition;
in vec4 vCurrClip;
in vec4 vPrevClip;
in vec4 vColorTint;
in vec4 vEmissiveOverride;
flat in uint vMaterialId;

layout(location = 0) out vec4 OutAlbedoAo;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

vec3 SafeUnit(vec3 v, vec3 fallback) {
    float len2 = dot(v, v);
    return len2 > 1e-10 ? (v * inversesqrt(len2)) : fallback;
}

float BackdropRainHash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float BackdropRainNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = BackdropRainHash(i);
    float b = BackdropRainHash(i + vec2(1.0, 0.0));
    float c = BackdropRainHash(i + vec2(0.0, 1.0));
    float d = BackdropRainHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

void main() {
    GpuMaterial mat = materials[vMaterialId];
    vec3 geometricNormal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    vec3 normal = geometricNormal;

    // 1) BaseColor (sRGB GL_TEXTURE_2D_ARRAY)
    vec3 baseRgb = mat.baseColorFactor.rgb * vColor * vColorTint.rgb;
    if (mat.texLayers.x >= 0) {
        baseRgb *= texture(uMdiBaseColorArray, vec3(vUv, float(mat.texLayers.x))).rgb;
    }

    // 2) MetallicRoughness (linear GL_TEXTURE_2D_ARRAY, glTF 2.0: G = Roughness, B = Metallic)
    float roughness = mat.pbrParams.y;
    float metallic = mat.pbrParams.x;
    if (mat.texLayers.z >= 0) {
        vec2 mr = texture(uMdiMrArray, vec3(vUv, float(mat.texLayers.z))).gb;
        roughness *= mr.x;
        metallic *= mr.y;
    }
    roughness = clamp(roughness, 0.045, 1.0);
    metallic = clamp(metallic, 0.0, 1.0);

    // 3) Tangent-Space Normal Map (matches mesh.frag TBN + TANGENT.w handedness identically)
    float normalScale = mat.pbrParams.z * uNormalStrength;
    if (mat.texLayers.y >= 0 && normalScale != 0.0) {
        vec3 tangent = vTangent.xyz - geometricNormal * dot(geometricNormal, vTangent.xyz);
        vec3 axis = abs(geometricNormal.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        tangent = SafeUnit(tangent, normalize(cross(axis, geometricNormal)));
        vec3 bitangent = cross(geometricNormal, tangent) * (vTangent.w < 0.0 ? -1.0 : 1.0);
        vec3 tangentNormal = texture(uMdiNormalArray, vec3(vUv, float(mat.texLayers.y))).xyz * 2.0 - 1.0;
        tangentNormal.xy *= normalScale;
        normal = SafeUnit(mat3(tangent, bitangent, geometricNormal) * tangentNormal, geometricNormal);
    }

    // 4) HDR Emissive (sRGB GL_TEXTURE_2D_ARRAY * emissiveFactor * emissiveStrength * instance tint)
    vec3 emissiveTex = vec3(1.0);
    if (mat.texLayers.w >= 0) {
        emissiveTex = texture(uMdiEmissiveArray, vec3(vUv, float(mat.texLayers.w))).rgb;
    }
    vec3 emission = mat.emissiveAndStrength.rgb * mat.emissiveAndStrength.a * emissiveTex;
    if (vEmissiveOverride.a > 1.5) {
        emission = max(emission * vColorTint.rgb * vEmissiveOverride.rgb, vec3(0.0));
    } else if (vEmissiveOverride.a > 0.5) {
        float baseLum = max(max(mat.emissiveAndStrength.r, mat.emissiveAndStrength.g), mat.emissiveAndStrength.b);
        emission = baseLum > 0.001
            ? max(vEmissiveOverride.rgb * mat.emissiveAndStrength.a * emissiveTex * vColorTint.rgb, vec3(0.0))
            : vec3(0.0);
    } else {
        emission = max(emission * vColorTint.rgb + vEmissiveOverride.rgb, vec3(0.0));
    }

    float hitFlash = clamp(vColorTint.a, 0.0, 1.0);
    baseRgb *= (1.0 - hitFlash);
    emission = mix(emission, vec3(1.0, 0.99, 0.94), hitFlash);

    if (uRainWetness > 0.01 && dot(emission, emission) < 0.02) {
        // Keep already-glossy non-metallic water surfaces (e.g. outer sea expanse) untouched by land wetting.
        float wetSurfaceMask = mix(smoothstep(0.20, 0.34, roughness), 1.0, smoothstep(0.15, 0.35, metallic));
        float wet = clamp(uRainWetness, 0.0, 1.0) * wetSurfaceMask;
        float rainDropMask = smoothstep(0.55, 0.68, wet);
        float upward = smoothstep(0.55, 0.92, geometricNormal.y);
        if (upward > 0.01 && wet > 0.01) {
            float n0 = BackdropRainNoise(vWorldPosition.xz * 0.46 + vec2(2.3, -1.7));
            float n1 = BackdropRainNoise(vWorldPosition.xz * 1.25 - vec2(1.1, 3.4));
            float puddle = smoothstep(0.45, 0.70, n0 * 0.65 + n1 * 0.35) * wet * upward;
            baseRgb *= mix(1.0, 0.52, (0.38 * wet * upward + 0.62 * puddle) * (1.0 - metallic));
            float dampR = min(roughness, mix(roughness, clamp(roughness, 0.52, 0.72), wet * upward));
            roughness = mix(dampR, 0.070, puddle);
            normal = SafeUnit(mix(normal, geometricNormal, 0.84 * puddle), geometricNormal);
            if (puddle > 0.12 && rainDropMask > 0.01) {
                float phase = uAnimationTime * 4.2 + BackdropRainHash(floor(vWorldPosition.xz * 2.5)) * 6.28318;
                vec2 cell = fract(vWorldPosition.xz * 2.5) - 0.5;
                float r = length(cell);
                float ripple = cos((r - fract(phase * 0.16) * 0.42) * 34.0) * exp(-r * r * 14.0) * 0.032 * puddle * rainDropMask;
                normal = SafeUnit(normal + vec3(cell.x, 0.0, cell.y) * ripple, geometricNormal);
            }
        }
        float wallWet = (1.0 - upward) * wet;
        if (wallWet > 0.01) {
            baseRgb *= mix(1.0, 0.68, wallWet * (1.0 - metallic));
            roughness = mix(roughness, max(0.24, roughness * 0.64), wallWet * 0.75);
        }
    }

    OutAlbedoAo = vec4(baseRgb, 1.0);
    OutNormalRoughness = vec4(normal, roughness);
    OutEmissiveMetallic = vec4(emission, metallic);

    vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
    vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
    // Previous clip W is the previous view-space distance, including object/skinning motion.
    OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
}
