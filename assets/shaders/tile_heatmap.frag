#version 450 core

#include "tile_light_layout.glsl"

layout(std430, binding = 1) readonly buffer VisibleTileLights {
    TileLightList tileLists[];
};
uniform int uTileColumns;
uniform float uOpacity;
uniform vec2 uPixelScale;
out vec4 FragColor;

vec3 HeatColor(uint count) {
    if (count >= MaxLightsPerTile) {
        return vec3(1.0, 0.06, 0.85);
    }
    const vec3 palette[5] = vec3[5](vec3(0.04, 0.10, 0.29), vec3(0.03, 0.72, 0.96),
                                    vec3(0.14, 0.86, 0.35), vec3(1.0, 0.78, 0.05), vec3(1.0, 0.15, 0.07));
    // The square-root scale leaves useful color variation for lightly occupied tiles.
    float value = 4.0 * sqrt(clamp(float(count) / 64.0, 0.0, 1.0));
    int band = min(int(value), 3);
    return mix(palette[band], palette[band + 1], value - float(band));
}

void main() {
    uvec2 pixel = uvec2(gl_FragCoord.xy * uPixelScale);
    uvec2 cell = pixel / uint(TileSize);
    uint count = tileLists[TileIndex(cell, uint(uTileColumns))].count;
    uvec2 within = pixel % uint(TileSize);
    bool edge = within.x == 0u || within.y == 0u;
    vec3 color = HeatColor(count) * (edge ? 0.54 : 1.0);
    FragColor = vec4(color, uOpacity);
}
