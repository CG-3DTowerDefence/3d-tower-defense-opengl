#version 450 core

#include "ssao_depth.glsl"

layout(binding = 0) uniform sampler2D uRotationNoise;
layout(binding = 13) uniform sampler2D uWorldNormal;
layout(binding = 15) uniform sampler2D uDepth;
uniform mat4 uProjection;
uniform mat4 uInvProj;
uniform mat3 uViewRotation;
uniform vec4 uKernel[24];
uniform int uSampleCount;
uniform vec3 uDepthAndRadius;
uniform vec3 uSizeAndBias;
out float OutAo;

vec3 ViewPosition(vec2 uv, float depth) {
    vec4 view = uInvProj * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return view.xyz / view.w;
}

void main() {
    ivec2 halfPixel = ivec2(gl_FragCoord.xy);
    ivec2 fullExtent = textureSize(uDepth, 0);
    ivec2 center = GuidePixel(halfPixel, ivec2(uSizeAndBias.xy), fullExtent);
    float depth = texelFetch(uDepth, center, 0).r;
    if (depth >= SsaoFarDepth) {
        OutAo = 1.0;
        return;
    }

    vec2 uv = (vec2(center) + 0.5) / vec2(fullExtent);
    vec3 position = ViewPosition(uv, depth);
    vec3 normal = normalize(uViewRotation * texelFetch(uWorldNormal, center, 0).xyz);
    vec2 angle = texture(uRotationNoise, gl_FragCoord.xy / vec2(textureSize(uRotationNoise, 0))).rg;
    vec3 axis = abs(normal.z) < 0.9 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    vec3 tangent = normalize(cross(axis, normal));
    vec3 bitangent = cross(normal, tangent);
    mat3 basis = mat3(tangent * angle.x + bitangent * angle.y,
                      bitangent * angle.x - tangent * angle.y, normal);
    float radius = uDepthAndRadius.z;
    float occlusion = 0.0;
    int samples = clamp(uSampleCount, 8, uKernel.length());
    for (int i = 0; i < samples; ++i) {
        vec3 probe = position + basis * uKernel[i].xyz * radius;
        vec4 clip = uProjection * vec4(probe, 1.0);
        if (clip.w <= 0.0) {
            continue;
        }
        vec2 sampleUv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(sampleUv, vec2(0))) || any(greaterThanEqual(sampleUv, vec2(1)))) {
            continue;
        }
        float sampleDepth = texture(uDepth, sampleUv).r;
        if (sampleDepth >= SsaoFarDepth) {
            continue;
        }
        float sampleZ = SsaoViewZ(sampleDepth, uDepthAndRadius.xy);
        float separation = abs(position.z - sampleZ);
        float rangeWeight = smoothstep(0.0, 1.0, radius / max(separation, 1e-5));
        rangeWeight *= 1.0 - smoothstep(radius, 1.5 * radius, separation);
        occlusion += step(probe.z + uSizeAndBias.z, sampleZ) * rangeWeight;
    }
    OutAo = clamp(1.0 - occlusion / float(samples), 0.0, 1.0);
}
