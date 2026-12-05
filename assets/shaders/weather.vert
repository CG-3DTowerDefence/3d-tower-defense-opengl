#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in float aSeed;
layout(location = 2) in vec3 aVelocity;

uniform mat4 uViewProjection;
uniform float uViewportScale;
uniform int uStorm;

out float vSeed;
out vec2 vDirection;

void main() {
    gl_Position = uViewProjection * vec4(aPosition, 1.0);
    vec4 tip = uViewProjection * vec4(aPosition + aVelocity * 0.035, 1.0);
    vec2 screen = (tip.xy / max(tip.w, 0.001) - gl_Position.xy / max(gl_Position.w, 0.001))
                  * vec2(1.0, -1.0);
    vDirection = length(screen) > 0.00001 ? normalize(screen) : vec2(1.0, 0.0);
    vSeed = aSeed;
    float nominal = uStorm != 0 ? mix(10.0, 20.0, aSeed) : mix(3.0, 7.0, aSeed);
    gl_PointSize = clamp(nominal * uViewportScale * 19.0 / max(gl_Position.w, 1.0), 1.0, 32.0);
}
