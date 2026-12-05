#version 450 core

in vec3 vColor;
in vec3 vNormal;
in vec3 vWorldPosition;

uniform vec4 uTint;
uniform int uLit;
uniform int uDarkness;
uniform float uEmission;
uniform float uHitFlash;
uniform float uLighten;
uniform vec4 uResonance; // Opacity, suppression, animation time and spread progress.
uniform int uFrostSurface;
uniform int uStormAtmosphere;
uniform vec3 uEye;
uniform vec3 uGrid; // World origin X/Z and reciprocal tile width.
layout(binding = 0) uniform sampler2D uTerrain;

out vec4 FragColor;

void main() {
    if (uResonance.x > 0.0) {
        vec2 grid = (vWorldPosition.xz - uGrid.xy) * uGrid.z;
        vec2 edge = abs(fract(grid) - 0.5);
        float time = uResonance.z;
        float waves = sin(dot(grid, vec2(21.0, -17.0)) + sin(grid.y * 21.0 + time) * 2.4);
        float threads = smoothstep(0.45, 0.96, waves * cos(dot(grid, vec2(15.0, 20.0)) - 0.7 * time));
        float rim = smoothstep(0.30, 0.46, max(edge.x, edge.y));
        float pulse = (0.68 + 0.18 * sin(time * 3.0 + dot(grid, vec2(3.0, 4.0)))) *
                      (0.65 + 0.35 * uResonance.w);
        float glow = mix(pulse, 0.13, uResonance.y);
        vec3 color = mix(vec3(0.10, 0.053, 0.24), vec3(0.26, 0.33, 0.71), threads * glow);
        color += vec3(0.18, 0.41, 0.77) * rim * glow;
        float opacity = smoothstep(0.0, 1.0, uResonance.x);
        FragColor = vec4(color, opacity * (0.76 + 0.17 * rim));
        return;
    }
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
    color = mix(color, uTint.rgb, uEmission);
    color = mix(color, vec3(0.22, 0.93, 1.0), uLighten * (0.64 + 0.19 * diffuse));
    color = mix(color, vec3(1.0, 0.99, 0.94), uHitFlash);
    FragColor = vec4(color, uTint.a);
}
