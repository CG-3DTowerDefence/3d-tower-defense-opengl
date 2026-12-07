#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 9) in uint aVisibleInstanceIndex;

struct GpuInstanceInput {
    mat4 model;
    mat4 prevModel;
    vec4 worldSphere;
    vec4 worldHalfExtent;
    vec4 colorTint;
    vec4 emissiveOverride;
    uint submeshId;
    uint materialId;
    uint flags;
    uint pad;
};

layout(std430, binding = 0) readonly buffer InstanceInputBuffer {
    GpuInstanceInput instances[];
};

uniform mat4 uViewProjection;

void main() {
    vec4 world = instances[aVisibleInstanceIndex].model * vec4(aPosition, 1.0);
    gl_Position = uViewProjection * world;
}
