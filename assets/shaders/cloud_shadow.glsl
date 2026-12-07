#include "cloud_board.glsl"
layout(binding = 16) uniform sampler2D uCloudShadowMap;

float CloudSunVisibility(vec3 world) {
    vec2 uv = world.xz / kCloudBoardSize + 0.5;
    return textureLod(uCloudShadowMap, uv, 0.0).r;
}
