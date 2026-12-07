uniform vec3 uLightDirection;
uniform bool uShadows;
uniform bool uUseCascades;
uniform bool uVisualizeCascades;
uniform mat4 uView;
uniform mat4 uShadowMatrices[4];
uniform vec4 uShadowMetrics[4]; // Orthographic width, height and depth span, in world units.
uniform vec4 uCascadeSplits;
uniform float uShadowNear;
uniform float uCascadeBlend;
uniform float uShadowResolution;
uniform vec4 uShadowFilter; // Constant bias, slope bias, PCF radius, tan(light angular radius).
uniform float uMaxFilterRadius;
uniform int uFilterMode; // Hard, PCF 3x3, PCF 5x5, PCSS.
uniform int uPcssMaxCascade; // Highest cascade layer allowed to run PCSS when tiered filtering is active.
layout(binding = 2) uniform sampler2D uShadowDepth;
layout(binding = 3) uniform sampler2DArray uCascadeDepth;

const vec2 poisson[16] = vec2[16](
    vec2(0.0000, 0.0000),
    vec2(0.6779, 0.0047),
    vec2(-0.6517, 0.0340),
    vec2(0.2489, 0.5636),
    vec2(0.1532, -0.6451),
    vec2(-0.3046, 0.5416),
    vec2(-0.3767, -0.5179),
    vec2(0.3971, -0.3105),
    vec2(0.6985, 0.4201),
    vec2(0.7514, -0.4335),
    vec2(-0.1501, -0.8411),
    vec2(-0.6805, -0.3379),
    vec2(-0.6587, 0.4406),
    vec2(-0.1275, 0.8373),
    vec2(0.3919, 0.2324),
    vec2(-0.3216, -0.1430)
);

struct ShadowReceiver {
    vec3 coord;
    vec2 gradient;
    vec3 extent;
    int layer;
    float bias;
};

float CasterDepth(vec2 uv, int layer) {
    if (uUseCascades) {
        return textureLod(uCascadeDepth, vec3(uv, layer), 0.0).r;
    }
    return textureLod(uShadowDepth, uv, 0.0).r;
}

float PlaneDepthOffset(ShadowReceiver receiver, vec2 uv) {
    // GL_NEAREST samples the selected texel center.
    vec2 center = (floor(uv * uShadowResolution) + 0.5) / uShadowResolution;
    return dot(receiver.gradient, center - receiver.coord.xy);
}

float ShadowTap(ShadowReceiver receiver, vec2 uv) {
    float depth = receiver.coord.z + PlaneDepthOffset(receiver, uv) - receiver.bias;
    return step(min(depth, 1.0), CasterDepth(uv, receiver.layer));
}

float GridPcf(ShadowReceiver receiver, vec2 radiusUv, int radiusTaps) {
    vec2 spacing = radiusUv / float(radiusTaps);
    float lit = 0.0;
    for (int y = -radiusTaps; y <= radiusTaps; ++y) {
        for (int x = -radiusTaps; x <= radiusTaps; ++x) {
            lit += ShadowTap(receiver, receiver.coord.xy + vec2(x, y) * spacing);
        }
    }
    float width = float(2 * radiusTaps + 1);
    return lit / (width * width);
}

float Pcss(ShadowReceiver receiver) {
    // Interleaved Gradient Noise (Jorge Jimenez, SIGGRAPH 2014).
    // No frame index here, so a stationary pixel does not flicker.
#ifdef TD_VOXEL_INJECTION
    float noise = 0.0;
#else
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
#endif
    float angle = 6.28318530718 * noise;
    mat2 rotation = mat2(cos(angle), sin(angle), -sin(angle), cos(angle));

    float worldTexel = max(receiver.extent.x, receiver.extent.y) / uShadowResolution;
    float lightSize = uShadowFilter.w;
    float distanceFromNear = receiver.coord.z * receiver.extent.z;
    float searchRadius = clamp(distanceFromNear * lightSize, worldTexel, max(worldTexel, uMaxFilterRadius));
    vec2 searchUv = searchRadius / receiver.extent.xy;
    float blockerDepth = 0.0;
    int blockers = 0;
    for (int i = 0; i < poisson.length(); ++i) {
        vec2 uv = receiver.coord.xy + (rotation * poisson[i]) * searchUv;
        float sampleDepth = CasterDepth(uv, receiver.layer);
        // Compare on the plane at this tap, then express the blocker depth
        // relative to the receiver at the center before taking the average.
        float relativeDepth = sampleDepth - PlaneDepthOffset(receiver, uv);
        if (sampleDepth < 1.0 && relativeDepth < receiver.coord.z - receiver.bias) {
            blockerDepth += relativeDepth;
            ++blockers;
        }
    }
    if (blockers == 0) {
        return 1.0;
    }

    float meanBlocker = blockerDepth / float(blockers);
    float separation = (receiver.coord.z - meanBlocker) * receiver.extent.z;
    // An orthographic directional light has angular size. Multiply the
    // world-space separation by tan(angular radius), with no perspective division.
    float penumbra = clamp(separation * lightSize, 0.0, uMaxFilterRadius);
    vec2 filterUv = penumbra / receiver.extent.xy;
    float lit = 0.0;
    for (int i = 0; i < poisson.length(); ++i) {
        lit += ShadowTap(receiver, receiver.coord.xy + (rotation * poisson[i]) * filterUv);
    }
    return lit / float(poisson.length());
}

