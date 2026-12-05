#version 450 core

layout(location = 0) in vec3 aPosition;

uniform mat4 uViewProjection;
uniform float uWaterHeight;
uniform float uTime;
uniform float uWaveHeight;

out vec3 vWorldPosition;
out vec3 vNormal;

void main() {
    vec2 first = vec2(3.1, 1.0);
    vec2 second = vec2(-1.4, 3.8);
    float a = dot(aPosition.xz, first) - uTime * 2.5;
    float b = dot(aPosition.xz, second) + uTime * 1.9;
    float wave = uWaveHeight * (0.58 * sin(a) + 0.42 * sin(b));
    vec2 slope = uWaveHeight * (0.58 * cos(a) * first + 0.42 * cos(b) * second);
    vWorldPosition = vec3(aPosition.x, uWaterHeight + wave, aPosition.z);
    vNormal = normalize(vec3(-slope.x, 1.0, -slope.y));
    gl_Position = uViewProjection * vec4(vWorldPosition, 1.0);
}
