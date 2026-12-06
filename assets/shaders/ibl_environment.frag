#version 450 core

#include "ibl_sampling.glsl"

in vec2 vUV;
out vec4 FragColor;
layout(binding = 0) uniform sampler2D uEquirectangular;
uniform int uFace;
uniform bool uExternalHdr;

vec3 ProceduralSky(vec3 ray) {
    const vec3 sun = normalize(vec3(-0.5, 1.0, 0.7));
    float height = max(ray.y, 0.0);
    float angle = max(dot(ray, sun), 0.0);
    // An analytic clear-sky approximation with Rayleigh and Mie phase terms.
    float rayleigh = 0.75 * (1.0 + angle * angle);
    const float g = 0.82;
    float mie = (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * angle, 0.01), 1.5);
    vec3 sky = mix(vec3(0.72, 0.66, 0.50), vec3(0.11, 0.31, 0.76), pow(height, 0.45)) * rayleigh;
    sky += vec3(0.92, 0.61, 0.32) * mie * 0.075;
    vec3 ground = vec3(0.12, 0.14, 0.19) + 0.13 * exp(min(ray.y, 0.0) * 9.0);
    float disc = smoothstep(cos(0.022), cos(0.016), angle) * 48.0;
    return mix(ground, sky, smoothstep(-0.04, 0.08, ray.y)) + disc * vec3(1.0, 0.86, 0.60);
}

void main() {
    vec3 ray = CubeDirection(uFace, vUV);
    vec2 sphereUv = vec2(atan(ray.z, ray.x) / (2.0 * PbrPi) + 0.5,
                         acos(clamp(ray.y, -1.0, 1.0)) / PbrPi);
    vec3 color = uExternalHdr ? max(texture(uEquirectangular, sphereUv).rgb, 0.0) : ProceduralSky(ray);
    FragColor = vec4(min(color, vec3(60000.0)), 1.0);
}