float LayerVisibility(int layer, vec3 world, vec3 dxWorld, vec3 dyWorld, float worldBias) {
    mat4 matrix = uShadowMatrices[layer];
    vec3 coord = (matrix * vec4(world, 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(coord, vec3(0.0))) || any(greaterThan(coord, vec3(1.0)))) {
        return 1.0;
    }
    // Derivatives were taken before selecting a cascade, so adjacent pixels
    // choosing different layers still compare the correct receiver plane.
    vec3 extent = uShadowMetrics[layer].xyz;
    vec3 plane = cross((matrix * vec4(dxWorld, 0.0)).xyz, (matrix * vec4(dyWorld, 0.0)).xyz);
    vec2 gradient = vec2(0.0);
    if (abs(plane.z) > length(plane) * 0.0001) {
        vec2 units = uUseCascades ? vec2(extent.z) / extent.xy : vec2(1.0);
        gradient = clamp((-plane.xy / plane.z) * units, vec2(-12.0), vec2(12.0)) / units;
    }
    ShadowReceiver receiver = ShadowReceiver(coord, gradient, extent, layer, worldBias / extent.z);
    if (uFilterMode == 0) {
        return ShadowTap(receiver, coord.xy);
    }
    if (uFilterMode == 3) {
        if (!uUseCascades || layer <= uPcssMaxCascade) {
            return Pcss(receiver);
        }
        // Far cascades fall back to PCF 3x3 while keeping Cascade Blend smooth across boundaries.
        float worldTexel = max(extent.x, extent.y) / uShadowResolution;
        vec2 radiusUv = vec2(max(uShadowFilter.z, worldTexel * 1.25)) / extent.xy;
        return GridPcf(receiver, radiusUv, 1);
    }
    // Single keeps the 2A texel control. Cascades share one world-space radius.
    vec2 radiusUv = uUseCascades ? uShadowFilter.z / extent.xy
                                 : vec2(uShadowFilter.z / uShadowResolution);
    return GridPcf(receiver, radiusUv, uFilterMode);
}

int CascadeForDepth(float depth) {
    return int(depth > uCascadeSplits.x) + int(depth > uCascadeSplits.y) +
           int(depth > uCascadeSplits.z) + int(depth > uCascadeSplits.w);
}

float BlendWeight(int layer, float depth) {
    float start = layer == 0 ? uShadowNear : uCascadeSplits[layer - 1];
    float end = uCascadeSplits[layer];
    float band = (end - start) * uCascadeBlend;
    return band > 0.0 ? clamp((depth - (end - band)) / band, 0.0, 1.0) : 0.0;
}

float DirectVisibility(vec3 world, vec3 dxWorld, vec3 dyWorld, float facingLight, int layer, float viewDepth) {
    if (!uShadows) {
        return 1.0;
    }
    if (layer >= 4) {
        return 1.0;
    }
    float worldBias = uShadowFilter.x + uShadowFilter.y * (1.0 - facingLight);
    float visibility = LayerVisibility(layer, world, dxWorld, dyWorld, worldBias);
    if (uUseCascades) {
        float weight = BlendWeight(layer, viewDepth);
        if (weight > 0.0) {
            float next = layer < 3 ? LayerVisibility(layer + 1, world, dxWorld, dyWorld, worldBias) : 1.0;
            visibility = mix(visibility, next, weight);
        }
    }
    return visibility;
}

vec3 CascadeTint(int layer, float depth, vec3 color) {
    const vec3 colors[4] = vec3[4](vec3(1.0, 0.05, 0.05), vec3(0.05, 1.0, 0.05),
                                 vec3(0.05, 0.22, 1.0), vec3(1.0, 0.87, 0.05));
    if (layer >= 4) {
        return color;
    }
    float weight = BlendWeight(layer, depth);
    vec3 current = mix(color, colors[layer], 0.42);
    vec3 next = layer < 3 ? mix(color, colors[layer + 1], 0.42) : color;
    return mix(current, next, weight);
}

