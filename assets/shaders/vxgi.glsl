layout(binding = 0) uniform sampler3D uVxgiRadiance;
layout(binding = 1) uniform sampler3D uVxgiPositiveX;
layout(binding = 2) uniform sampler3D uVxgiNegativeX;
layout(binding = 3) uniform sampler3D uVxgiPositiveY;
layout(binding = 4) uniform sampler3D uVxgiNegativeY;
layout(binding = 5) uniform sampler3D uVxgiPositiveZ;
layout(binding = 6) uniform sampler3D uVxgiNegativeZ;
uniform bool uVxgiDirectional;
uniform vec3 uVolumeMin;
uniform vec3 uVolumeExtent;

vec3 VxgiVoxelStep() {
    return uVolumeExtent / vec3(textureSize(uVxgiRadiance, 0));
}

float VxgiVoxelSize() {
    vec3 s = VxgiVoxelStep();
    return max(s.x, max(s.y, s.z));
}

vec4 SampleVxgi(vec3 uvw, vec3 coneDir, float lod) {
    if (!uVxgiDirectional) return textureLod(uVxgiRadiance, uvw, lod);
    if (lod <= 0.0) return textureLod(uVxgiRadiance, uvw, 0.0);

    float level = max(0.0, lod - 1.0);
    // A cone traveling in the positive direction first sees the negative face.
    vec4 x = coneDir.x > 0.0 ? textureLod(uVxgiNegativeX, uvw, level) : textureLod(uVxgiPositiveX, uvw, level);
    vec4 y = coneDir.y > 0.0 ? textureLod(uVxgiNegativeY, uvw, level) : textureLod(uVxgiPositiveY, uvw, level);
    vec4 z = coneDir.z > 0.0 ? textureLod(uVxgiNegativeZ, uvw, level) : textureLod(uVxgiPositiveZ, uvw, level);
    vec3 weight = coneDir * coneDir;
    vec4 directional = x * weight.x + y * weight.y + z * weight.z;
    return lod < 1.0 ? mix(textureLod(uVxgiRadiance, uvw, 0.0), directional, lod) : directional;
}

// Coarse trilinear support can extend across a thin wall before the ray's center
// reaches it. Traverse just the nearby base voxels to keep that footprint from
// collecting radiance from behind an opaque surface.
float VxgiNearBlocker(vec3 origin, vec3 direction, float limit, out vec4 surface) {
    vec3 voxelStep = VxgiVoxelStep();
    vec3 p = (origin - uVolumeMin) / voxelStep;
    ivec3 cell = ivec3(floor(p));
    ivec3 stepCell = ivec3(sign(direction));
    ivec3 extent = textureSize(uVxgiRadiance, 0);
    vec3 crossing = max(vec3(stepCell), vec3(0.0)) - fract(p);
    vec3 invDirection = 1.0 / max(abs(direction), vec3(1e-6));
    vec3 next = abs(crossing) * invDirection * voxelStep;
    next = mix(next, vec3(1e5), lessThan(abs(direction), vec3(1e-6)));
    vec3 interval = invDirection * voxelStep;
    float entry = 0.0;
    for (int i = 0; i < 17 && entry < limit; ++i) {
        if (any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, extent))) break;
        vec4 voxel = texelFetch(uVxgiRadiance, cell, 0);
        if (voxel.a >= 0.99) {
            surface = voxel;
            return entry;
        }
        entry = min(next.x, min(next.y, next.z));
        bvec3 crossed = lessThanEqual(next, vec3(entry + 1e-6));
        cell += ivec3(crossed) * stepCell;
        next += mix(vec3(0), interval, crossed);
    }
    surface = vec4(0);
    return 1e5;
}

vec4 TraceVxgiCone(vec3 origin, vec3 direction, float aperture, float distanceMax) {
    vec4 sum = vec4(0);
    float voxelSize = VxgiVoxelSize();
    float distance = voxelSize;
    vec4 nearSurface = vec4(0.0);
    float nearBlocker = 1e5;
    if (uVxgiDirectional && aperture > 0.28)
        nearBlocker = VxgiNearBlocker(origin, direction, min(distanceMax, 1.0), nearSurface);
    for (int i = 0; i < 24 && distance <= distanceMax && sum.a < 0.95; ++i) {
        float diameter = max(voxelSize, 2.0 * distance * aperture);
        if (distance >= nearBlocker) {
            sum += (1.0 - sum.a) * nearSurface;
            return sum;
        }
        vec3 uv = (origin + distance * direction - uVolumeMin) / uVolumeExtent;
        if (any(lessThan(uv, vec3(0))) || any(greaterThanEqual(uv, vec3(1)))) break;
        vec4 voxel = SampleVxgi(uv, direction, clamp(log2(diameter / voxelSize), 0.0, 5.0));
        // Attenuate the crossing footprint before the next step resolves the base voxel.
        float visibility = smoothstep(0.0, diameter * 0.5, nearBlocker - distance);
        sum += (1.0 - sum.a) * voxel * visibility;
        distance += max(voxelSize, diameter * 0.65);
    }
    return sum;
}

vec3 VxgiDiffuse(vec3 origin, vec3 n, float distanceMax) {
    vec3 t = normalize(cross(abs(n.y) > 0.98 ? vec3(1, 0, 0) : vec3(0, 1, 0), n));
    vec3 b = cross(n, t);
    vec3 color = TraceVxgiCone(origin, n, 0.57735, distanceMax).rgb * (2.0 / 7.0);
    const vec2 ring[5] = vec2[5](vec2(1, 0), vec2(0.309017, 0.951057), vec2(-0.809017, 0.587785),
                                  vec2(-0.809017, -0.587785), vec2(0.309017, -0.951057));
    for (int i = 0; i < 5; ++i) {
        vec3 dir = n * 0.5 + (ring[i].x * t + ring[i].y * b) * 0.8660254;
        color += TraceVxgiCone(origin, dir, 0.57735, distanceMax).rgb / 7.0;
    }
    return color;
}
