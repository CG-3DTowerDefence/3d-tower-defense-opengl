#version 450 core

// Matches StaticMesh VAO attribute layout (0=pos, 2=normal, 5=uv, 8=tangent).
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec3 aNormal;
layout(location = 5) in vec2 aUv;
layout(location = 8) in vec4 aTangent;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUv;
out vec4 vTangent;
out vec3 vLocal;

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    vWorld = world.xyz;
    vNormal = normalize(uNormalMatrix * aNormal);
    vUv = aUv;
    vec3 t = normalize(uNormalMatrix * aTangent.xyz);
    vTangent = vec4(t, aTangent.w);
    vLocal = aPos;
    gl_Position = uViewProj * world;
}
