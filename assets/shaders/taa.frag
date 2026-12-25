#version 450 core

layout(binding = 0) uniform sampler2D uCurrentColor;
layout(binding = 1) uniform sampler2D uHistoryColor;
layout(binding = 2) uniform sampler2D uVelocity;
layout(binding = 3) uniform sampler2D uReactiveMask;
layout(binding = 4) uniform sampler2D uHistoryDepth;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform vec2 uExtent;
uniform mat4 uInvCurrViewProj;
uniform mat4 uPrevViewProj;
uniform float uFeedback;      // Default 0.90
uniform float uGamma;         // Variance clipping gamma (default 1.15)
uniform float uSharpness;     // Lightweight CAS / unsharp (default 0.18)
uniform int uHistoryValid;    // 0 on first frame / resize / reset / teleport
uniform int uViewVelocity;    // 1 = visualize RT3 motion vectors
uniform int uWaterActive;     // 1 = gentle current-frame boost for translucent water

uniform int uTemporalRejection;
uniform vec2 uProjectionZ;
uniform vec2 uHistoryUvOffset;
uniform vec2 uCurrJitter;
uniform float uReactiveScale;
uniform float uDisocclusionScale;

layout(location = 0) out vec4 FragColor;
layout(location = 1) out float HistoryDepth;
layout(location = 2) out vec4 RejectionDebug;

float Luma(vec3 c) {
    return dot(max(c, vec3(0.0)), vec3(0.2126, 0.7152, 0.0722));
}

// Reinhard / Karis luma compression for flicker-free HDR temporal blending.
vec3 CompressHdr(vec3 c) {
    vec3 safe = max(c, vec3(0.0));
    return safe / (1.0 + Luma(safe));
}

vec3 DecompressHdr(vec3 c) {
    vec3 safe = clamp(c, vec3(0.0), vec3(0.9999));
    return safe / max(1.0 - Luma(safe), 1e-4);
}

vec3 RgbToYCoCg(vec3 rgb) {
    return vec3(
         0.25 * rgb.r + 0.50 * rgb.g + 0.25 * rgb.b,
         0.50 * rgb.r                - 0.50 * rgb.b,
        -0.25 * rgb.r + 0.50 * rgb.g - 0.25 * rgb.b
    );
}

vec3 YCoCgToRgb(vec3 ycc) {
    return vec3(
        ycc.x + ycc.y - ycc.z,
        ycc.x         + ycc.z,
        ycc.x - ycc.y - ycc.z
    );
}

// 5-tap Catmull-Rom bicubic history sampling (Jimenez / Filmic SMAA): prevents bilinear blur.
vec3 SampleHistoryCatmullRom(vec2 uv) {
    vec2 texSize = max(uExtent, vec2(1.0));
    vec2 invTexSize = 1.0 / texSize;
    vec2 samplePos = uv * texSize;
    vec2 tc1 = floor(samplePos - 0.5) + 0.5;
    vec2 f = samplePos - tc1;
    vec2 f2 = f * f;
    vec2 f3 = f2 * f;

    vec2 w0 = f2 - 0.5 * (f3 + f);
    vec2 w1 = 1.5 * f3 - 2.5 * f2 + 1.0;
    vec2 w3 = 0.5 * (f3 - f2);
    vec2 w2 = 1.0 - w0 - w1 - w3;

    vec2 w12 = w1 + w2;
    vec2 tc0 = (tc1 - 1.0) * invTexSize;
    vec2 tc3 = (tc1 + 2.0) * invTexSize;
    vec2 tc12 = (tc1 + w2 / max(w12, vec2(1e-5))) * invTexSize;

    vec3 result = vec3(0.0);
    result += textureLod(uHistoryColor, clamp(vec2(tc12.x, tc0.y),  vec2(0.0), vec2(1.0)), 0.0).rgb * (w12.x * w0.y);
    result += textureLod(uHistoryColor, clamp(vec2(tc0.x,  tc12.y), vec2(0.0), vec2(1.0)), 0.0).rgb * (w0.x  * w12.y);
    result += textureLod(uHistoryColor, clamp(vec2(tc12.x, tc12.y), vec2(0.0), vec2(1.0)), 0.0).rgb * (w12.x * w12.y);
    result += textureLod(uHistoryColor, clamp(vec2(tc3.x,  tc12.y), vec2(0.0), vec2(1.0)), 0.0).rgb * (w3.x  * w12.y);
    result += textureLod(uHistoryColor, clamp(vec2(tc12.x, tc3.y),  vec2(0.0), vec2(1.0)), 0.0).rgb * (w12.x * w3.y);
    float weightSum = (w12.x * w0.y) + (w0.x * w12.y) + (w12.x * w12.y) + (w3.x * w12.y) + (w12.x * w3.y);
    return max(result / max(weightSum, 1e-4), vec3(0.0));
}

