#version 450 core

#include "ibl_sampling.glsl"
#include "atmosphere_common.glsl"

in vec2 vUV;
out vec4 FragColor;

layout(binding = 0) uniform sampler2D uSkyViewLut;
uniform int uFace;

void main() {
    vec3 ray = CubeDirection(uFace, vUV);
    vec2 skyUv = DirToSkyViewUv(ray);
    vec3 color = max(textureLod(uSkyViewLut, skyUv, 0.0).rgb, vec3(0.0));
    FragColor = vec4(min(color, vec3(60000.0)), 1.0);
}
