// Terrain channels: bed, local obstruction, drain, domain (ordinary/spring/wall/drain).
const float WaterSpring = 1.0;
const float WaterWall = 2.0;
// An enabled source is a full tile reservoir with a thin retained layer.
const float SpringSill = 0.04;
const float WaterMinDepth = 0.005;

bool WaterBed(vec4 terrain) {
    return terrain.g < 0.5 && terrain.a < WaterWall;
}

bool WetSurface(vec4 terrain, float depth) {
    return WaterBed(terrain) && depth >= WaterMinDepth && !isinf(depth);
}

bool SameWaterBed(vec4 a, vec4 b) {
    return WaterBed(a) && WaterBed(b) && a.r == b.r;
}

// Diagonal texels belong to the same pool only if a wet cardinal path connects them.
bool WetBridge(sampler2D terrain, sampler2D state, vec4 bed, ivec2 a, ivec2 b) {
    if (a.x == b.x || a.y == b.y) return true;
    ivec2 p = ivec2(a.x, b.y);
    ivec2 q = ivec2(b.x, a.y);
    return (SameWaterBed(bed, texelFetch(terrain, p, 0)) && texelFetch(state, p, 0).r >= WaterMinDepth) ||
           (SameWaterBed(bed, texelFetch(terrain, q, 0)) && texelFetch(state, q, 0).r >= WaterMinDepth);
}
