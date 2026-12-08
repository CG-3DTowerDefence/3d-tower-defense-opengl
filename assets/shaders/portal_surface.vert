#version 450 core

layout(location = 0) in vec3 aPos;
layout(location = 5) in vec2 aUv;

uniform mat4 uViewProj;
uniform mat4 uUnjitteredViewProj;
uniform mat4 uModel;

out vec2 vUv;
out vec4 vUnjitteredClip;
out vec3 vWorld;

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    vWorld = world.xyz;
    vUv = aUv;
    vUnjitteredClip = uUnjitteredViewProj * world;
    gl_Position = uViewProj * world;
}
