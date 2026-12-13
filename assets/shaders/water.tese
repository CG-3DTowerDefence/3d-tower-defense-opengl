#version 450 core
#include "water_domain.glsl"

layout(quads, fractional_even_spacing, ccw) in;

in vec3 tcWorldPos[];

out vec3 vWorldPosition;
out vec3 vNormal;
out vec2 vGridUv;

layout(binding = 7) uniform sampler2D uTerrainHeight;
layout(binding = 8) uniform sampler2D uWaterState;

uniform mat4 uViewProjection;
uniform vec2 uGridMin;
uniform vec2 uGridSize;
uniform float uTime;
uniform float uWaveScale;
uniform float uWaveSpeed;
uniform float uWindForce;
uniform int uStorm;

// The patch owns its bed. At a cliff use the inner sample on this side of the seam.
float SurfaceY(ivec2 p, ivec2 dims, vec4 bed, float fallback) {
    p = clamp(p, ivec2(0), dims - 1);
    vec4 other = texelFetch(uTerrainHeight, p, 0);
    float h = texelFetch(uWaterState, p, 0).r;
    return SameWaterBed(bed, other) && WetSurface(other, h) ? bed.r + h : fallback;
}

void main() {
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;
    vec3 p0 = mix(tcWorldPos[0], tcWorldPos[1], u);
    vec3 p1 = mix(tcWorldPos[3], tcWorldPos[2], u);
    vec3 world = mix(p0, p1, v);

    vec2 gridUv = (world.xz - uGridMin) / uGridSize;
    ivec2 dims = textureSize(uWaterState, 0);
    vec2 scale = vec2(dims) / uGridSize;
    ivec2 lo = ivec2(round((tcWorldPos[0].xz - uGridMin) * scale));
    ivec2 hi = ivec2(round((tcWorldPos[2].xz - uGridMin) * scale)) - 1;
    ivec2 p = clamp(ivec2(floor(gridUv * vec2(dims))), ivec2(0), dims - 1);
    ivec2 coord = clamp(p, lo, hi);
    vec4 bed = texelFetch(uTerrainHeight, coord, 0);
    float h = texelFetch(uWaterState, coord, 0).r;
    bool isWet = WetSurface(bed, h);
    // Same-plane wet edges choose the same sample on both sides (including patch corners).
    if (isWet && any(notEqual(coord, p))) {
        vec4 next = texelFetch(uTerrainHeight, p, 0);
        float depth = texelFetch(uWaterState, p, 0).r;
        if (SameWaterBed(bed, next) && WetSurface(next, depth) &&
            WetBridge(uTerrainHeight, uWaterState, bed, coord, p)) {
            coord = p;
            h = depth;
        }
    }
    float centerH = tcWorldPos[0].y + (isWet ? h : 0.0);
    float microWave = 0.0;
    if (isWet) {
        // Subtle wind-driven micro-wave displacement strictly gated by water presence.
        float wet = smoothstep(0.005, 0.045, h);
        // A trough must not expose individual texels inside a shallow pool.
        float windAmp = min(0.45 * h, wet * uWindForce * (uStorm != 0 ? 0.030 : 0.010));
        float s = max(uWaveScale, 0.25);
        float spd = uWaveSpeed;
        float phaseA = dot(world.xz, vec2(2.6, 0.9) * s) - uTime * 2.8 * spd;
        float phaseB = dot(world.xz, vec2(-1.2, 3.1) * s) + uTime * 2.1 * spd;
        microWave = windAmp * (0.62 * sin(phaseA) + 0.38 * sin(phaseB));
    }

    world.y = centerH + microWave;

    // Clean wet-only finite-difference normal from exact SWE surface height (b + h).
    float hL = SurfaceY(coord + ivec2(-1, 0), dims, bed, centerH);
    float hR = SurfaceY(coord + ivec2( 1, 0), dims, bed, centerH);
    float hT = SurfaceY(coord + ivec2( 0,-1), dims, bed, centerH);
    float hB = SurfaceY(coord + ivec2( 0, 1), dims, bed, centerH);
    float worldDx = 2.0 * uGridSize.x / float(dims.x);
    float worldDz = 2.0 * uGridSize.y / float(dims.y);
    vec3 sweNormal = isWet
        ? normalize(vec3(-(hR - hL) / worldDx, 1.0, -(hB - hT) / worldDz))
        : vec3(0.0, 1.0, 0.0);

    vWorldPosition = world;
    vNormal = sweNormal;
    vGridUv = gridUv;
    gl_Position = uViewProjection * vec4(world, 1.0);
}
