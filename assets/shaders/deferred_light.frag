#version 450 core

#include "pbr_surface.glsl"
#include "shadow_sampling.glsl"
#include "tile_light_layout.glsl"
#include "scene_lighting.glsl"
#include "ssao_depth.glsl"

layout(binding = 11) uniform sampler2D uSsao;
layout(binding = 12) uniform sampler2D uAlbedoAo;
layout(binding = 13) uniform sampler2D uNormalRoughness;
layout(binding = 14) uniform sampler2D uEmissiveMetallic;
layout(binding = 15) uniform sampler2D uGBufferDepth;
uniform mat4 uInvViewProj;
uniform mat4 uContactView;
uniform mat4 uContactProj;
uniform vec3 uProjectionAndRange;
uniform int uSsaoMode; // 0 off, 1 lighting, 2 inspect raw, 3 inspect filtered.
uniform int uFastSsaoUpsample;
uniform float uSsaoRadius;
uniform float uSsaoPower;
uniform int uEnableContactShadows;
uniform int uViewContactShadows;
uniform int uContactSteps;
uniform float uContactMaxDistance;
uniform float uContactThickness;
uniform float uContactIntensity;
uniform int uSplitSpecular;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 OutSpecular;

float ComputeContactShadow(vec3 worldPos, vec3 worldNormal, ivec2 extent) {
    vec3 fragPosVS = (uContactView * vec4(worldPos, 1.0)).xyz;
    vec3 normalVS = normalize(mat3(uContactView) * worldNormal);
    vec3 lightDirVS = normalize(mat3(uContactView) * uLightDirection);

    // Pure spatial IGN jitter (no time dependence -> deterministic Space pause freeze).
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

    int steps = clamp(uContactSteps, 4, 16);
    float maxDist = max(uContactMaxDistance, 0.05);
    float thickness = max(uContactThickness, 0.01);
    float stepLen = maxDist / float(steps);
    vec3 rayOrigin = fragPosVS + normalVS * 0.014;
    vec2 extentF = vec2(extent);

    float maxOcc = 0.0;
    for (int i = 0; i < steps; ++i) {
        float t = (float(i) + 0.35 + 0.65 * ign) / float(steps);
        float dist = t * maxDist;
        vec3 sampleVS = rayOrigin + lightDirVS * dist;
        vec4 clip = uContactProj * vec4(sampleVS, 1.0);
        if (clip.w <= 1e-4) {
            break;
        }
        vec2 sampleUv = (clip.xy / clip.w) * 0.5 + 0.5;
        if (any(lessThan(sampleUv, vec2(0.0))) || any(greaterThan(sampleUv, vec2(1.0)))) {
            break;
        }
        ivec2 samplePx = clamp(ivec2(sampleUv * extentF), ivec2(0), extent - ivec2(1));
        float rawDepth = texelFetch(uGBufferDepth, samplePx, 0).r;
        if (rawDepth >= SceneBackgroundDepth) {
            continue;
        }
        float sceneZ = SsaoViewZ(rawDepth, uProjectionAndRange.xy);
        // In OpenGL right-handed view space (Z < 0), sceneZ > sampleVS.z means geometry is closer to camera (occluding).
        float depthDiff = sceneZ - sampleVS.z;
        if (depthDiff > 0.006 && depthDiff < thickness) {
            float endFade = 1.0 - smoothstep(0.65, 1.0, t);
            vec2 edgeDist = min(sampleUv, vec2(1.0) - sampleUv);
            float screenFade = smoothstep(0.0, 0.04, min(edgeDist.x, edgeDist.y));
            float thickFade = 1.0 - smoothstep(thickness * 0.55, thickness, depthDiff);
            maxOcc = max(maxOcc, endFade * screenFade * thickFade);
        }
    }
    return clamp(maxOcc, 0.0, 1.0);
}

float ReadSsao(ivec2 pixel, float centerDepth) {
    ivec2 fullExtent = textureSize(uGBufferDepth, 0);
    ivec2 halfExtent = textureSize(uSsao, 0);
    vec2 halfPosition = (vec2(pixel) + 0.5) * vec2(halfExtent) / vec2(fullExtent);
    if (uSsaoMode == 2) {
        return pow(texelFetch(uSsao, ivec2(halfPosition), 0).r, uSsaoPower);
    }
    if (uSsaoMode == 1 && uFastSsaoUpsample != 0) {
        vec2 uv = (vec2(pixel) + 0.5) / vec2(fullExtent);
        return pow(clamp(texture(uSsao, uv).r, 0.0, 1.0), uSsaoPower);
    }
    // Joint bilateral upsampling avoids bleeding across a silhouette when
    // the output surface lies between two half-resolution guides.
    vec2 samplePosition = halfPosition - 0.5;
    ivec2 base = ivec2(floor(samplePosition));
    vec2 fraction = fract(samplePosition);
    float centerZ = SsaoViewZ(centerDepth, uProjectionAndRange.xy);
    float sigma = 0.045 + 0.095 * uSsaoRadius;
    float sum = 0.0;
    float weights = 0.0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 halfPixel = clamp(base + ivec2(x, y), ivec2(0), halfExtent - 1);
            ivec2 guide = GuidePixel(halfPixel, halfExtent, fullExtent);
            float depth = texelFetch(uGBufferDepth, guide, 0).r;
            if (depth >= SsaoFarDepth) {
                continue;
            }
            float dz = (SsaoViewZ(depth, uProjectionAndRange.xy) - centerZ) / sigma;
            float bilinear = (x == 0 ? 1.0 - fraction.x : fraction.x) *
                             (y == 0 ? 1.0 - fraction.y : fraction.y);
            float weight = bilinear * exp(-0.5 * dz * dz);
            sum += texelFetch(uSsao, halfPixel, 0).r * weight;
            weights += weight;
        }
    }
    return weights > 0.001 ? pow(clamp(sum / weights, 0.0, 1.0), uSsaoPower) : 1.0;
}

