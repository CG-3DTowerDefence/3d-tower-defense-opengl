#include "cloud_board.glsl"
layout(binding = 16) uniform sampler2D uCloudShadowMap;

float CloudSunVisibility(vec3 world) {
    vec2 uv = clamp((world.xz - uCloudShadowMin) / max(uCloudShadowSize, vec2(1.0)), vec2(0.0), vec2(1.0));
    return textureLod(uCloudShadowMap, uv, 0.0).r;
}
