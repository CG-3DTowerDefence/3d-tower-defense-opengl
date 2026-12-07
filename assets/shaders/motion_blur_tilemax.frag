#version 450 core

layout(binding = 0) uniform sampler2D uVelocity;
layout(binding = 1) uniform sampler2D uDepth;

uniform ivec2 uFullExtent;
uniform int uTileSize;
uniform mat4 uInvCurrViewProj;
uniform mat4 uPrevViewProj;

out vec2 OutTileMax;

vec2 ComputeSkyVelocity(vec2 uv) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    vec4 worldPos = uInvCurrViewProj * ndc;
    worldPos /= max(abs(worldPos.w), 1e-6) * (worldPos.w < 0.0 ? -1.0 : 1.0);
    vec4 prevClip = uPrevViewProj * worldPos;
    if (abs(prevClip.w) > 1e-5) {
        vec2 prevUv = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
        return uv - prevUv;
    }
    return vec2(0.0);
}

void main() {
    ivec2 tileCoord = ivec2(gl_FragCoord.xy);
    ivec2 basePixel = tileCoord * uTileSize;
    vec2 maxVel = vec2(0.0);
    float maxLenSq = 0.0;

    // Sample every 2nd pixel inside the 16x16 tile (64 taps) for fast, accurate tile-max velocity.
    for (int y = 0; y < uTileSize; y += 2) {
        int py = min(basePixel.y + y, uFullExtent.y - 1);
        for (int x = 0; x < uTileSize; x += 2) {
            int px = min(basePixel.x + x, uFullExtent.x - 1);
            ivec2 p = ivec2(px, py);
            vec2 v = texelFetch(uVelocity, p, 0).rg;
            float d = texelFetch(uDepth, p, 0).r;
            if (d >= 0.99999) {
                vec2 uv = (vec2(p) + 0.5) / vec2(uFullExtent);
                v = ComputeSkyVelocity(uv);
            }
            float lenSq = dot(v, v);
            if (lenSq > maxLenSq) {
                maxLenSq = lenSq;
                maxVel = v;
            }
        }
    }
    OutTileMax = maxVel;
}
