#version 450 core

#include "ssao_depth.glsl"

layout(binding = 0) uniform sampler2D uSceneColor;
layout(binding = 12) uniform sampler2D uAlbedoAo;
layout(binding = 13) uniform sampler2D uNormal;
layout(binding = 14) uniform sampler2D uEmissiveMetallic;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform mat4 uProjection;
uniform mat4 uInvProjection;
uniform mat3 uViewRotation;
uniform vec2 uProjZ;
uniform int uRayCount;
uniform int uStepCount;
uniform float uMaxDistance;
uniform float uThickness;

out vec4 FragColor;

vec2 ProjectUv(vec3 position) {
    vec4 clip = uProjection * vec4(position, 1.0);
    return clip.xy / clip.w * 0.5 + 0.5;
}

vec3 TraceDiffuse(vec3 origin, vec3 ray, ivec2 extent, float jitter) {
    float lastTravel = 0.0;
    for (int step = 0; step < uStepCount; ++step) {
        // Keep the first few steps dense around walls and the foot of each prop.
        float progress = (float(step) + jitter) / float(uStepCount);
        float travel = 0.045 + (uMaxDistance - 0.045) * mix(progress, progress * progress, 0.62);
        vec3 position = origin + ray * travel;
        if (position.z >= -0.08) {
            break;
        }
        vec2 uv = ProjectUv(position);
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) {
            break;
        }
        ivec2 pixel = ivec2(uv * vec2(extent));
        float depth = texelFetch(uSceneDepth, pixel, 0).r;
        if (depth >= SsaoFarDepth) {
            // Beyond a visible silhouette the depth buffer has no reliable surface.
            break;
        }
        float gap = SsaoViewZ(depth, uProjZ) - position.z;
        if (gap >= 0.0) {
            // Always stop at the first crossing, even if it's a silhouette and fails validation.
            // Continuing behind a rejected crossing would let a hidden emitter leak through walls.
            float nearTravel = lastTravel;
            for (int refine = 0; refine < 3; ++refine) {
                float middle = 0.5 * (nearTravel + travel);
                vec3 midPos = origin + ray * middle;
                vec2 midUv = ProjectUv(midPos);
                ivec2 midPixel = clamp(ivec2(midUv * vec2(extent)), ivec2(0), extent - 1);
                float midDepth = texelFetch(uSceneDepth, midPixel, 0).r;
                float midGap = SsaoViewZ(midDepth, uProjZ) - midPos.z;
                if (midDepth < SsaoFarDepth && midGap >= 0.0) {
                    travel = middle;
                    pixel = midPixel;
                    gap = midGap;
                } else {
                    nearTravel = middle;
                }
            }
            if (gap >= uThickness || travel < 0.10) {
                break;
            }
            vec3 emitterNormal = normalize(uViewRotation * texelFetch(uNormal, pixel, 0).xyz);
            float facing = smoothstep(0.02, 0.30, dot(emitterNormal, -ray));
            float thicknessFade = 1.0 - smoothstep(uThickness * 0.45, uThickness, gap);
            float distanceFade = 1.0 - smoothstep(uMaxDistance * 0.40, uMaxDistance, travel);
            vec2 hitUv = (vec2(pixel) + 0.5) / vec2(extent);
            vec2 border = min(hitUv, 1.0 - hitUv);
            float edgeFade = smoothstep(0.0, 0.055, min(border.x, border.y));
            vec3 filtered = textureLod(uSceneColor, hitUv, 2.0).rgb;
            vec3 pointColor = texelFetch(uSceneColor, pixel, 0).rgb;
            // Bound Mip spill across a depth edge by the actual hit texel's radiance.
            vec3 radiance = clamp(min(filtered, pointColor * 1.5 + 0.055), vec3(0.0), vec3(4.0));
            return radiance * (facing * thicknessFade * distanceFade * edgeFade);
        }
        lastTravel = travel;
    }
    return vec3(0.0);
}

void main() {
    ivec2 extent = textureSize(uSceneDepth, 0);
    ivec2 halfExtent = max(extent / 2, ivec2(1));
    ivec2 pixel = GuidePixel(ivec2(gl_FragCoord.xy), halfExtent, extent);
    float depth = texelFetch(uSceneDepth, pixel, 0).r;
    FragColor = vec4(0.0);
    if (depth >= SsaoFarDepth) {
        return;
    }
    vec3 diffuse = texelFetch(uAlbedoAo, pixel, 0).rgb *
                   (1.0 - texelFetch(uEmissiveMetallic, pixel, 0).a);
    if (max(diffuse.r, max(diffuse.g, diffuse.b)) < 0.002) {
        return;
    }
    vec2 uv = (vec2(pixel) + 0.5) / vec2(extent);
    vec4 viewPosition = uInvProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec3 n = normalize(uViewRotation * texelFetch(uNormal, pixel, 0).xyz);
    vec3 axis = abs(n.z) < 0.95 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 tangent = normalize(cross(axis, n));
    mat3 tbn = mat3(tangent, cross(n, tangent), n);
    vec3 origin = viewPosition.xyz / viewPosition.w + n * 0.055;
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 incoming = vec3(0.0);
    for (int i = 0; i < uRayCount; ++i) {
        float radial = (float(i) + 0.5) / float(uRayCount);
        float angle = 6.28318530718 * ign + 2.39996323 * float(i);
        vec3 hemisphere = vec3(vec2(cos(angle), sin(angle)) * sqrt(radial), sqrt(1.0 - radial));
        float jitter = 0.5 + 0.45 * fract(ign + float(i) * 0.618034);
        incoming += TraceDiffuse(origin, tbn * hemisphere, extent, jitter);
    }
    // Cosine sampling cancels the Lambertian cosine and PDF/PI in the estimator.
    // Keep irradiance separate through the filter. The composite applies the receiver's full-resolution material.
    FragColor = vec4(incoming / float(uRayCount), 0.0);
}
