#include "pbr.glsl"

const uint IblSamples = 128u;

vec2 Hammersley(uint sampleIndex) {
    return vec2(float(sampleIndex) / float(IblSamples),
                float(bitfieldReverse(sampleIndex)) * 2.3283064365386963e-10);
}

mat3 SampleBasis(vec3 normal) {
    vec3 up = abs(normal.z) < 0.999 ? vec3(0, 0, 1) : vec3(1, 0, 0);
    vec3 tangent = normalize(cross(up, normal));
    return mat3(tangent, cross(normal, tangent), normal);
}

vec3 SampleGGX(vec2 xi, float roughness) {
    float alpha = roughness * roughness;
    float a2 = alpha * alpha;
    float cosine = sqrt((1.0 - xi.y) / (1.0 + (a2 - 1.0) * xi.y));
    float sine = sqrt(max(0.0, 1.0 - cosine * cosine));
    float phi = 2.0 * PbrPi * xi.x;
    return vec3(cos(phi) * sine, sin(phi) * sine, cosine);
}

vec3 CubeDirection(int face, vec2 uv) {
    vec2 p = 2.0 * uv - 1.0;
    if (face == 0) return normalize(vec3(1.0, -p.y, -p.x));
    if (face == 1) return normalize(vec3(-1.0, -p.y, p.x));
    if (face == 2) return normalize(vec3(p.x, 1.0, p.y));
    if (face == 3) return normalize(vec3(p.x, -1.0, -p.y));
    if (face == 4) return normalize(vec3(p.x, -p.y, 1.0));
    return normalize(vec3(-p.x, -p.y, -1.0));
}
