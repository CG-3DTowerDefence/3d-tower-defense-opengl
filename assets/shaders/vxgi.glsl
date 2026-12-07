layout(binding = 0) uniform sampler3D uVxgiRadiance;
uniform vec3 uVolumeMin;
const vec3 VxgiExtent = vec3(16.0, 4.0, 8.0);
const float VoxelSize = 0.125;

vec4 TraceVxgiCone(vec3 origin, vec3 direction, float aperture, float distanceMax) {
    vec4 sum = vec4(0);
    float distance = VoxelSize;
    for (int i = 0; i < 24 && distance <= distanceMax && sum.a < 0.95; ++i) {
        float diameter = max(VoxelSize, 2.0 * distance * aperture);
        vec3 uv = (origin + distance * direction - uVolumeMin) / VxgiExtent;
        if (any(lessThan(uv, vec3(0))) || any(greaterThanEqual(uv, vec3(1)))) break;
        vec4 voxel = textureLod(uVxgiRadiance, uv, clamp(log2(diameter / VoxelSize), 0.0, 5.0));
        sum += (1.0 - sum.a) * voxel;
        distance += max(VoxelSize, diameter * 0.65);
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
