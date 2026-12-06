#version 450 core

layout (location = 0) in vec3 aPosition;
layout (location = 1) in vec3 aColor;
layout (location = 2) in vec3 aNormal;
layout (location = 3) in uvec4 aJoints;
layout (location = 4) in vec4 aWeights;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform mat4 uJoints[64];
uniform float uLightenLift;

out vec3 vColor;
out vec3 vNormal;
out vec3 vWorldPosition;

void main() {
    mat4 skin =
        uJoints[aJoints.x] * aWeights.x +
        uJoints[aJoints.y] * aWeights.y +
        uJoints[aJoints.z] * aWeights.z +
        uJoints[aJoints.w] * aWeights.w;

    vec4 local = skin * vec4(aPosition, 1.0);
    vec4 world = uModel * local;
    world.y += uLightenLift;

    gl_Position = uViewProjection * world;
    vWorldPosition = world.xyz;
    vColor = aColor;
    vNormal = uNormalMatrix * (mat3(skin) * aNormal);
}
