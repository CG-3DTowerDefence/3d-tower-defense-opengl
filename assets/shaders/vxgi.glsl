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

vec4 SampleVxgi(vec3 uvw, vec3 voxelDir, float lod) {
    if (!uVxgiDirectional) return textureLod(uVxgiRadiance, uvw, lod);

    float level = max(0.0, lod - 1.0);
    // A cone traveling in the positive direction first sees the negative face.
    vec4 x = voxelDir.x > 0.0 ? textureLod(uVxgiNegativeX, uvw, level) : textureLod(uVxgiPositiveX, uvw, level);
    vec4 y = voxelDir.y > 0.0 ? textureLod(uVxgiNegativeY, uvw, level) : textureLod(uVxgiPositiveY, uvw, level);
    vec4 z = voxelDir.z > 0.0 ? textureLod(uVxgiNegativeZ, uvw, level) : textureLod(uVxgiPositiveZ, uvw, level);
    vec3 weight = voxelDir * voxelDir;
    vec4 directional = x * weight.x + y * weight.y + z * weight.z;
    return lod >= 1.0 ? directional : mix(textureLod(uVxgiRadiance, uvw, 0.0), directional, clamp(lod, 0.0, 1.0));
}

// Traverse nearby base voxels for conservative visibility only. Sample the
// hit face with tangent-plane filtering, keeping the normal coordinate in
// the front layer so filtering cannot mix radiance from behind a thin wall.
float VxgiNearBlocker(vec3 origin, vec3 direction, vec3 voxelStep, float limit, out vec3 faceUv, out int hitAxis) {
    vec3 extent = vec3(textureSize(uVxgiRadiance, 0));
    vec3 p = (origin - uVolumeMin) / voxelStep;
    ivec3 cell = ivec3(floor(p));
    ivec3 stepCell = ivec3(sign(direction));
    vec3 velocity = abs(direction / voxelStep);
    vec3 crossing = max(vec3(stepCell), vec3(0.0)) - fract(p);
    vec3 interval = 1.0 / max(velocity, vec3(1e-6));
    vec3 next = abs(crossing) * interval;
    next = mix(next, vec3(1e5), lessThan(velocity, vec3(1e-6)));
    int faceAxis = velocity.x >= max(velocity.y, velocity.z) ? 0 : (velocity.y >= velocity.z ? 1 : 2);
    float entry = 0.0;
    faceUv = vec3(0.0);
    hitAxis = 1;
    for (int i = 0; i < 32 && entry < limit; ++i) {
        if (any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, ivec3(extent)))) break;
        vec3 center = (vec3(cell) + 0.5) / extent;
        if (textureLod(uVxgiRadiance, center, 0.0).a >= 0.99) {
            faceUv = (origin + entry * direction - uVolumeMin) / uVolumeExtent;
            faceUv[faceAxis] = center[faceAxis];
            hitAxis = faceAxis;
            return entry;
        }
        faceAxis = next.x <= min(next.y, next.z) ? 0 : (next.y <= next.z ? 1 : 2);
        entry = next[faceAxis];
        bvec3 crossed = lessThanEqual(next, vec3(entry + 1e-6));
        cell += ivec3(crossed) * stepCell;
        next += mix(vec3(0), interval, crossed);
    }
    return 1e5;
}

vec4 TraceVxgiCone(vec3 origin, vec3 direction, vec3 voxelStep, float aperture, float distanceMax, float noise, bool diffuse) {
    vec4 sum = vec4(0);
    vec3 rayInVoxels = direction / voxelStep;
    float initialStep = 1.0 / length(rayInVoxels);
    vec3 voxelDir = rayInVoxels * initialStep;
    vec3 projectedAxes = sqrt(max(vec3(0.0), 1.0 - direction * direction)) / voxelStep;
    float footprintScale = max(projectedAxes.x, max(projectedAxes.y, projectedAxes.z));
    float maxVoxelAxis = max(voxelStep.x, max(voxelStep.y, voxelStep.z));
    // SSAO handles immediate contact. Start diffuse radiance with a filtered footprint.
    float distance = diffuse ? 1.8 * maxVoxelAxis + 0.45 * initialStep * noise
                             : initialStep * (0.45 + 0.70 * noise);
    vec3 faceUv;
    int hitAxis;
    float nearBlocker = 1e5;
    if (uVxgiDirectional)
        nearBlocker = VxgiNearBlocker(origin, direction, voxelStep, min(distanceMax, 1.0), faceUv, hitAxis);
    for (int i = 0; i < 24 && distance <= distanceMax && sum.a < 0.95; ++i) {
        float diameter = 2.0 * distance * aperture;
        if (distance >= nearBlocker) {
            // A lateral terrain wall still blocks the ray before its first
            // radiance sample. Read only its front layer to avoid back-side bleed.
            if (!diffuse || hitAxis != 1) {
                sum += (1.0 - sum.a) * textureLod(uVxgiRadiance, faceUv, 0.0);
            }
            return sum;
        }
        vec3 uv = (origin + distance * direction - uVolumeMin) / uVolumeExtent;
        if (any(lessThan(uv, vec3(0))) || any(greaterThanEqual(uv, vec3(1)))) break;
        float lod = log2(max(1.0, diameter * footprintScale));
        vec4 voxel = SampleVxgi(uv, voxelDir, clamp(lod, diffuse ? 1.0 : 0.0, 5.0));
        // Visibility is measured from the fixed ray origin, independent of jitter.
        float visibility = smoothstep(0.0, max(initialStep, diameter) * 0.5, nearBlocker - distance);
        sum += (1.0 - sum.a) * voxel * visibility;
        distance += max(initialStep, diameter * 0.65);
    }
    return sum;
}

vec3 VxgiDiffuse(vec3 origin, vec3 n, vec3 voxelStep, float distanceMax, float noise) {
    vec3 t = normalize(cross(abs(n.y) > 0.98 ? vec3(1, 0, 0) : vec3(0, 1, 0), n));
    vec3 b = cross(n, t);
    vec3 color = TraceVxgiCone(origin, n, voxelStep, 0.57735, distanceMax, noise, true).rgb * (2.0 / 7.0);
    const vec2 ring[5] = vec2[5](vec2(1, 0), vec2(0.309017, 0.951057), vec2(-0.809017, 0.587785),
                                  vec2(-0.809017, -0.587785), vec2(0.309017, -0.951057));
    for (int i = 0; i < 5; ++i) {
        vec3 dir = n * 0.5 + (ring[i].x * t + ring[i].y * b) * 0.8660254;
        float coneNoise = fract(noise + float(i + 1) * 0.618034);
        color += TraceVxgiCone(origin, dir, voxelStep, 0.57735, distanceMax, coneNoise, true).rgb / 7.0;
    }
    return color;
}
