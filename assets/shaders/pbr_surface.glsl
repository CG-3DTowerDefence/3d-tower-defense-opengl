#include "pbr.glsl"

struct PbrSample {
    vec4 base;
    vec3 normal;
    vec3 emission;
    float metallic;
    float roughness;
    float ao;
};

layout(binding = 4) uniform samplerCube uIrradiance;
layout(binding = 5) uniform samplerCube uPrefiltered;
layout(binding = 6) uniform sampler2D uBrdfLut;
uniform bool uIblDiffuse;
uniform bool uIblSpecular;
uniform vec3 uSunRadiance;
uniform vec3 uEnvironmentRadiance;
uniform vec3 uEye;
uniform int uPbrDebugView;
uniform int uStormAtmosphere;

vec3 PbrDebug(PbrSample m) {
    switch (uPbrDebugView) {
        case 1: return m.base.rgb;
        case 2: return m.normal * 0.5 + 0.5;
        case 3: return vec3(m.metallic);
        case 4: return vec3(m.roughness);
        case 5: return vec3(m.ao);
        default: return m.emission;
    }
}

LitSplit EnvironmentLightSplit(PbrSample m, vec3 v) {
    vec3 f0 = mix(vec3(0.04), m.base.rgb, m.metallic);
    float nDotV = clamp(dot(m.normal, v), 0.001, 1.0);
    vec3 f = FresnelSchlickRoughness(nDotV, f0, m.roughness);
    vec3 diff = vec3(0.0);
    vec3 spec = vec3(0.0);
    if (uIblDiffuse) {
        vec3 kd = (1.0 - f) * (1.0 - m.metallic);
        diff = kd * texture(uIrradiance, m.normal).rgb * m.base.rgb / PbrPi;
    }
    if (uIblSpecular) {
        vec3 radiance = textureLod(uPrefiltered, reflect(-v, m.normal), m.roughness * 4.0).rgb;
        vec2 brdf = texture(uBrdfLut, vec2(nDotV, m.roughness)).rg;
        spec = radiance * (f0 * brdf.x + brdf.y);
    }
    vec3 scale = uEnvironmentRadiance * m.ao;
    return LitSplit(diff * scale, spec * scale);
}

vec3 EnvironmentLight(PbrSample m, vec3 v) {
    LitSplit env = EnvironmentLightSplit(m, v);
    return env.diffuse + env.specular;
}

