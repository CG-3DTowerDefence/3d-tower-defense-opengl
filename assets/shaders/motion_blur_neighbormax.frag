#version 450 core

layout(binding = 0) uniform sampler2D uTileMax;
uniform ivec2 uTileExtent;

out vec2 OutNeighborMax;

void main() {
    ivec2 tile = ivec2(gl_FragCoord.xy);
    vec2 maxVel = vec2(0.0);
    float maxLenSq = 0.0;

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            ivec2 c = clamp(tile + ivec2(dx, dy), ivec2(0), uTileExtent - ivec2(1));
            vec2 v = texelFetch(uTileMax, c, 0).rg;
            float lenSq = dot(v, v);
            if (lenSq > maxLenSq) {
                maxLenSq = lenSq;
                maxVel = v;
            }
        }
    }
    OutNeighborMax = maxVel;
}
