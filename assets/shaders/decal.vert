#version 450 core

layout(location = 0) in vec3 aPosition;

uniform mat4 uViewProj;
uniform mat4 uModel;
out vec2 vPlanar;
out vec3 vDecalWorld;

void main() {
    vPlanar = aPosition.xz;
    vec4 world = uModel * vec4(aPosition, 1.0);
    vDecalWorld = world.xyz;
    gl_Position = uViewProj * world;
}
