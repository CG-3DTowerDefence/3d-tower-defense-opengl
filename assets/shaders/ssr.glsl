layout(binding = 10) uniform sampler2D uSceneColor;
layout(binding = 11) uniform sampler2D uHiZPyramid;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform mat4 uSsrProjection;
uniform vec2 uSsrProjZ; // projection[2][2], projection[3][2]
uniform int uSsrMaxSteps;
uniform float uSsrMaxDistance;
uniform float uSsrThickness;
uniform int uSsrHiZMaxMip = 0;

uniform int uSsrSmoothConfidence;
uniform float uSsrConfidenceSoftness;

float SsrSmoother(float t) {
    t = clamp(t, 0.0, 1.0);
    return t * t * t * (t * (6.0 * t - 15.0) + 10.0);
}

float SsrThicknessFade(float difference, float thickness) {
    if (uSsrSmoothConfidence == 0)
        return 1.0 - smoothstep(0.55, 1.0, max(difference, 0.0) / thickness);
    float start = clamp(1.0 - 0.68 * uSsrConfidenceSoftness, 0.0, 0.90);
    return 1.0 - SsrSmoother((difference / thickness - start) / (1.0 - start));
}

float SsrEdgeFade(vec2 hitUv) {
    vec2 border = min(hitUv, 1.0 - hitUv);
    if (uSsrSmoothConfidence == 0) return smoothstep(0.0, 0.12, min(border.x, border.y));
    vec2 fade = border / (0.12 * uSsrConfidenceSoftness);
    return SsrSmoother(fade.x) * SsrSmoother(fade.y);
}

float SsrForegroundFade(float receiverZ, float hitZ, float rayZ) {
    // A nearer hit is legitimate for a ray toward the eye. Fade it only when the
    // depth rise disagrees with a ray traveling into the scene or nearly sideways.
    float towardEye = smoothstep(-0.10, 0.28, rayZ);
    float foreground = SsrSmoother((hitZ - receiverZ - 0.035) / 0.22);
    return 1.0 - foreground * (1.0 - towardEye);
}

float SsrRoughnessFade(float roughness, float limit) {
    if (uSsrSmoothConfidence == 0) return 1.0 - smoothstep(limit * 0.62, limit, roughness);
    return SsrSmoother((limit - roughness) / (limit * 0.42));
}

float SsrViewZ(float depth) {
    return -uSsrProjZ.y / (depth * 2.0 - 1.0 + uSsrProjZ.x);
}

