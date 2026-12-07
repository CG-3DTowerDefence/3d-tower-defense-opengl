#version 450 core

layout (location = 0) in vec3 aPosition;
layout (location = 1) in vec3 aColor;
layout (location = 2) in vec3 aNormal;
layout (location = 3) in uvec4 aJoints;
layout (location = 4) in vec4 aWeights;
layout (location = 5) in vec4 aBaseMrUv;
layout (location = 6) in vec4 aNormalAoUv;
layout (location = 7) in vec2 aEmissiveUv;
layout (location = 8) in vec4 aTangent;
layout (location = 9) in float aAlpha;

uniform mat4 uViewProjection;
uniform mat4 uUnjitteredViewProj;
uniform mat4 uPrevViewProj;
uniform mat4 uModel;
uniform mat4 uPrevModel;
uniform mat3 uNormalMatrix;
uniform mat4 uJoints[64];
uniform mat4 uPrevJoints[64];
uniform float uLightenLift;
uniform float uPrevLightenLift;
uniform bool uPbr;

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
    mat4 skin =
        uJoints[aJoints.x] * aWeights.x +
        uJoints[aJoints.y] * aWeights.y +
        uJoints[aJoints.z] * aWeights.z +
        uJoints[aJoints.w] * aWeights.w;

    mat4 prevSkin =
        uPrevJoints[aJoints.x] * aWeights.x +
        uPrevJoints[aJoints.y] * aWeights.y +
        uPrevJoints[aJoints.z] * aWeights.z +
        uPrevJoints[aJoints.w] * aWeights.w;

    vec4 local = skin * vec4(aPosition, 1.0);
    vec4 world = uModel * local;
    world.y += uLightenLift;

    vec4 prevLocal = prevSkin * vec4(aPosition, 1.0);
    vec4 prevWorld = uPrevModel * prevLocal;
    prevWorld.y += uPrevLightenLift;

    gl_Position = uViewProjection * world;
    vCurrClip = uUnjitteredViewProj * world;
    vPrevClip = uPrevViewProj * prevWorld;
    vWorldPosition = world.xyz;
    vColor = aColor;
    mat3 linearSkin = mat3(skin);
    float skinDet = determinant(linearSkin);
    mat3 skinNormal = uPbr && abs(skinDet) > 0.00001 ? transpose(inverse(linearSkin)) : linearSkin;
    vNormal = uNormalMatrix * (skinNormal * aNormal);
    mat3 combined = mat3(uModel) * linearSkin;
    vTangent = vec4(combined * aTangent.xyz, aTangent.w * (determinant(combined) < 0.0 ? -1.0 : 1.0));
    vBaseMrUv = aBaseMrUv;
    vNormalAoUv = aNormalAoUv;
    vEmissiveUv = aEmissiveUv;
    vAlpha = aAlpha;
}
