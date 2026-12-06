#version 450 core

#include "ibl_sampling.glsl"

in vec2 vUV;
out vec4 FragColor;
layout(binding = 0) uniform samplerCube uEnvironment;
uniform int uFace;
uniform float uRoughness;

void main() {
    vec3 n = CubeDirection(uFace, vUV);
    if (uRoughness == 0.0) {
        FragColor = vec4(textureLod(uEnvironment, n, 0.0).rgb, 1.0);
        return;
    }
    mat3 basis = SampleBasis(n);
    float resolution = float(textureSize(uEnvironment, 0).x);
    float texelSolidAngle = 4.0 * PbrPi / (6.0 * resolution * resolution);
    float alpha = uRoughness * uRoughness;
    vec3 sum = vec3(0.0);
    float weight = 0.0;
    for (uint i = 0u; i < IblSamples; ++i) {
        vec3 h = basis * SampleGGX(Hammersley(i), uRoughness);
        float nDotH = max(dot(n, h), 0.0);
        vec3 l = reflect(-n, h);
        float nDotL = max(dot(n, l), 0.0);
        if (nDotL > 0.0) {
            // V is N for the split-sum prefilter, hence V.H equals N.H.
            float pdf = max(DistributionGGX(nDotH, alpha) * 0.25, 1e-5);
            float sampleSolidAngle = 1.0 / (float(IblSamples) * pdf);
            float mip = max(0.5 * log2(sampleSolidAngle / texelSolidAngle), 0.0);
            sum += textureLod(uEnvironment, l, mip).rgb * nDotL;
            weight += nDotL;
        }
    }
    FragColor = vec4(sum / max(weight, 1e-4), 1.0);
}
