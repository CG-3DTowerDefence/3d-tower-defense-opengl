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
uniform float uAnimationTime = 0.0;
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);

out vec2 vLocal;
out vec3 vColor;
out float vAlpha;
out float vLeafFaceLight;
flat out float vSpeed;
flat out float vSeed;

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
    float seed = p.colorSeed.w;

    vec3 worldOffset;
    float leafLight = 0.65;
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
    } else if (uWeather == 4) {
        // High-precision 3D tumbling 5-lobe red maple leaf strictly driven by AnimationTime().
        float t = uAnimationTime;
        float spinDir = seed > 0.5 ? 1.0 : -1.0;
        float spinSpeed = mix(0.85, 2.05, fract(seed * 7.31)) * spinDir;
        float spinAngle = t * spinSpeed + seed * 41.7;
        float cs = cos(spinAngle);
        float sn = sin(spinAngle);

        float tumbleSpeed = mix(1.30, 2.55, fract(seed * 13.17));
        float tumblePhase = t * tumbleSpeed + seed * 29.3 + center.y * 0.7;
        float pitchCos = cos(tumblePhase);
        float pitchSin = sin(tumblePhase);
        // Foreshorten the leaf smoothly as it flips in 3D without collapsing to 0-pixel aliasing lines.
        float flipScale = (pitchCos >= 0.0 ? 1.0 : -1.0) * mix(0.24, 1.0, abs(pitchCos));

        vec3 leafRight = uCameraRight * cs + uCameraUp * sn;
        vec3 leafUp    = -uCameraRight * sn + uCameraUp * cs;

        // Subtle flutter tilt along the leaf's secondary axis for natural 3D depth.
        vec3 tiltedUp = normalize(leafUp * flipScale + uCameraForward * (pitchSin * 0.65));
        vec3 leafNormal = normalize(cross(leafRight, tiltedUp));
        vec3 sunDir = normalize(uLightDirection);

        float ndl = dot(leafNormal, sunDir);
        float litSide = clamp(ndl * 0.5 + 0.5, 0.0, 1.0);
        float translucentBack = pow(clamp(dot(-uCameraForward, sunDir), 0.0, 1.0), 2.2) * (1.0 - abs(ndl) * 0.45);
        leafLight = clamp(litSide * 0.78 + translucentBack * 0.34 + 0.12 * abs(pitchCos), 0.0, 1.0);

        float radius = 0.116 * size;
        worldOffset = (leafRight * corner.x + leafUp * (corner.y * flipScale)) * radius;
    } else {
        float radius = 0.042 * size;
        worldOffset = (uCameraRight * corner.x + uCameraUp * corner.y) * radius;
    }

    float fadeIn = smoothstep(1.0, 0.88, life);
    float fadeOut = smoothstep(0.0, 0.16, life);
    vSpeed = length(velocity);
    vSeed = seed;
    vLocal = corner;
    vColor = p.colorSeed.rgb;
    vLeafFaceLight = leafLight;
    if (uWeather == 4) {
        vAlpha = fadeIn * fadeOut * mix(0.84, 0.98, seed);
    } else {
        vAlpha = fadeIn * fadeOut * (uStorm != 0 ? 0.86 : mix(0.50, 0.94, seed));
        if (uWeather == 3) vAlpha *= 0.42;
    }
    gl_Position = uViewProjection * vec4(center + worldOffset, 1.0);
}
