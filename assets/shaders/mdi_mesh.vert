#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColor;
layout(location = 2) in vec3 aNormal;
layout(location = 5) in vec2 aUv;
layout(location = 8) in vec4 aTangent;
// Pure OpenGL 4.5 Core: instanced attribute (divisor = 1) automatically fetches visibleIndices[baseInstance + gl_InstanceID]!
layout(location = 9) in uint aVisibleInstanceIndex;

struct GpuInstanceInput {
    mat4 model;
    mat4 prevModel;
    vec4 worldSphere;
    vec4 worldHalfExtent;
    vec4 colorTint;        // rgb = tint * brightness, a = hitFlash
    vec4 emissiveOverride; // rgb = extra emissive, a = unused
    uint submeshId;
    uint materialId;
    uint flags;
    uint pad;
};

layout(std430, binding = 0) readonly buffer InstanceInputBuffer {
    GpuInstanceInput instances[];
};

uniform mat4 uViewProjection;
uniform mat4 uUnjitteredViewProj;
uniform mat4 uPrevViewProj;

out vec3 vColor;
out vec3 vNormal;
out vec4 vTangent;
out vec2 vUv;
out vec3 vWorldPosition;
out vec4 vCurrClip;
out vec4 vPrevClip;
out vec4 vColorTint;
out vec3 vEmissiveOverride;
flat out uint vMaterialId;

void main() {
    GpuInstanceInput inst = instances[aVisibleInstanceIndex];

    vec4 world = inst.model * vec4(aPosition, 1.0);
    vec4 prevWorld = inst.prevModel * vec4(aPosition, 1.0);
    mat3 linearModel = mat3(inst.model);
    mat3 normalMat = transpose(inverse(linearModel));

    vColor = aColor;
    vNormal = normalMat * aNormal;
    vTangent = vec4(linearModel * aTangent.xyz, aTangent.w * (determinant(linearModel) < 0.0 ? -1.0 : 1.0));
    vUv = aUv;
    vWorldPosition = world.xyz;
    vCurrClip = uUnjitteredViewProj * world;
    vPrevClip = uPrevViewProj * prevWorld;
    vColorTint = inst.colorTint;
    vEmissiveOverride = inst.emissiveOverride.rgb;
    vMaterialId = inst.materialId;

    gl_Position = uViewProjection * world;
}
