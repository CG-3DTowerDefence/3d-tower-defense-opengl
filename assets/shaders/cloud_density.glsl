uniform vec4 uCloudLayer; // base km, thickness km, coverage, extinction scale
uniform vec3 uCloudDrift; // horizontal drift in km, packed as x/z
layout(binding = 0) uniform sampler3D uCloudShape;
layout(binding = 1) uniform sampler3D uCloudDetail;

const float kCloudPeriodKm = 16.0;

float CloudShape(vec3 world, float height) {
    vec3 local = vec3(world.x - uCloudDrift.x, height * 1.7, world.z - uCloudDrift.y);
    vec4 shape = textureLod(uCloudShape, local / kCloudPeriodKm, 0.0);
    float cellular = dot(shape.gba, vec3(0.625, 0.25, 0.125));
    float body = shape.r - 0.18 * (1.0 - cellular) + 0.15 * (shape.b - 0.45);
    float threshold = mix(0.74, 0.23, uCloudLayer.z);
    return smoothstep(threshold, threshold + 0.18, body);
}

float CloudDensity(vec3 world, float height) {
    float h = height / uCloudLayer.y;
    if (h <= 0.0 || h >= 1.0) return 0.0;
    float envelope = smoothstep(0.0, 0.20, h) * (1.0 - smoothstep(0.50, 1.0, h));
    float shape = CloudShape(world, height);
    if (shape <= 0.001) return 0.0;
    vec3 q = vec3(world.x - uCloudDrift.x, height, world.z - uCloudDrift.y);
    vec3 small = textureLod(uCloudDetail, q / 2.8, 0.0).rgb;
    float erosion = 1.0 - dot(small, vec3(0.625, 0.25, 0.125));
    return max(0.0, shape - 0.46 * erosion * (1.0 - shape)) * envelope * uCloudLayer.w;
}
