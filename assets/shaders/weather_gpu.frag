#version 450 core

uniform int uStorm;
uniform float uEmissiveBoost;

in vec2 vLocal;
in vec3 vColor;
in float vAlpha;

out vec4 FragColor;

void main() {
    float shape;
    if (uStorm != 0) {
        // Soft tapered wind-streak capsule.
        float dist = length(vec2(vLocal.x, vLocal.y * 1.25));
        shape = 1.0 - smoothstep(0.18, 1.0, dist);
    } else {
        // Soft circular snowflake with bright core.
        float dist = length(vLocal);
        shape = 1.0 - smoothstep(0.15, 0.98, dist);
    }
    if (shape <= 0.002) {
        discard;
    }

    vec3 color = vColor;
    if (uStorm != 0) {
        // HDR boost triggers soft Step 5A Bloom on Originium Storm dust.
        color *= max(uEmissiveBoost, 0.1) * (0.75 + 0.55 * shape);
    }
    FragColor = vec4(color, shape * vAlpha);
}
