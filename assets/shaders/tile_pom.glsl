uniform bool uPomEnabled;
uniform bool uPomSelfShadow;
uniform float uPomDepth;
uniform int uPomMinLayers;
uniform int uPomMaxLayers;

float OriginiumVeins(vec2 uv) {
    return smoothstep(0.64, 0.94, sin(uv.x * 39.0 + sin(uv.y * 21.0) * 1.7) *
                                     cos(uv.y * 33.0 - uv.x * 12.0));
}

float ResonanceGroove(vec2 cellUv) {
    vec2 p = abs(cellUv - 0.5);
    float ring = abs(p.x + p.y - 0.34);
    return 1.0 - smoothstep(0.012, 0.034, ring);
}

float TileHeight(vec2 uv, vec4 effects) {
    vec2 cellUv = fract(uv);
    vec2 margins = min(cellUv, 1.0 - cellUv);
    float seam = smoothstep(0.007, 0.046, min(margins.x, margins.y));
    float stone = 0.91 + 0.055 * sin(uv.x * 18.0 + uv.y * 11.0) * sin(uv.y * 22.0 - uv.x * 15.0);
    float grooves = 0.0;
    if (effects.w > 0.0) {
        grooves += 0.57 * OriginiumVeins(uv) * effects.w;
    }
    if (effects.x > 0.0) {
        grooves += 0.63 * ResonanceGroove(cellUv) * effects.x;
    }
    return mix(0.16, max(0.12, stone - grooves), seam);
}

vec3 TraceTilePom(vec2 uv, vec3 viewTs, float relief, vec4 effects) {
    int layers = int(round(mix(float(uPomMaxLayers), float(uPomMinLayers), clamp(viewTs.z, 0.0, 1.0))));
    float stepDepth = 1.0 / float(layers);
    vec2 stepUv = -viewTs.xy * (relief * stepDepth / max(viewTs.z, 0.28));
    vec2 current = uv;
    float depth = 0.0;
    float gap = depth - (1.0 - TileHeight(current, effects));
    float previousGap = gap;
    for (int i = 0; i < layers && gap < 0.0; ++i) {
        previousGap = gap;
        current += stepUv;
        depth += stepDepth;
        gap = depth - (1.0 - TileHeight(current, effects));
    }
    // Interpolate the first depth sign change to avoid visible layer steps.
    float back = clamp(gap / max(gap - previousGap, 0.0001), 0.0, 1.0);
    return vec3(current - stepUv * back, depth - stepDepth * back);
}

float TileSunVisibility(vec3 hit, vec3 lightTs, float relief, vec4 effects) {
    if (!uPomSelfShadow || lightTs.z <= 0.0) {
        return 1.0;
    }
    vec2 lightSlope = lightTs.xy * (relief / max(lightTs.z, 0.20));
    float blocker = 0.0;
    for (int i = 1; i <= 5; ++i) {
        float rise = hit.z * float(i) / 6.0;
        float fieldDepth = 1.0 - TileHeight(hit.xy + lightSlope * rise, effects);
        float occlusion = smoothstep(0.025, 0.16, hit.z - rise - fieldDepth);
        blocker = max(blocker, occlusion * (1.0 - 0.08 * float(i)));
    }
    return 1.0 - 0.88 * blocker;
}

vec3 TileReliefNormal(vec2 uv, float relief, vec4 effects) {
    const float eps = 0.009;
    float left = TileHeight(uv - vec2(eps, 0.0), effects);
    float right = TileHeight(uv + vec2(eps, 0.0), effects);
    float down = TileHeight(uv - vec2(0.0, eps), effects);
    float up = TileHeight(uv + vec2(0.0, eps), effects);
    return vec3(clamp(vec2(left - right, down - up) * (relief / (2.0 * eps)), -1.2, 1.2), 0.0);
}
