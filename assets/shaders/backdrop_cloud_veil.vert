#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec3 aNormal;
layout(location = 5) in vec2 aUv;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform float uAnimationTime = 0.0;
uniform int uLayerIndex = 0;
uniform int uVeilStyle = 0; // 0 = cloud, 1 = aurora

out vec3 vWorldPosition;
out vec3 vWorldNormal;
out vec2 vUv;
out float vBillow;

void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    float t = uAnimationTime;
    float layerPhase = float(uLayerIndex) * 1.85;
    float billow = 0.0;
    if (uVeilStyle == 1) {
        // Aurora sky curtain: graceful multi-frequency magnetospheric undulation strictly bound to AnimationTime().
        float u = clamp(aUv.x, 0.0, 1.0);
        float v = clamp(aUv.y, 0.0, 1.0);
        float swayMask = sin(u * 3.14159265) * (0.28 + 0.72 * v);
        float waveA = sin(u * 9.42478 + t * 0.22 + layerPhase);
        float waveB = cos(u * 15.70796 - t * 0.15 + layerPhase * 0.73);
        float waveC = sin(u * 25.13274 + t * 0.29 - layerPhase * 1.15);
        billow = (waveA * 0.56 + waveB * 0.30 + waveC * 0.14) * swayMask;
        world.z += billow * (1.45 + 0.45 * float(uLayerIndex));
        world.x += (waveB * 0.55 - waveC * 0.25) * swayMask;
        world.y += sin(u * 6.28318 + t * 0.14 + layerPhase) * 0.42 * swayMask;
    } else {
        float edgeMask = sin(clamp(aUv.x, 0.0, 1.0) * 3.14159265)
                       * sin(clamp(aUv.y, 0.0, 1.0) * 3.14159265);
        float waveA = sin(world.x * 0.075 + t * 0.24 + layerPhase) * cos(world.z * 0.068 - t * 0.17);
        float waveB = sin((world.x - world.z) * 0.048 + t * 0.19 - layerPhase * 0.7);
        billow = (waveA * 0.58 + waveB * 0.42) * edgeMask;
        world.y += billow * (0.42 + 0.18 * float(uLayerIndex));
    }

    gl_Position = uViewProjection * world;
    vWorldPosition = world.xyz;
    vec3 wn = mat3(uModel) * aNormal;
    float wnLen = length(wn);
    vWorldNormal = wnLen > 1e-4 ? (wn / wnLen) : vec3(0.0, 0.0, 1.0);
    vUv = aUv;
    vBillow = billow;
}
