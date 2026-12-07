#version 450 core

layout(binding = 0) uniform sampler2D uColor;
layout(binding = 1) uniform sampler2D uVelocity;
layout(binding = 2) uniform sampler2D uNeighborMax;
layout(binding = 3) uniform sampler2D uDepth;

uniform ivec2 uFullExtent;
uniform ivec2 uTileExtent;
uniform int uTileSize;
uniform float uShutterStrength;
uniform float uMaxBlurPx;
uniform int uSampleCount;
uniform vec2 uProjZ;
uniform mat4 uInvCurrViewProj;
uniform mat4 uPrevViewProj;
uniform int uViewTileVelocity;

out vec4 FragColor;

float LinearDepth(float d) {
    return uProjZ.y / (d * 2.0 - 1.0 + uProjZ.x);
}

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

vec2 ClampVelocityPx(vec2 velUv, vec2 extent, float maxPx) {
    vec2 velPx = velUv * extent;
    float len = length(velPx);
    if (len > maxPx && len > 1e-5) {
        velPx *= (maxPx / len);
    }
    return velPx;
}

float SoftDepthCompare(float za, float zb) {
    const float kSoftZExtent = 0.25;
    return clamp(1.0 - (za - zb) / kSoftZExtent, 0.0, 1.0);
}

float Cone(float distPx, float velLenPx) {
    return clamp(1.0 - distPx / max(velLenPx, 0.5), 0.0, 1.0);
}

float Cylinder(float distPx, float velLenPx) {
    return 1.0 - smoothstep(0.95 * velLenPx, 1.05 * velLenPx, distPx);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 extent = vec2(uFullExtent);
    vec2 uv = (vec2(pixel) + 0.5) / extent;
    ivec2 tile = clamp(pixel / uTileSize, ivec2(0), uTileExtent - ivec2(1));
    vec2 tileVelUv = texelFetch(uNeighborMax, tile, 0).rg;

    if (uViewTileVelocity != 0) {
        vec2 vis = abs(tileVelUv) * 45.0;
        float mag = clamp(length(tileVelUv) * 35.0, 0.0, 1.0);
        // Draw subtle tile grid lines for clear tile-max inspection.
        ivec2 local = pixel % uTileSize;
        float border = (local.x == 0 || local.y == 0) ? 0.14 : 0.0;
        vec3 col = vec3(vis.x, vis.y, mag * 0.55) + vec3(border);
        FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
        return;
    }

    vec3 centerColor = texelFetch(uColor, pixel, 0).rgb;
    vec2 vNPx = ClampVelocityPx(tileVelUv * uShutterStrength, extent, uMaxBlurPx);
    float lenVN = length(vNPx);
    if (lenVN < 0.5) {
        FragColor = vec4(centerColor, 1.0);
        return;
    }

    float centerRawDepth = texelFetch(uDepth, pixel, 0).r;
    float zX = LinearDepth(centerRawDepth);
    vec2 vXUv = texelFetch(uVelocity, pixel, 0).rg;
    if (centerRawDepth >= 0.99999) {
        vXUv = ComputeSkyVelocity(uv);
    }
    vec2 vXPx = ClampVelocityPx(vXUv * uShutterStrength, extent, uMaxBlurPx);
    float lenVX = length(vXPx);

    // Interleaved Gradient Noise (IGN) jitter to break banding into clean filmic grain.
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;

    float weight = 1.0 / max(lenVX, 0.5);
    vec3 sum = centerColor * weight;

    int taps = clamp(uSampleCount, 3, 15);
    vec2 halfTexel = 0.5 / extent;
    vec2 vNUv = vNPx / extent;

    for (int i = 0; i < taps; ++i) {
        float t = mix(-1.0, 1.0, (float(i) + 0.5 + ign * 0.45) / float(taps));
        vec2 sampleUv = clamp(uv + vNUv * (t * 0.5), halfTexel, vec2(1.0) - halfTexel);
        ivec2 samplePx = clamp(ivec2(sampleUv * extent), ivec2(0), uFullExtent - ivec2(1));

        float sampleRawDepth = texelFetch(uDepth, samplePx, 0).r;
        float zY = LinearDepth(sampleRawDepth);
        vec2 vYUv = texelFetch(uVelocity, samplePx, 0).rg;
        if (sampleRawDepth >= 0.99999) {
            vYUv = ComputeSkyVelocity(sampleUv);
        }
        vec2 vYPx = ClampVelocityPx(vYUv * uShutterStrength, extent, uMaxBlurPx);
        float lenVY = length(vYPx);

        float distPx = length((sampleUv - uv) * extent);

        // McGuire (2012) foreground / background soft depth comparison + cone/cylinder weights.
        float f = SoftDepthCompare(zY, zX); // Y is in front of X
        float b = SoftDepthCompare(zX, zY); // X is in front of Y (Y is background)

        float alphaY = f * Cone(distPx, lenVY) +
                       b * Cone(distPx, lenVX) +
                       Cylinder(distPx, lenVY) * Cylinder(distPx, lenVX) * 2.0;

        vec3 colorY = textureLod(uColor, sampleUv, 0.0).rgb;
        sum += colorY * alphaY;
        weight += alphaY;
    }

    FragColor = vec4(sum / max(weight, 1e-4), 1.0);
}
