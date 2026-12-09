#version 450 core

struct GpuParticle {
    vec4 posLife;   // xyz = world position, w = remaining life (0..1)
    vec4 velSize;   // xyz = world velocity, w = size multiplier
    vec4 colorSeed; // rgb = base color, w = random seed (0..1)
};

layout(std430, binding = 2) readonly buffer WeatherParticleBuffer {
    GpuParticle particles[];
};

uniform mat4 uViewProjection;
uniform vec3 uCameraRight;
uniform vec3 uCameraUp;
uniform vec3 uCameraForward;
uniform float uSizeScale;
uniform int uStorm;
uniform int uWeather;

out vec2 vLocal;
out vec3 vColor;
out float vAlpha;
flat out float vSpeed;

void main() {
    const vec2 corners[6] = vec2[6](
        vec2(-1.0, -1.0),
        vec2( 1.0, -1.0),
        vec2( 1.0,  1.0),
        vec2(-1.0, -1.0),
        vec2( 1.0,  1.0),
        vec2(-1.0,  1.0)
    );

    vec2 corner = corners[gl_VertexID];
    GpuParticle p = particles[gl_InstanceID];
    vec3 center = p.posLife.xyz;
    float life = clamp(p.posLife.w, 0.0, 1.0);
    vec3 velocity = p.velSize.xyz;
    float size = p.velSize.w * max(uSizeScale, 0.1);

    vec3 worldOffset;
    if (uStorm != 0 || uWeather == 3) {
        // Stretch billboard along velocity projected onto the camera plane for crisp wind streaks.
        vec3 velPlane = velocity - uCameraForward * dot(velocity, uCameraForward);
        float planeLen = length(velPlane);
        vec3 axisAlong = planeLen > 1e-4 ? (velPlane / planeLen) : uCameraRight;
        vec3 axisAcross = normalize(cross(uCameraForward, axisAlong));
        float speedStretch = clamp(length(velocity) * 0.022, 0.14, 0.34);
        float halfLength = (uWeather == 3 ? 0.125 : speedStretch) * size;
        float halfWidth = (uWeather == 3 ? 0.007 : 0.026) * size;
        worldOffset = axisAlong * (corner.x * halfLength) + axisAcross * (corner.y * halfWidth);
    } else {
        float radius = (uWeather == 4 ? 0.023 : 0.042) * size;
        worldOffset = (uCameraRight * corner.x + uCameraUp * corner.y) * radius;
    }

    float fadeIn = smoothstep(1.0, 0.88, life);
    float fadeOut = smoothstep(0.0, 0.16, life);
    vSpeed = length(velocity);
    vLocal = corner;
    vColor = p.colorSeed.rgb;
    vAlpha = fadeIn * fadeOut * (uStorm != 0 ? 0.86 : mix(0.50, 0.94, p.colorSeed.w));
    if (uWeather == 3) vAlpha *= 0.42;
    if (uWeather == 4) vAlpha *= 0.30;
    gl_Position = uViewProjection * vec4(center + worldOffset, 1.0);
}
