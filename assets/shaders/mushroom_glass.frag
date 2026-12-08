#version 450 core
#include "wboit.glsl"

layout(binding = 0) uniform sampler2D uBaseColorMap;
layout(binding = 1) uniform sampler2D uNormalMap;
layout(binding = 2) uniform sampler2D uMrMap;
layout(binding = 3) uniform sampler2D uEmissiveMap;
layout(binding = 4) uniform sampler2D uSceneColor;
layout(binding = 5) uniform sampler2D uSceneDepth;

uniform mat4 uViewProj;
uniform vec3 uEye;
uniform vec3 uSun;
uniform vec3 uSunColor;
uniform vec3 uTint;
uniform float uTime;
uniform float uDispersion; // Repurposed as Giant Jelly Backlit Rim Translucency Strength (F1 slider)
uniform float uEmissionScale;
uniform bool uRefract;

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
in vec4 vTangent;
in vec3 vLocal;

vec3 UnpackNormal() {
    vec3 n = normalize(vNormal);
    vec3 t = normalize(vTangent.xyz - n * dot(n, vTangent.xyz));
    vec3 b = cross(n, t) * (vTangent.w < 0.0 ? -1.0 : 1.0);
    vec3 m = texture(uNormalMap, vUv).xyz * 2.0 - 1.0;
    m.xy *= 0.75;
    return normalize(t * m.x + b * m.y + n * max(m.z, 0.25));
}

void main() {
    // Non-emissive thick solid jelly umbrella: base color, shadows & glossy PBR live in Opaque G-Buffer.
    // This subtle overlay adds strictly sun-driven backlit subsurface rim scatter & glossy pudding Fresnel
    // along the thinner wavy umbrella margin (ZERO glass refraction, ZERO dispersion, ZERO self-emission).
    if (uDispersion <= 0.001) {
        discard;
    }

    vec3 N = UnpackNormal();
    vec3 V = normalize(uEye - vWorld);
    vec3 L = normalize(uSun);
    float nDotV = max(dot(N, V), 0.001);

    vec3 texBase = texture(uBaseColorMap, vUv).rgb;
    vec3 jellyTint = clamp(uTint * texBase * 1.12, vec3(0.06), vec3(1.30));

    // Strictly concentrated on the thinner wavy umbrella margin (radius ~0.86) so the solid dome keeps deep orange & crisp shadows.
    float radial = clamp(length(vLocal.xz) / 0.86, 0.0, 1.0);
    float rimThinness = smoothstep(0.46, 0.98, radial);

    // Physical sun-driven backlit subsurface wrap + grazing warm orange-apricot jelly Fresnel rim.
    vec3 backVec = normalize(-L + N * 0.50);
    float sunBacklit = pow(clamp(dot(V, backVec), 0.0, 1.0), 2.5);
    float wrapSun = clamp((dot(N, L) + 0.45) / 1.45, 0.0, 1.0);
    float fresnel = pow(1.0 - nDotV, 2.9);

    // Strictly driven by sun radiance (never glows on its own in the dark!).
    float scatterMask = (sunBacklit * 0.88 * rimThinness + fresnel * (0.24 + 0.38 * wrapSun) * (0.35 + 0.65 * rimThinness));
    float strength = clamp(uDispersion, 0.0, 3.0);
    float alpha = clamp(scatterMask * strength * 0.32, 0.0, 0.40);
    if (alpha <= 0.004) {
        discard;
    }

    // Warm sun-filtered tangerine-apricot jelly transmission color + silky wet grazing sheen.
    vec3 sunTint = max(uSunColor, vec3(0.05));
    vec3 orangeTrans = mix(jellyTint, vec3(1.00, 0.48, 0.12), 0.48);
    vec3 sssColor = orangeTrans * sunTint * (0.78 + 0.70 * sunBacklit)
                  + vec3(1.00, 0.82, 0.56) * sunTint * (0.24 * fresnel);

    // Keep reactivity very low so TAA stays razor-smooth across the glossy jelly silhouette.
    WriteTransparent(sssColor, alpha, 0.05);
}
