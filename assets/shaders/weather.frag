#version 450 core

uniform int uStorm;
in float vSeed;
in vec2 vDirection;
layout(location = 0) out vec4 FragColor;
layout(location = 2) out float Reactive;

void main() {
    vec2 p = gl_PointCoord * 2.0 - 1.0;
    if (uStorm != 0) {
        vec2 across = vec2(-vDirection.y, vDirection.x);
        float along = dot(p, vDirection);
        float width = dot(p, across);
        float shape = 1.0 - smoothstep(0.15, 1.0, length(vec2(along, width * 5.8)));
        vec3 violet = vec3(0.77, 0.37, 0.98);
        vec3 ember = vec3(1.0, 0.56, 0.27);
        FragColor = vec4(mix(violet, ember, smoothstep(0.25, 0.75, vSeed)), shape * 0.83);
    } else {
        float shape = 1.0 - smoothstep(0.15, 0.95, length(p));
        FragColor = vec4(0.84, 0.94, 1.0, shape * mix(0.45, 0.93, vSeed));
    }
    Reactive = (uStorm != 0 ? 0.55 : 0.15) * smoothstep(0.01, 0.35, FragColor.a);
}
