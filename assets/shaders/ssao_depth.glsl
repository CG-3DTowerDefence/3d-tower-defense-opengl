const float SsaoFarDepth = 0.99999;

ivec2 GuidePixel(ivec2 halfPixel, ivec2 halfExtent, ivec2 fullExtent) {
    return ivec2((vec2(halfPixel) + 0.5) * vec2(fullExtent) / vec2(halfExtent));
}

float SsaoViewZ(float depth, vec2 projectionZ) {
    return -projectionZ.y / (depth * 2.0 - 1.0 + projectionZ.x);
}