// Compute camera-only velocity for sky / un-written background pixels.
vec2 ReprojectSkyVelocity(vec2 uv) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, 0.9999, 1.0);
    vec4 world = uInvCurrViewProj * ndc;
    world.xyz /= max(abs(world.w), 1e-5) * (world.w < 0.0 ? -1.0 : 1.0);
    vec4 prevClip = uPrevViewProj * vec4(world.xyz, 1.0);
    vec2 prevNdc = prevClip.xy / max(abs(prevClip.w), 1e-5) * (prevClip.w < 0.0 ? -1.0 : 1.0);
    return (ndc.xy - prevNdc) * 0.5;
}

void main() {
    ivec2 extentI = ivec2(max(uExtent, vec2(1.0)));
    ivec2 pixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), extentI - 1);
    vec2 uv = (vec2(pixel) + 0.5) / vec2(extentI);

    // 1. 3x3 Closest-Depth Velocity Dilation (keeps moving monster silhouettes crisp).
    float closestDepth = 1.0;
    ivec2 closestOffset = ivec2(0);
    vec2 velocity = vec2(0.0);
    if (uTemporalRejection == 0 || uViewVelocity != 0) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                ivec2 p = clamp(pixel + ivec2(dx, dy), ivec2(0), extentI - 1);
                float d = texelFetch(uSceneDepth, p, 0).r;
                if (d < closestDepth) {
                    closestDepth = d;
                    closestOffset = ivec2(dx, dy);
                }
            }
        }
        velocity = closestDepth >= 0.99999 ? ReprojectSkyVelocity(uv)
                 : texelFetch(uVelocity, clamp(pixel + closestOffset, ivec2(0), extentI - 1), 0).rg;
    }

    float rawDepth = texelFetch(uSceneDepth, pixel, 0).r;
    bool sky = rawDepth >= 0.99999;
    HistoryDepth = sky ? 0.0 : uProjectionZ.y / (rawDepth * 2.0 - 1.0 + uProjectionZ.x);
    float currentReactive = uTemporalRejection != 0 ? texelFetch(uReactiveMask, pixel, 0).r : 0.0;
    RejectionDebug = vec4(currentReactive, 0.0, 0.0, 1.0);
    float expectedDepth = 0.0;
    if (uTemporalRejection != 0 && uViewVelocity == 0) {
        vec3 motion = texelFetch(uVelocity, pixel, 0).rgb;
        // Use this surface's motion for depth validation. A dilated foreground vector
        // can follow an occluder and miss the background it just uncovered.
        velocity = sky ? ReprojectSkyVelocity(uv + uCurrJitter * 0.5) : motion.xy;
        expectedDepth = motion.z;
        if (!sky && expectedDepth <= 0.0) {
            vec2 undistortedUv = uv + uCurrJitter * 0.5;
            vec4 world = uInvCurrViewProj * vec4(undistortedUv * 2.0 - 1.0, rawDepth * 2.0 - 1.0, 1.0);
            vec4 prev = uPrevViewProj * (world / world.w);
            expectedDepth = prev.w;
            if (prev.w > 0.0) velocity = undistortedUv - (prev.xy / prev.w * 0.5 + 0.5);
        }
    }

    // Debug view: visualize RT3 velocity vectors (pure black = static (0,0), vivid color = moving).
    if (uViewVelocity != 0) {
        vec2 scaled = velocity * 36.0;
        float speed = length(scaled);
        vec3 vis = vec3(abs(scaled.x), abs(scaled.y), clamp(speed * 0.65, 0.0, 1.0));
        // Slight directional tinting so opposite directions are visually distinct.
        if (scaled.x < 0.0) vis.rb += vec2(0.0, abs(scaled.x) * 0.35);
        if (scaled.y < 0.0) vis.gb += vec2(0.0, abs(scaled.y) * 0.35);
        FragColor = vec4(clamp(vis, vec3(0.0), vec3(1.0)), 1.0);
        return;
    }

    // Keep reset frames and off-screen reprojections on the same output grid.
    vec3 currCenter = max(textureLod(uCurrentColor, uv - 0.5 * uCurrJitter, 0.0).rgb, vec3(0.0));
    if (uHistoryValid == 0) {
        FragColor = vec4(currCenter, currentReactive);
        return;
    }

    // RGB accumulates on the stable output grid. Depth and reactive alpha are
    // single-frame raster samples, so only those follow the Halton phase.
    vec2 historyUv = uv - velocity;
    vec2 validationUv = historyUv + (uTemporalRejection != 0 ? uHistoryUvOffset : vec2(0.0));
    if (any(lessThan(min(historyUv, validationUv), vec2(0.0))) ||
        any(greaterThan(max(historyUv, validationUv), vec2(1.0)))) {
        RejectionDebug.g = 1.0;
        FragColor = vec4(currCenter, currentReactive);
        return;
    }

    float disoccluded = 0.0;
    float reactive = currentReactive;
    if (uTemporalRejection != 0) {
        float previousDepth = texture(uHistoryDepth, validationUv).r;
        if (sky) {
            disoccluded = previousDepth > 0.0 ? 1.0 : 0.0;
        } else if (previousDepth <= 0.0 || expectedDepth <= 0.0) {
            disoccluded = 1.0;
        } else {
            float tolerance = 0.035 + 0.008 * max(expectedDepth, previousDepth);
            disoccluded = smoothstep(tolerance, tolerance * 2.5, abs(expectedDepth - previousDepth));
        }
        // Also reject the history at a pixel a ribbon occupied one frame ago.
        reactive = max(reactive, texture(uHistoryColor, validationUv).a);
        RejectionDebug.rg = vec2(currentReactive, disoccluded);
    }
    float reactiveWeight = clamp(reactive * uReactiveScale, 0.0, 1.0);
    float depthWeight = clamp(disoccluded * uDisocclusionScale, 0.0, 1.0);

    // 2. Gather the 3x3 neighborhood for variance clipping and sharpening.
    vec3 m1 = vec3(0.0);
    vec3 m2 = vec3(0.0);
    vec3 minNb = vec3(1e9);
    vec3 maxNb = vec3(-1e9);
    // Reconstruct the pixel center from the existing taps. Projection[2].xy
    // shifts the raster by -jitter/2 in UV, while the output stays fixed.
    vec2 offset = uCurrJitter * (0.5 * uExtent);
    vec3 currComp = vec3(0.0);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            ivec2 p = clamp(pixel + ivec2(dx, dy), ivec2(0), extentI - 1);
            vec3 raw = max(texelFetch(uCurrentColor, p, 0).rgb, vec3(0.0));
            vec3 comp = CompressHdr(raw);
            minNb = min(minNb, comp);
            maxNb = max(maxNb, comp);
            vec2 weight = max(vec2(0.0), 1.0 - abs(vec2(dx, dy) + offset));
            currComp += comp * (weight.x * weight.y);
            vec3 ycc = RgbToYCoCg(comp);
            m1 += ycc;
            m2 += ycc * ycc;
        }
    }
    vec3 meanYcc = m1 / 9.0;
    vec3 sigmaYcc = sqrt(max(m2 / 9.0 - meanYcc * meanYcc, vec3(0.0)));
    float gamma = clamp(uGamma, 0.5, 2.5);
    gamma = mix(gamma, min(gamma, 0.75), max(reactiveWeight, depthWeight));
    vec3 boxMin = meanYcc - gamma * sigmaYcc;
    vec3 boxMax = meanYcc + gamma * sigmaYcc;

    // 3. Catmull-Rom 5-tap history sample + YCoCg Variance Clipping (anti-ghosting).
    vec3 histRaw = SampleHistoryCatmullRom(historyUv);
    vec3 histComp = CompressHdr(histRaw);
    vec3 histYcc = clamp(RgbToYCoCg(histComp), boxMin, boxMax);
    vec3 clippedHistComp = max(YCoCgToRgb(histYcc), vec3(0.0));

    // 4. Karis/Reinhard luma-weighted blend (adaptively lower feedback on fast motion & active water).
    float velPixels = length(velocity * uExtent);
    float motionAtten = clamp(velPixels * 0.035, 0.0, 0.25);
    float waterAtten = (uWaterActive != 0 && uTemporalRejection == 0) ? 0.08 : 0.0;
    float feedback = clamp(uFeedback - motionAtten - waterAtten, 0.55, 0.96);
    feedback *= (1.0 - reactiveWeight) * (1.0 - depthWeight);
    // Sharpen only the new contribution so detail isn't amplified every frame.
    if (uSharpness > 0.001) {
        vec3 detail = currComp - YCoCgToRgb(meanYcc);
        currComp = clamp(currComp + detail * clamp(uSharpness, 0.0, 0.5), minNb, maxNb);
    }
    vec3 resolvedComp = mix(currComp, clippedHistComp, feedback);

    vec3 resolvedHdr = DecompressHdr(resolvedComp);
    if (any(isnan(resolvedHdr)) || any(isinf(resolvedHdr))) {
        resolvedHdr = currCenter;
    }
    FragColor = vec4(max(resolvedHdr, vec3(0.0)), currentReactive);
}
