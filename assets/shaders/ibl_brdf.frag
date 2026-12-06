#version 450 core

#include "ibl_sampling.glsl"

in vec2 vUV;
out vec2 FragColor;

void main() {
    float nDotV = clamp(vUV.x, 0.001, 1.0);
    float roughness = max(vUV.y, 0.001);
    float alpha = roughness * roughness;
    vec3 v = vec3(sqrt(max(0.0, 1.0 - nDotV * nDotV)), 0.0, nDotV);
    vec2 sum = vec2(0.0);
    for (uint i = 0u; i < IblSamples; ++i) {
        vec3 h = SampleGGX(Hammersley(i), roughness);
        vec3 l = reflect(-v, h);
        float nDotL = max(l.z, 0.0);
        if (nDotL > 0.0) {
            float vDotH = max(dot(v, h), 0.0);
            float visibility = GeometrySmith(nDotV, nDotL, 0.5 * alpha) * vDotH /
                               max(h.z * nDotV, 1e-5);
            float fresnel = pow(1.0 - vDotH, 5.0);
            sum += vec2(1.0 - fresnel, fresnel) * visibility;
        }
    }
    FragColor = sum / float(IblSamples);
}
