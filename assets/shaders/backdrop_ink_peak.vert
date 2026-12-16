#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColor;
layout(location = 2) in vec3 aNormal;
layout(location = 5) in vec2 aUv;

uniform mat4 uViewProjection;
uniform mat4 uUnjitteredViewProj;
uniform mat4 uPrevViewProj;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;

out vec3 vWorldPosition;
out vec3 vLocalPosition;
out vec3 vNormal;
out vec2 vUv;
out vec3 vColor;
out vec4 vCurrClip;
out vec4 vPrevClip;

void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    gl_Position = uViewProjection * world;
    vCurrClip = uUnjitteredViewProj * world;
    vPrevClip = uPrevViewProj * world;
    vWorldPosition = world.xyz;
    vLocalPosition = aPosition;
    vNormal = uNormalMatrix * aNormal;
    vUv = aUv;
    vColor = aColor;
}
