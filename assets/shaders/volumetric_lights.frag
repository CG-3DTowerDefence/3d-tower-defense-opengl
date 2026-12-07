#version 450 core

#include "dynamic_lights.glsl"
#include "spot_shadow.glsl"
#include "ssao_depth.glsl"

layout(binding = 15) uniform sampler2D uSceneDepth;

uniform mat4 uInvViewProj;
uniform vec3 uEye;
uniform vec2 uHalfExtent;
uniform float uTime;
uniform vec2 uWindDir;
uniform int uSteps;
uniform float uDensity;
uniform float uAnisotropy;
uniform float uIntensity;
uniform float uNoiseStrength;
uniform float uMaxDistance;
uniform float uEnvDensityScale;
uniform int uDarknessMode;
uniform int uVolumetricShadows;

out vec4 OutVolumetric;

float Hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float ValueNoise3D(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 u = f * f * (3.0 - 2.0 * f);

    float n000 = Hash31(i + vec3(0, 0, 0));
    float n100 = Hash31(i + vec3(1, 0, 0));
    float n010 = Hash31(i + vec3(0, 1, 0));
    float n110 = Hash31(i + vec3(1, 1, 0));
    float n001 = Hash31(i + vec3(0, 0, 1));
    float n101 = Hash31(i + vec3(1, 0, 1));
    float n011 = Hash31(i + vec3(0, 1, 1));
    float n111 = Hash31(i + vec3(1, 1, 1));

    float nx00 = mix(n000, n100, u.x);
    float nx10 = mix(n010, n110, u.x);
    float nx01 = mix(n001, n101, u.x);
    float nx11 = mix(n011, n111, u.x);
    return mix(mix(nx00, nx10, u.y), mix(nx01, nx11, u.y), u.z);
}

float DustDensity(vec3 worldPos) {
    vec3 drift = vec3(uWindDir.x * 0.16, 0.08, uWindDir.y * 0.16) * uTime;
    float n1 = ValueNoise3D(worldPos * 1.15 - drift);
    float n2 = ValueNoise3D(worldPos * 2.45 - drift * 1.6 + vec3(5.2, -3.1, 2.7));
    float fbm = n1 * 0.65 + n2 * 0.35;
    return mix(1.0, 0.35 + 1.30 * fbm, clamp(uNoiseStrength, 0.0, 1.0));
}

float HenyeyGreenstein(float cosTheta, float g) {
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return (1.0 - g2) / (12.5663706 * denom * sqrt(denom));
}

vec3 ReconstructWorld(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 world = uInvViewProj * clip;
    return world.xyz / max(world.w, 1e-6);
}

void main() {
    if (uLightCount <= 0 || uDensity <= 0.0 || uIntensity <= 0.0) {
        OutVolumetric = vec4(0.0);
        return;
    }

    ivec2 halfPixel = ivec2(gl_FragCoord.xy);
    ivec2 fullExtent = textureSize(uSceneDepth, 0);
    ivec2 fullPixel = GuidePixel(halfPixel, ivec2(uHalfExtent), fullExtent);
    vec2 uv = (vec2(fullPixel) + 0.5) / vec2(fullExtent);
    float depth = texelFetch(uSceneDepth, clamp(fullPixel, ivec2(0), fullExtent - 1), 0).r;

    vec3 farPos = ReconstructWorld(uv, min(depth, 0.9999));
    vec3 rayVec = farPos - uEye;
    float fullDist = length(rayVec);
    vec3 rayDir = rayVec / max(fullDist, 1e-5);
    float maxDist = max(uMaxDistance, 2.0);
    float rayLen = (depth >= SsaoFarDepth) ? maxDist : min(fullDist, maxDist);

    int steps = clamp(uSteps, 16, 64);
    float stepLen = rayLen / float(steps);
    // Interleaved Gradient Noise jitter eliminates banding at low step counts.
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float travel = (ign + 0.05) * stepLen;

    float g = clamp(uAnisotropy, -0.85, 0.92);
    float baseDensity = uDensity * uEnvDensityScale;
    vec3 accum = vec3(0.0);

    for (int s = 0; s < steps; ++s) {
        vec3 pos = uEye + rayDir * travel;
        float dust = DustDensity(pos);
        vec3 stepLight = vec3(0.0);

        for (int i = 0; i < uLightCount; ++i) {
            bool isSpot = lights[i].coneType.y > 0.5;
            bool isBeacon = (!isSpot && uDarknessMode != 0 && lights[i].positionRadius.w >= 3.2);
            if (!isSpot && !isBeacon) {
                continue;
            }
            vec3 lightPos = lights[i].positionRadius.xyz;
            float radius = lights[i].positionRadius.w;
            vec3 offset = pos - lightPos;
            float dist2 = dot(offset, offset);
            float radius2 = radius * radius;
            if (dist2 >= radius2) {
                continue;
            }
            float invDist = inversesqrt(max(dist2, 1e-5));
            vec3 fromLight = offset * invDist;

            float normalizedDist2 = dist2 / radius2;
            float window = 1.0 - normalizedDist2 * normalizedDist2;
            // Smooth distance falloff matching scene_lighting.glsl.
            float atten = window * window / max(dist2, 0.28);

            if (isSpot) {
                float cosAngle = dot(fromLight, lights[i].directionOuter.xyz);
                float outerCos = lights[i].directionOuter.w;
                if (cosAngle < outerCos) {
                    continue;
                }
                atten *= smoothstep(outerCos, lights[i].coneType.x, cosAngle);
                if (uVolumetricShadows != 0) {
                    int shadowSlot = int(floor(lights[i].coneType.z + 0.5));
                    if (shadowSlot >= 0) {
                        atten *= SampleSpotShadowVolumetric(shadowSlot, pos);
                        if (atten <= 0.0) {
                            continue;
                        }
                    }
                }
                // Forward scattering peaks when looking toward the beam direction.
                float phase = mix(0.25, HenyeyGreenstein(dot(-rayDir, fromLight), g) * 2.2, 0.72);
                vec4 rad = lights[i].colorIntensity;
                stepLight += rad.rgb * (rad.w * atten * phase);
            } else {
                // Subtle golden atmospheric lantern mist for Darkness beacon.
                vec4 rad = lights[i].colorIntensity;
                stepLight += rad.rgb * (rad.w * atten * 0.024);
            }
        }

        accum += stepLight * (dust * baseDensity * stepLen);
        travel += stepLen;
    }

    OutVolumetric = vec4(accum * uIntensity, 1.0);
}
