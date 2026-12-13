#version 450 core
#include "water_domain.glsl"

layout(vertices = 4) out;

in vec3 vPatchWorldPos[];
out vec3 tcWorldPos[];

layout(binding = 7) uniform sampler2D uTerrainHeight;
layout(binding = 8) uniform sampler2D uWaterState;
uniform vec2 uGridMin;
uniform vec2 uGridSize;

// Test the complete half-tile footprint. A corner-only test loses thin wet strips.
bool ContainsWater(vec2 lo, vec2 hi) {
    vec2 scale = vec2(textureSize(uWaterState, 0)) / uGridSize;
    ivec2 first = ivec2(round((lo - uGridMin) * scale));
    ivec2 end = ivec2(round((hi - uGridMin) * scale));
    for (int y = first.y; y < end.y; ++y) {
        for (int x = first.x; x < end.x; ++x) {
            ivec2 p = ivec2(x, y);
            if (WetSurface(texelFetch(uTerrainHeight, p, 0), texelFetch(uWaterState, p, 0).r)) return true;
        }
    }
    return false;
}

uniform vec3 uEye;
uniform float uWaterHeight;
uniform float uMaxTessLevel;
uniform int uDynamicTess;

float EdgeTessLevel(vec3 a, vec3 b) {
    float maxL = clamp(uMaxTessLevel, 2.0, 16.0);
    if (uDynamicTess == 0) {
        return maxL;
    }
    vec3 mid = 0.5 * (a + b);
    mid.y = max(uWaterHeight, 0.0);
    float dist = length(uEye - mid);
    // Distance-based LOD: near camera -> uMaxTessLevel, far -> 2.0.
    // Shared edge endpoints yield bit-identical levels across adjacent patches (zero cracks).
    float t = clamp((dist - 7.0) / 18.0, 0.0, 1.0);
    return mix(maxL, 2.0, t);
}

void main() {
    tcWorldPos[gl_InvocationID] = vPatchWorldPos[gl_InvocationID];
    if (gl_InvocationID == 0) {
        vec3 p0 = vPatchWorldPos[0];
        vec3 p1 = vPatchWorldPos[1];
        vec3 p2 = vPatchWorldPos[2];
        vec3 p3 = vPatchWorldPos[3];
        if (!ContainsWater(p0.xz, p2.xz)) {
            gl_TessLevelOuter[0] = 0.0;
            return;
        }
        // Quad patch outer edges: 0=(p0,p3), 1=(p0,p1), 2=(p1,p2), 3=(p2,p3)
        float e0 = EdgeTessLevel(p0, p3);
        float e1 = EdgeTessLevel(p0, p1);
        float e2 = EdgeTessLevel(p1, p2);
        float e3 = EdgeTessLevel(p2, p3);
        gl_TessLevelOuter[0] = e0;
        gl_TessLevelOuter[1] = e1;
        gl_TessLevelOuter[2] = e2;
        gl_TessLevelOuter[3] = e3;
        gl_TessLevelInner[0] = 0.5 * (e1 + e3);
        gl_TessLevelInner[1] = 0.5 * (e0 + e2);
    }
}
