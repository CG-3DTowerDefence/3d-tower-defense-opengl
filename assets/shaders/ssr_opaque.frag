#version 450 core

#include "pbr.glsl"
#include "ssr.glsl"

layout(binding = 5) uniform samplerCube uPrefiltered;
layout(binding = 6) uniform sampler2D uBrdfLut;
layout(binding = 12) uniform sampler2D uAlbedoAo;
layout(binding = 13) uniform sampler2D uNormalRoughness;
layout(binding = 14) uniform sampler2D uEmissiveMetallic;

uniform mat4 uInvProj;
uniform mat4 uView;
uniform mat4 uInvView;
uniform vec3 uEye;
uniform vec3 uEnvironmentRadiance;
uniform int uIblSpecular;
uniform float uSsrMaxRoughness;
uniform float uSsrIntensity;
uniform int uSsrViewOnly;
uniform int uSsrViewConfidence;

out vec4 FragColor;

vec3 ReconstructViewPos(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 view = uInvProj * clip;
    return view.xyz / max(view.w, 1e-6);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 extent = textureSize(uSceneDepth, 0);
    vec3 baseLit = texelFetch(uSceneColor, pixel, 0).rgb;
    float depth = texelFetch(uSceneDepth, pixel, 0).r;

    if (depth >= 0.99999) {
        FragColor = vec4((uSsrViewOnly != 0 || uSsrViewConfidence != 0) ? vec3(0.0) : baseLit, 1.0);
        return;
    }

    vec4 normalRoughness = texelFetch(uNormalRoughness, pixel, 0);
    float roughness = clamp(normalRoughness.a, 0.045, 1.0);
    if (roughness >= uSsrMaxRoughness) {
        FragColor = vec4((uSsrViewOnly != 0 || uSsrViewConfidence != 0) ? vec3(0.0) : baseLit, 1.0);
        return;
    }

    vec2 uv = (vec2(pixel) + 0.5) / vec2(extent);
    vec3 fragPosVS = ReconstructViewPos(uv, depth);
    vec3 worldNormal = SafeUnit(normalRoughness.xyz, vec3(0.0, 1.0, 0.0));
    vec3 normalVS = SafeUnit(mat3(uView) * worldNormal, vec3(0.0, 1.0, 0.0));

    vec4 ssr = TraceSsr(fragPosVS, normalVS, roughness);
    float confidence = ssr.a * SsrRoughnessFade(roughness, uSsrMaxRoughness);
    float blend = clamp(confidence * uSsrIntensity, 0.0, 1.0);

    if (uSsrViewConfidence != 0) {
        FragColor = vec4(vec3(confidence), 1.0);
        return;
    }
    if (uSsrViewOnly != 0) {
        FragColor = vec4(ssr.rgb * blend, 1.0);
        return;
    }

    if (blend <= 0.001) {
        FragColor = vec4(baseLit, 1.0);
        return;
    }

    vec4 albedoAo = texelFetch(uAlbedoAo, pixel, 0);
    vec4 emissiveMetallic = texelFetch(uEmissiveMetallic, pixel, 0);
    float metallic = clamp(emissiveMetallic.a, 0.0, 1.0);
    vec3 f0 = mix(vec3(0.04), albedoAo.rgb, metallic);

    vec3 worldPos = (uInvView * vec4(fragPosVS, 1.0)).xyz;
    vec3 V = SafeUnit(uEye - worldPos, worldNormal);
    float nDotV = max(dot(worldNormal, V), 0.001);
    vec3 F = FresnelSchlickRoughness(nDotV, f0, roughness);
    vec2 brdf = texture(uBrdfLut, vec2(nDotV, roughness)).rg;
    vec3 specWeight = F * brdf.x + brdf.y;

    vec3 iblSpec = vec3(0.0);
    if (uIblSpecular != 0) {
        vec3 R = reflect(-V, worldNormal);
        iblSpec = textureLod(uPrefiltered, R, roughness * 4.0).rgb * specWeight * uEnvironmentRadiance;
    }
    vec3 ssrSpec = ssr.rgb * specWeight;
    // Energy-conserving replacement of IBL specular with SSR where confidence > 0.
    vec3 result = max(baseLit - iblSpec + mix(iblSpec, ssrSpec, blend), vec3(0.0));
    FragColor = vec4(result, 1.0);
}
