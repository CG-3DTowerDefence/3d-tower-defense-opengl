#version 450 core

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

// Sample exact (non-blurred) wet surface height so GL_LINEAR never blends road b=0 with cliff b=0.85.
float SampleWetSurfaceY(ivec2 coord, ivec2 dims, float fallbackH) {
    ivec2 c = clamp(coord, ivec2(0), dims - 1);
    vec4 terr = texelFetch(uTerrainHeight, c, 0);
    float h = max(0.0, texelFetch(uWaterState, c, 0).r);
    if (terr.g > 0.5 || h < 0.005) {
        return fallbackH;
    }
    return terr.r + h;
}

// Search 8-neighborhood at 1, 2, and 4 fluid texels (using exact texelFetch) for adjacent wet surface height.
// Flattening dry boundary vertices onto the neighbor water plane prevents any triangle from
// climbing up vertical high-ground walls like a translucent tent.
bool FindNeighborWetY(ivec2 coord, ivec2 dims, out float wetY) {
    const ivec2 dirs[8] = ivec2[8](
        ivec2(-1,  0), ivec2( 1,  0), ivec2( 0, -1), ivec2( 0,  1),
        ivec2(-1, -1), ivec2( 1, -1), ivec2(-1,  1), ivec2( 1,  1)
    );
    const int radii[3] = int[3](1, 2, 4);
    float sumY = 0.0;
    float count = 0.0;
    for (int ring = 0; ring < 3; ++ring) {
        int r = radii[ring];
        for (int i = 0; i < 8; ++i) {
            ivec2 nb = clamp(coord + dirs[i] * r, ivec2(0), dims - 1);
            vec4 nbTerr = texelFetch(uTerrainHeight, nb, 0);
            float nbH = max(0.0, texelFetch(uWaterState, nb, 0).r);
            if (nbTerr.g < 0.5 && nbH >= 0.005) {
                sumY += nbTerr.r + nbH;
                count += 1.0;
            }
        }
        if (count > 0.0) {
            wetY = sumY / count;
            return true;
        }
    }
    wetY = 0.0;
    return false;
}

void main() {
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;
    vec3 p0 = mix(tcWorldPos[0], tcWorldPos[1], u);
    vec3 p1 = mix(tcWorldPos[3], tcWorldPos[2], u);
    vec3 world = mix(p0, p1, v);

    vec2 gridUv = (world.xz - uGridMin) / uGridSize;
    vec2 cUv = clamp(gridUv, vec2(0.002), vec2(0.998));
    ivec2 dims = textureSize(uWaterState, 0);
    ivec2 coord = clamp(ivec2(floor(cUv * vec2(dims))), ivec2(0), dims - 1);
    vec2 texel = 1.0 / vec2(dims);
    vec4 terr = texelFetch(uTerrainHeight, coord, 0);
    float b = terr.r;
    float h = max(0.0, texelFetch(uWaterState, coord, 0).r);

    bool isWet = (h >= 0.005) && (terr.g < 0.5);
    float centerH = b;
    float microWave = 0.0;
    if (isWet) {
        centerH = b + h;
        // Subtle wind-driven micro-wave displacement strictly gated by water presence.
        float wet = smoothstep(0.005, 0.045, h);
        float windAmp = wet * uWindForce * (uStorm != 0 ? 0.030 : 0.010);
        float s = max(uWaveScale, 0.25);
        float spd = uWaveSpeed;
        float phaseA = dot(world.xz, vec2(2.6, 0.9) * s) - uTime * 2.8 * spd;
        float phaseB = dot(world.xz, vec2(-1.2, 3.1) * s) + uTime * 2.1 * spd;
        microWave = windAmp * (0.62 * sin(phaseA) + 0.38 * sin(phaseB));
    } else {
        float nbWetY = 0.0;
        if (FindNeighborWetY(coord, dims, nbWetY)) {
            centerH = nbWetY;
        }
    }

    world.y = centerH + microWave;

    // Clean wet-only finite-difference normal from exact SWE surface height (b + h).
    float hL = SampleWetSurfaceY(coord + ivec2(-1, 0), dims, centerH);
    float hR = SampleWetSurfaceY(coord + ivec2( 1, 0), dims, centerH);
    float hT = SampleWetSurfaceY(coord + ivec2( 0,-1), dims, centerH);
    float hB = SampleWetSurfaceY(coord + ivec2( 0, 1), dims, centerH);
    float worldDx = 2.0 * uGridSize.x * texel.x;
    float worldDz = 2.0 * uGridSize.y * texel.y;
    vec3 sweNormal = isWet
        ? normalize(vec3(-(hR - hL) / worldDx, 1.0, -(hB - hT) / worldDz))
        : vec3(0.0, 1.0, 0.0);

    vWorldPosition = world;
    vNormal = sweNormal;
    vGridUv = cUv;
    gl_Position = uViewProjection * vec4(world, 1.0);
}
