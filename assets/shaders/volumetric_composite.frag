#version 450 core

#include "ssao_depth.glsl"

layout(binding = 0) uniform sampler2D uVolumetric;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform vec2 uProjZ;

out vec4 FragColor;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 fullExtent = textureSize(uSceneDepth, 0);
    ivec2 halfExtent = textureSize(uVolumetric, 0);

    float centerDepth = texelFetch(uSceneDepth, clamp(pixel, ivec2(0), fullExtent - 1), 0).r;
    float centerZ = (centerDepth < SsaoFarDepth) ? SsaoViewZ(centerDepth, uProjZ) : -1000.0;

    vec2 halfPos = (vec2(pixel) + 0.5) * vec2(halfExtent) / vec2(fullExtent) - 0.5;
    ivec2 base = ivec2(floor(halfPos));
    vec2 frac = fract(halfPos);

    // Depth-aware joint bilateral upsample prevents volumetric beams from bleeding across foreground silhouettes.
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    float sigma = 0.45;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 hp = clamp(base + ivec2(x, y), ivec2(0), halfExtent - 1);
            ivec2 guide = GuidePixel(hp, halfExtent, fullExtent);
            float d = texelFetch(uSceneDepth, clamp(guide, ivec2(0), fullExtent - 1), 0).r;
            float z = (d < SsaoFarDepth) ? SsaoViewZ(d, uProjZ) : -1000.0;
            float dz = (z - centerZ) / sigma;
            float bilinear = (x == 0 ? 1.0 - frac.x : frac.x) * (y == 0 ? 1.0 - frac.y : frac.y);
            float w = bilinear * exp(-0.5 * dz * dz);
            sum += texelFetch(uVolumetric, hp, 0).rgb * w;
            weights += w;
        }
    }

    vec3 color = weights > 1e-4 ? (sum / weights) : texture(uVolumetric, (vec2(pixel) + 0.5) / vec2(fullExtent)).rgb;
    FragColor = vec4(max(color, vec3(0.0)), 1.0);
}
