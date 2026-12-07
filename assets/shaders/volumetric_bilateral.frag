#version 450 core

#include "ssao_depth.glsl"

layout(binding = 0) uniform sampler2D uSourceVol;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform vec2 uProjZ;
uniform bool uVertical;

out vec4 OutVolumetric;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 halfExtent = textureSize(uSourceVol, 0);
    ivec2 fullExtent = textureSize(uSceneDepth, 0);
    ivec2 center = GuidePixel(pixel, halfExtent, fullExtent);
    float centerDepth = texelFetch(uSceneDepth, clamp(center, ivec2(0), fullExtent - 1), 0).r;
    float centerZ = (centerDepth < SsaoFarDepth) ? SsaoViewZ(centerDepth, uProjZ) : -1000.0;

    ivec2 axis = uVertical ? ivec2(0, 1) : ivec2(1, 0);
    const float spatial[3] = float[3](1.0, 0.78, 0.36);
    float sigma = 0.55;

    vec3 sum = texelFetch(uSourceVol, pixel, 0).rgb;
    float weights = 1.0;

    for (int tap = -2; tap <= 2; ++tap) {
        if (tap == 0) {
            continue;
        }
        ivec2 pos = pixel + tap * axis;
        if (any(lessThan(pos, ivec2(0))) || any(greaterThanEqual(pos, halfExtent))) {
            continue;
        }
        ivec2 neighbor = GuidePixel(pos, halfExtent, fullExtent);
        float depth = texelFetch(uSceneDepth, clamp(neighbor, ivec2(0), fullExtent - 1), 0).r;
        float z = (depth < SsaoFarDepth) ? SsaoViewZ(depth, uProjZ) : -1000.0;
        float dz = (z - centerZ) / sigma;
        float weight = spatial[abs(tap)] * exp(-0.5 * dz * dz);
        sum += texelFetch(uSourceVol, pos, 0).rgb * weight;
        weights += weight;
    }

    OutVolumetric = vec4(sum / weights, 1.0);
}
