#version 450 core

#include "ssao_depth.glsl"

layout(binding = 0) uniform sampler2D uSourceAo;
layout(binding = 15) uniform sampler2D uDepth;
uniform vec3 uDepthAndRadius;
uniform bool uVertical;
out float OutAo;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 halfExtent = textureSize(uSourceAo, 0);
    ivec2 fullExtent = textureSize(uDepth, 0);
    ivec2 center = GuidePixel(pixel, halfExtent, fullExtent);
    float centerDepth = texelFetch(uDepth, center, 0).r;
    if (centerDepth >= SsaoFarDepth) {
        OutAo = 1.0;
        return;
    }

    float centerZ = SsaoViewZ(centerDepth, uDepthAndRadius.xy);
    float sigma = 0.055 + 0.12 * uDepthAndRadius.z;
    ivec2 axis = uVertical ? ivec2(0, 1) : ivec2(1, 0);
    const float spatial[3] = float[3](1.0, 0.72, 0.30);
    float sum = texelFetch(uSourceAo, pixel, 0).r;
    float weights = 1.0;
    for (int tap = -2; tap <= 2; ++tap) {
        ivec2 pos = pixel + tap * axis;
        if (tap == 0 || any(lessThan(pos, ivec2(0))) || any(greaterThanEqual(pos, halfExtent))) {
            continue;
        }
        ivec2 neighbor = GuidePixel(pos, halfExtent, fullExtent);
        float depth = texelFetch(uDepth, neighbor, 0).r;
        if (depth >= SsaoFarDepth) {
            continue;
        }
        float dz = (SsaoViewZ(depth, uDepthAndRadius.xy) - centerZ) / sigma;
        float weight = spatial[abs(tap)] * exp(-0.5 * dz * dz);
        sum += texelFetch(uSourceAo, pos, 0).r * weight;
        weights += weight;
    }
    OutAo = sum / weights;
}