vec3 WorldAt(ivec2 pixel, ivec2 extent, float depth) {
    vec2 uv = (vec2(pixel) + 0.5) / vec2(extent);
    vec4 world = uInvViewProj * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return world.xyz / world.w;
}

vec3 ReceiverAxis(ivec2 pixel, ivec2 axis, ivec2 extent, float depth, vec3 world) {
    ivec2 last = extent - 1;
    ivec2 before = clamp(pixel - axis, ivec2(0), last);
    ivec2 after = clamp(pixel + axis, ivec2(0), last);
    float prev = texelFetch(uGBufferDepth, before, 0).r;
    float next = texelFetch(uGBufferDepth, after, 0).r;
    float prevError = abs(prev - depth);
    float nextError = abs(next - depth);
    // Choose the continuous side at silhouettes. The next-nearest samples
    // test whether each side extrapolates back to the center on one plane.
    if (prevError > 0.00002 || nextError > 0.00002) {
        float prev2 = texelFetch(uGBufferDepth, clamp(pixel - 2 * axis, ivec2(0), last), 0).r;
        float next2 = texelFetch(uGBufferDepth, clamp(pixel + 2 * axis, ivec2(0), last), 0).r;
        prevError = abs(2.0 * prev - prev2 - depth);
        nextError = abs(2.0 * next - next2 - depth);
    }
    if (prev < SceneBackgroundDepth && before != pixel &&
        (next >= SceneBackgroundDepth || after == pixel || prevError < nextError)) {
        return world - WorldAt(before, extent, prev);
    }
    return next < SceneBackgroundDepth && after != pixel ? WorldAt(after, extent, next) - world : vec3(0.0);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(uGBufferDepth, pixel, 0).r;
    if (depth >= SceneBackgroundDepth) {
        if (uSsaoMode >= 2 || uViewContactShadows != 0) {
            FragColor = vec4(1.0);
            return;
        }
        discard;
    }
    if (uSsaoMode >= 2) {
        FragColor = vec4(vec3(ReadSsao(pixel, depth)), 1.0);
        return;
    }
    if (uPbrDebugView == 7) {
        float distance = uProjectionAndRange.y / (depth * 2.0 - 1.0 + uProjectionAndRange.x);
        FragColor = vec4(vec3(1.0 - clamp(distance / uProjectionAndRange.z, 0.0, 1.0)), 1.0);
        return;
    }

    vec4 albedoAo = texelFetch(uAlbedoAo, pixel, 0);
    vec4 normalRoughness = texelFetch(uNormalRoughness, pixel, 0);
    vec4 emissiveMetallic = texelFetch(uEmissiveMetallic, pixel, 0);
    PbrSample material = PbrSample(vec4(albedoAo.rgb, 1.0),
        SafeUnit(normalRoughness.xyz, vec3(0.0, 1.0, 0.0)), emissiveMetallic.rgb,
        emissiveMetallic.a, normalRoughness.a, albedoAo.a);
    if (uPbrDebugView != 0) {
        vec3 channel = PbrDebug(material);
        if (uPbrDebugView == 6) {
            channel /= 1.0 + channel; // Show HDR emissive detail within the display range.
        }
        FragColor = vec4(channel, 1.0);
        return;
    }

    ivec2 extent = textureSize(uGBufferDepth, 0);
    vec3 world = WorldAt(pixel, extent, depth);
    vec3 dx = vec3(0.0);
    vec3 dy = vec3(0.0);
    if (uShadows) {
        dx = ReceiverAxis(pixel, ivec2(1, 0), extent, depth, world);
        dy = ReceiverAxis(pixel, ivec2(0, 1), extent, depth, world);
    }
    float contactAo = uSsaoMode == 1 && (uIblDiffuse || uIblSpecular) ? ReadSsao(pixel, depth) : 1.0;
    // Tolerate half-float rounding for full-length normals on materials without groove shading.
    float storedLength = length(normalRoughness.xyz);
    float surfaceSunVisibility = storedLength >= 0.999 ? 1.0 : clamp(2.0 * storedLength - 1.0, 0.0, 1.0);

    float contactVis = 1.0;
    if (uEnableContactShadows != 0 || uViewContactShadows != 0) {
        float nDotL = dot(material.normal, uLightDirection);
        if (nDotL > 0.02) {
            float occ = ComputeContactShadow(world, material.normal, extent);
            contactVis = 1.0 - occ * clamp(uContactIntensity, 0.0, 1.0);
        }
    }
    if (uViewContactShadows != 0) {
        FragColor = vec4(vec3(contactVis), 1.0);
        return;
    }
    surfaceSunVisibility = min(surfaceSunVisibility, contactVis);
    if (uSplitSpecular != 0) {
        LitSplit split = ShadeSurfaceSplit(material, world, dx, dy, contactAo, surfaceSunVisibility);
        FragColor = vec4(split.diffuse, 1.0);
        OutSpecular = vec4(split.specular, 1.0);
    } else {
        FragColor = vec4(ShadeSurface(material, world, dx, dy, contactAo, surfaceSunVisibility), 1.0);
    }
}
