#version 450 core

layout(location = 0) in vec3 aPosition;

uniform mat4 uViewProjection;
uniform float uWaterHeight;
uniform float uTime;
uniform float uWaveHeight;
uniform float uWaveScale;
uniform float uWaveSpeed;
uniform int uDepthMode;

out vec3 vWorldPosition;
out vec3 vNormal;
out vec2 vGridUv;

void main() {
    float scale = uDepthMode != 0 ? max(uWaveScale, 0.1) : 1.0;
    float speed = uDepthMode != 0 ? uWaveSpeed : 1.0;
    float amplitude = uDepthMode != 0 ? uWaveHeight * 0.25 : uWaveHeight;
    vec2 first = vec2(3.1, 1.0) * scale;
    vec2 second = vec2(-1.4, 3.8) * scale;
    float a = dot(aPosition.xz, first) - uTime * 2.5 * speed;
    float b = dot(aPosition.xz, second) + uTime * 1.9 * speed;
    float wave = amplitude * (0.58 * sin(a) + 0.42 * sin(b));
    vec2 slope = amplitude * (0.58 * cos(a) * first + 0.42 * cos(b) * second);
    vWorldPosition = vec3(aPosition.x, uWaterHeight + wave, aPosition.z);
    vNormal = normalize(vec3(-slope.x, 1.0, -slope.y));
    vGridUv = vec2(0.0);
    gl_Position = uViewProjection * vec4(vWorldPosition, 1.0);
}
