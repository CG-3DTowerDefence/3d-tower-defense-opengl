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
uniform float uSssStrength;
uniform float uEmissionScale;
uniform bool uRefract;

in vec3 vWorld;
in vec3 vNormal;
in vec2 vUv;
in vec4 vTangent;
in vec3 vLocal;

vec2 GuardUv(vec2 uv, vec2 origin) {
    if (any(lessThan(uv, vec2(0.002))) || any(greaterThan(uv, vec2(0.998)))) return origin;
    float z = texture(uSceneDepth, uv).r;
    return z + 0.00012 < gl_FragCoord.z ? origin : uv;
}

vec3 UnpackNormal() {
    vec3 n = normalize(vNormal);
    vec3 t = normalize(vTangent.xyz - n * dot(n, vTangent.xyz));
    vec3 b = cross(n, t) * (vTangent.w < 0.0 ? -1.0 : 1.0);
    vec3 m = texture(uNormalMap, vUv).xyz * 2.0 - 1.0;
    m.xy *= 0.55;
    return normalize(t * m.x + b * m.y + n * max(m.z, 0.30));
}

void main() {
    vec3 N = UnpackNormal();
    vec3 V = normalize(uEye - vWorld);
    vec3 L = normalize(uSun);
    float nDotV = max(dot(N, V), 0.001);

    vec3 texBase = texture(uBaseColorMap, vUv).rgb;
    vec3 texEm = texture(uEmissiveMap, vUv).rgb;
    float rough = clamp(texture(uMrMap, vUv).g * 0.90, 0.14, 0.28);

    // Gentle psychedelic bioluminescent breathing (strictly frozen when game time pauses).
    float breath = 0.90 + 0.10 * sin(uTime * 2.1 + dot(vWorld.xz, vec2(0.85, 1.15)));

    // Soft wrap diffuse + juicy backlit subsurface scattering (no glassy edge harshness!).
    float wrapDiff = clamp((dot(N, L) + 0.78) / 1.78, 0.0, 1.0);
    vec3 backVec = normalize(-L + N * 0.50);
    float sunTrans = pow(clamp(dot(V, backVec), 0.0, 1.0), 2.4);

    // Dome thickness profile: soft glowing margin + lush, rich psychedelic HDR nucleus inside.
    float radial = clamp(length(vLocal.xz) / 0.55, 0.0, 1.0);
    float rimThinness = mix(0.42, 1.0, radial);
    float coreProximity = exp(-radial * radial * 2.1) * smoothstep(0.44, 0.92, vLocal.y);

    // Preserve deep jewel-like psychedelic saturation without blowing out the night atmosphere.
    vec3 satTint = pow(max(uTint, vec3(0.02)), vec3(1.32));
    vec3 jellyAlbedo = satTint * texBase * 0.48;
    vec3 sssTint = mix(jellyAlbedo, satTint * 0.72, 0.62);
    vec3 sssGlow = sssTint * (0.06 + sunTrans * 0.30 * rimThinness + wrapDiff * 0.12) * uSssStrength;

    // Gentle, moody bioluminescent inner spore glow (delicate twilight jewel, never turns night into day!).
    float emMask = dot(texEm, vec3(0.333));
    vec3 coreHue = mix(satTint * 0.65, satTint * 0.88, coreProximity * 0.55);
    vec3 internalCore = coreHue * (0.16 * coreProximity + 0.11 * emMask) * uEmissionScale * breath;

    // Plump soft wet-pudding specular highlight (subtle glossy sheen, zero harsh Bloom blowout).
    vec3 H = normalize(L + V);
    float nDotH = max(dot(N, H), 0.0);
    float alpha2 = max(rough * rough, 0.032);
    float denom = nDotH * nDotH * (alpha2 - 1.0) + 1.0;
    float spec = (alpha2 / max(3.14159 * denom * denom, 1e-4)) * 0.10;
    float fresnel = pow(1.0 - nDotV, 2.9);
    vec3 wetSpec = uSunColor * spec + mix(satTint * 0.65, vec3(0.60, 0.68, 0.78), 0.20) * fresnel * 0.22;

    // Ultra-soft gelatinous depth transmission (minimal distortion, zero chromatic dispersion!).
    vec3 color = jellyAlbedo * (0.18 + 0.22 * wrapDiff * uSunColor) + sssGlow + internalCore + wetSpec;
    if (uRefract) {
        vec2 uv = gl_FragCoord.xy / vec2(textureSize(uSceneColor, 0));
        vec3 refr = refract(-V, N, 1.0 / 1.18);
        vec4 proj = uViewProj * vec4(vWorld + (refr + V) * 0.10, 1.0);
        vec2 offset = clamp(proj.xy / max(proj.w, 1e-5) * 0.5 + 0.5 - uv, vec2(-0.008), vec2(0.008));
        vec3 bg = texture(uSceneColor, GuardUv(uv + offset, uv)).rgb;
        vec3 transmitted = bg * mix(vec3(0.25), satTint * 0.78, 0.75);
        color = transmitted * (0.28 - 0.10 * fresnel) + color * (0.80 + 0.20 * fresnel);
    }

    // Thick, bouncy semi-opaque glowing jelly dome silhouette.
    float alpha = clamp(mix(0.72, 0.94, fresnel) + 0.08 * coreProximity, 0.68, 0.95);
    WriteTransparent(color, alpha, 0.08 + 0.08 * fresnel);
}
