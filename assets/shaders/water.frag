#version 450 core

in vec3 vWorldPosition;
in vec3 vNormal;

layout(binding = 0) uniform sampler2D uTerrain;
uniform vec3 uGrid;
uniform vec3 uEye;

out vec4 FragColor;

void main() {
    ivec2 cell = ivec2(floor((vWorldPosition.xz - uGrid.xy) * uGrid.z));
    cell = clamp(cell, ivec2(0), textureSize(uTerrain, 0) - 1);
    float depth = vWorldPosition.y - texelFetch(uTerrain, cell, 0).r;
    if (depth <= 0.0) {
        discard;
    }

    vec3 normal = normalize(vNormal);
    vec3 view = normalize(uEye - vWorldPosition);
    vec3 halfWay = normalize(view + normalize(vec3(-0.5, 1.0, 0.7)));
    float highlight = pow(max(dot(normal, halfWay), 0.0), 42.0);
    float angle = 1.0 - max(dot(normal, view), 0.0);
    float depthMix = smoothstep(0.0, 0.62, depth);
    vec3 color = mix(vec3(0.27, 0.80, 0.74), vec3(0.035, 0.36, 0.57), depthMix);
    color += vec3(0.62, 0.86, 0.92) * (0.64 * highlight + 0.22 * angle * angle);
    float alpha = mix(0.23, 0.62, depthMix) * smoothstep(0.0, 0.045, depth);
    FragColor = vec4(color, alpha);
}
