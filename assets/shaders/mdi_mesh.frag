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

in vec3 vColor;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUv;
in vec3 vWorldPosition;
in vec4 vCurrClip;
in vec4 vPrevClip;
in vec4 vColorTint;
in vec3 vEmissiveOverride;
flat in uint vMaterialId;

layout(location = 0) out vec4 OutAlbedoAo;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

vec3 SafeUnit(vec3 v, vec3 fallback) {
    float len2 = dot(v, v);
    return len2 > 1e-10 ? (v * inversesqrt(len2)) : fallback;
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
    vec3 emission = mat.emissiveAndStrength.rgb * mat.emissiveAndStrength.a;
    if (mat.texLayers.w >= 0) {
        emission *= texture(uMdiEmissiveArray, vec3(vUv, float(mat.texLayers.w))).rgb;
    }
    emission = max(emission * vColorTint.rgb + vEmissiveOverride, vec3(0.0));

    float hitFlash = clamp(vColorTint.a, 0.0, 1.0);
    baseRgb *= (1.0 - hitFlash);
    emission = mix(emission, vec3(1.0, 0.99, 0.94), hitFlash);

    OutAlbedoAo = vec4(baseRgb, 1.0);
    OutNormalRoughness = vec4(normal, roughness);
    OutEmissiveMetallic = vec4(emission, metallic);

    vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
    vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
    // Previous clip W is the previous view-space distance, including object/skinning motion.
    OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
}
