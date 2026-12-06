#version 450 core

layout (location = 0) in vec3 aPosition;
layout (location = 1) in vec3 aColor;
layout (location = 2) in vec3 aNormal;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform float uLightenLift;

out vec3 vColor;
out vec3 vNormal;
out vec3 vWorldPosition;

void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    world.y += uLightenLift;
    gl_Position = uViewProjection * world;
    vWorldPosition = world.xyz;
    vColor = aColor;
    vNormal = uNormalMatrix * aNormal;
}
