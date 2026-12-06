#version 450 core

#include "ibl_sampling.glsl"

in vec2 vUV;
out vec4 FragColor;
layout(binding = 0) uniform samplerCube uEnvironment;
uniform int uFace;

void main() {
    mat3 basis = SampleBasis(CubeDirection(uFace, vUV));
    vec3 sum = vec3(0.0);
    for (uint i = 0u; i < IblSamples; ++i) {
        vec2 xi = Hammersley(i);
        float phi = 2.0 * PbrPi * xi.x;
        float r = sqrt(xi.y);
        vec3 local = vec3(r * cos(phi), r * sin(phi), sqrt(1.0 - xi.y));
        // The cosine weight cancels the sampling PDF apart from pi.
        sum += textureLod(uEnvironment, basis * local, 4.0).rgb;
    }
    FragColor = vec4(sum * (PbrPi / float(IblSamples)), 1.0);
}
