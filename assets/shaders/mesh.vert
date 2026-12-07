#version 450 core

layout (location = 0) in vec3 aPosition;
layout (location = 1) in vec3 aColor;
layout (location = 2) in vec3 aNormal;
layout (location = 5) in vec2 aUv;
layout (location = 8) in vec4 aTangent;

uniform mat4 uViewProjection;
uniform mat4 uUnjitteredViewProj;
uniform mat4 uPrevViewProj;
uniform mat4 uModel;
uniform mat4 uPrevModel;
uniform mat3 uNormalMatrix;
uniform float uLightenLift;
uniform float uPrevLightenLift;

out vec3 vColor;
out vec3 vNormal;
out vec3 vWorldPosition;
out vec4 vTangent;
out vec4 vBaseMrUv;
out vec4 vNormalAoUv;
out vec2 vEmissiveUv;
out float vAlpha;
out vec4 vCurrClip;
out vec4 vPrevClip;

void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    world.y += uLightenLift;
    gl_Position = uViewProjection * world;
    vCurrClip = uUnjitteredViewProj * world;
    vec4 prevWorld = uPrevModel * vec4(aPosition, 1.0);
    prevWorld.y += uPrevLightenLift;
    vPrevClip = uPrevViewProj * prevWorld;
    vWorldPosition = world.xyz;
    vColor = aColor;
    vNormal = uNormalMatrix * aNormal;
    mat3 linearModel = mat3(uModel);
    vTangent = vec4(linearModel * aTangent.xyz, aTangent.w * (determinant(linearModel) < 0.0 ? -1.0 : 1.0));
    vBaseMrUv = vec4(aUv, aUv);
    vNormalAoUv = vec4(aUv, aUv);
    vEmissiveUv = aUv;
    vAlpha = 1.0;
}
