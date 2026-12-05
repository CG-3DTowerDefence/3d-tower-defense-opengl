#version 450 core

in vec3 vColor;
in vec3 vNormal;
in vec3 vWorldPosition;

uniform vec4 uTint;
uniform int uLit;
uniform int uDarkness;
uniform float uEmission;
uniform int uFrostSurface;
uniform int uStormAtmosphere;
uniform vec3 uEye;
uniform vec3 uGrid; // World origin X/Z and reciprocal tile width.
layout(binding = 0) uniform sampler2D uTerrain;

out vec4 FragColor;

void main() {
    vec3 lightDirection = normalize(vec3(-0.5, 1.0, 0.7));
    vec3 normal = normalize(vNormal);
    float diffuse = max(dot(normal, lightDirection), 0.0);
    float light = uLit != 0 ? 0.48 + 0.52 * diffuse : 1.0;
    vec3 color = vColor * uTint.rgb * light;
    if (uFrostSurface != 0) {
        float veins = sin(dot(vWorldPosition.xz, vec2(11.0, 23.0))) *
                      sin(dot(vWorldPosition.xz, vec2(-19.0, 15.0)));
        float frost = clamp(0.30 + 0.38 * normal.y + 0.13 * veins, 0.1, 0.78);
        vec3 halfway = normalize(lightDirection + normalize(uEye - vWorldPosition));
        float specular = pow(max(dot(normal, halfway), 0.0), 24.0);
        color = mix(color, vec3(0.55, 0.74, 0.86) * light, frost) +
                vec3(0.30, 0.42, 0.49) * specular;
    }
    if (uLit != 0 && uStormAtmosphere != 0) {
        vec3 haze = vec3(0.17, 0.088, 0.20);
        color = mix(color * vec3(0.84, 0.57, 0.79), haze, 0.3);
    }
    if (uLit != 0 && uDarkness != 0) {
        ivec2 cell = ivec2(floor((vWorldPosition.xz - uGrid.xy) * uGrid.z));
        cell = clamp(cell, ivec2(0), textureSize(uTerrain, 0) - 1);
        float vision = texelFetch(uTerrain, cell, 0).g;
        vec3 night = vec3(0.11, 0.15, 0.24);
        vec3 lamp = vec3(1.04, 1.03, 0.87);
        color *= mix(night, lamp, vision);
    }
    FragColor = vec4(mix(color, uTint.rgb, uEmission), uTint.a);
}