vec4 TraceSsrHiZ(vec3 fragPosVS, vec3 normalVS, vec3 reflectDir, float facingFade, float roughness) {
    int steps = clamp(uSsrMaxSteps, 12, 96);
    float maxDist = max(uSsrMaxDistance, 1.0);
    float thickness = max(uSsrThickness, 0.05);

    vec3 rayOrigin = fragPosVS + normalVS * 0.025;
    float segLen = maxDist;
    // Clip ray strictly in front of camera near plane (view space Z < -0.08).
    if (reflectDir.z > 1e-4) {
        segLen = min(segLen, (-0.08 - rayOrigin.z) / reflectDir.z);
    }
    if (segLen <= 0.03) {
        return vec4(0.0);
    }
    vec3 rayEnd = rayOrigin + reflectDir * segLen;

    vec4 c0 = uSsrProjection * vec4(rayOrigin, 1.0);
    vec4 c1 = uSsrProjection * vec4(rayEnd, 1.0);
    vec3 ss0 = (c0.xyz / max(c0.w, 1e-5)) * 0.5 + 0.5;
    vec3 ss1 = (c1.xyz / max(c1.w, 1e-5)) * 0.5 + 0.5;
    vec3 ssDir = ss1 - ss0;

    ivec2 fullSize = textureSize(uHiZPyramid, 0);
    vec2 pixelOrigin = ss0.xy * vec2(fullSize);
    vec2 pixelDelta = ssDir.xy * vec2(fullSize);
    float totalPx = max(abs(pixelDelta.x), abs(pixelDelta.y));
    if (totalPx < 0.75) {
        return vec4(0.0);
    }

    vec2 inverseDelta = vec2(abs(pixelDelta.x) > 1e-5 ? 1.0 / pixelDelta.x : 0.0,
                             abs(pixelDelta.y) > 1e-5 ? 1.0 / pixelDelta.y : 0.0);
    ivec2 forward = ivec2(greaterThan(pixelDelta, vec2(0.0)));
    float boundaryBias = 0.002 / totalPx;
    float t = 1.25 / totalPx; // Leave the receiver's own texel before testing.
    int maxMip = min(uSsrHiZMaxMip, 6);
    int mip = 0;
    vec2 hitUv = vec2(0.0);
    float confidence = 0.0;
    float hitT = 0.0;

    for (int i = 0; i < steps && t < 1.0; ++i) {
        vec2 pixel = pixelOrigin + pixelDelta * t;
        if (any(lessThan(pixel, vec2(0.0))) || any(greaterThanEqual(pixel, vec2(fullSize)))) {
            break;
        }

        int cellSize = 1 << mip;
        ivec2 last = max(fullSize >> mip, ivec2(1)) - 1;
        ivec2 cell = min(ivec2(pixel) >> mip, last);
        ivec2 boundary = (cell + forward) * cellSize;
        // The final cell includes any odd border pixels absorbed by the reduction.
        boundary.x = forward.x == 1 && cell.x == last.x ? fullSize.x : boundary.x;
        boundary.y = forward.y == 1 && cell.y == last.y ? fullSize.y : boundary.y;
        vec2 edge = (vec2(boundary) - pixelOrigin) * inverseDelta;
        float exitT = min(1.0, min(inverseDelta.x != 0.0 ? edge.x : 2.0,
                                   inverseDelta.y != 0.0 ? edge.y : 2.0));

        float z0 = ss0.z + ssDir.z * t;
        float z1 = ss0.z + ssDir.z * exitT;
        vec2 depthRange = texelFetch(uHiZPyramid, cell, mip).rg;
        float minZ = depthRange.r;
        bool empty = minZ >= 0.99999 || max(z0, z1) < minZ;
        if (!empty && min(z0, z1) > depthRange.g) {
            // Behind the farthest surface by more than the permitted thickness:
            // descending cannot find a valid hit in this cell either.
            float farSurface = SsrViewZ(depthRange.g);
            float farMargin = max(thickness * 0.45, abs(farSurface) * 0.024);
            float depthBehind = 0.5 * (1.0 - uSsrProjZ.x - uSsrProjZ.y / (farSurface - farMargin));
            empty = min(z0, z1) >= depthBehind;
        }
        if (empty) {
            t = max(t, exitT) + boundaryBias;
            mip = min(mip + 1, maxMip);
            continue;
        }

        if (mip > 0) {
            // If depth increases, the earlier part before the cell minimum is also empty.
            if (ssDir.z > 0.0 && z0 < minZ) {
                t = min(exitT, (minZ - ss0.z) / ssDir.z);
            }
            --mip;
            continue;
        }

        // Inspect only the segment inside this full-resolution pixel. A depth crossing
        // is valid even when the next pixel would have gone right past a thin object.
        float sampleT = t;
        if (ssDir.z > 0.0 && z0 < minZ) {
            sampleT = min(exitT, (minZ - ss0.z) / ssDir.z);
        } else if (ssDir.z < 0.0) {
            sampleT = min(exitT, max(t, (minZ - ss0.z) / ssDir.z));
        }
        float rayZ = SsrViewZ(ss0.z + ssDir.z * sampleT);
        float sceneZ = SsrViewZ(minZ);
        float diff = sceneZ - rayZ;
        float adaptiveThickness = max(thickness * 0.45, abs(rayZ) * 0.022);
        if (diff >= -0.001 && diff < adaptiveThickness) {
            hitUv = (vec2(cell) + 0.5) / vec2(fullSize);
            hitT = sampleT;
            confidence = SsrThicknessFade(diff, adaptiveThickness);
            if (uSsrSmoothConfidence != 0) confidence *= SsrForegroundFade(fragPosVS.z, sceneZ, reflectDir.z);
            break;
        }
        // A false hit behind a silhouette doesn't justify skipping finer neighbors.
        t = max(t, exitT) + boundaryBias;
    }

    if (confidence <= 0.0) {
        return vec4(0.0);
    }
    float worldT = hitT * c0.w / mix(c1.w, c0.w, hitT);
    float edgeFade = SsrEdgeFade(hitUv);
    float distFade = 1.0 - smoothstep(0.65, 1.0, (worldT * segLen) / maxDist);
    confidence *= edgeFade * distFade * facingFade;

    float mipLod = clamp(roughness * 4.0, 0.0, 4.0);
    vec3 hitColor = textureLod(uSceneColor, hitUv, mipLod).rgb;
    return vec4(max(hitColor, vec3(0.0)), confidence);
}

vec4 TraceSsr(vec3 fragPosVS, vec3 normalVS, float roughness) {
    vec3 viewDirVS = normalize(fragPosVS);
    vec3 reflectDir = normalize(reflect(viewDirVS, normalVS));

    // Rays pointing sharply back toward the camera cannot reliably intersect front-facing depth.
    float facingFade = smoothstep(-0.65, 0.05, -reflectDir.z);
    if (uSsrSmoothConfidence != 0)
        facingFade = SsrSmoother((0.65 - reflectDir.z) / 0.70);
    if (facingFade <= 0.001) {
        return vec4(0.0);
    }

    return TraceSsrHiZ(fragPosVS, normalVS, reflectDir, facingFade, roughness);
}
