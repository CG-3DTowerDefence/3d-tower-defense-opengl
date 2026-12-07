#version 450 core

layout(binding = 0) uniform sampler3D uFroxelIntegrated;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform vec2 uProjZ;
uniform float uIntensity;
uniform int uViewOnly;

out vec4 FragColor;

const float kFroxelNear = 0.25;
const float kFroxelFar = 45.0;

float LinearDepth(float d) {
    return uProjZ.y / (d * 2.0 - 1.0 + uProjZ.x);
}

float ViewZToSliceW(float viewZ) {
    return clamp(log(max(viewZ, kFroxelNear) / kFroxelNear) / log(kFroxelFar / kFroxelNear), 0.0, 1.0);
}

void main() {
    ivec2 extent = textureSize(uSceneDepth, 0);
    ivec2 px = clamp(ivec2(gl_FragCoord.xy), ivec2(0), extent - ivec2(1));
    vec2 uv = (vec2(px) + 0.5) / vec2(extent);

    float rawDepth = texelFetch(uSceneDepth, px, 0).r;
    bool isSky = rawDepth >= 0.99999;
    float viewZ = isSky ? kFroxelFar : LinearDepth(rawDepth);
    float sliceW = ViewZToSliceW(viewZ);

    // Single hardware trilinear lookup in the integrated 3D Froxel volume.
    vec4 fog = textureLod(uFroxelIntegrated, vec3(uv, sliceW), 0.0);
    vec3 scat = fog.rgb * max(uIntensity, 0.0);
    float trans = clamp(fog.a, 0.0, 1.0);

    // Keep physical skybox crisp in the far background while preserving low-altitude atmospheric haze.
    if (isSky) {
        trans = mix(trans, 1.0, 0.35);
    }

    if (uViewOnly != 0) {
        FragColor = vec4(scat + vec3(1.0 - trans) * 0.12, 1.0);
        return;
    }

    // Blended with glBlendFunc(GL_ONE, GL_SRC_ALPHA) -> dst = scat + dst * trans (zero extra color copy!).
    FragColor = vec4(scat, trans);
}
