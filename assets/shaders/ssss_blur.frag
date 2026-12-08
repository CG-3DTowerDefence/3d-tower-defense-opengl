#version 450 core

// Jimenez (2015) Separable Subsurface Scattering (Step 20A)
// Two-pass 1D depth-aware energy-conserving RGB diffusion strictly on Diffuse HDR,
// preserving sharp wet specular highlights and zero silhouette bleeding.

in vec2 vUv;

layout(binding = 0) uniform sampler2D uDiffuse;
layout(binding = 1) uniform sampler2D uSpecular;
layout(binding = 2) uniform sampler2D uGBufferDepth;
layout(binding = 3) uniform sampler2D uVelocitySss;
layout(binding = 4) uniform sampler2D uOriginalDiffuse;

uniform vec2 uDir;             // (1, 0) for Horizontal pass, (0, 1) for Vertical + Recombine pass
uniform int uCombineSpecular;  // 0 on Pass 1, 1 on Pass 2
uniform vec2 uProjectionZ;     // vec2(proj[2][2], proj[3][2])
uniform vec2 uProjScale;       // vec2(proj[0][0], proj[1][1])
uniform float uSssWidth;       // World-space scattering width (e.g., 0.14 world units)
uniform float uFollowSurface;  // Depth discontinuity rejection sharpness
uniform float uGiantStrength;  // Profile 0 (Giant Warm-Orange Jelly Umbrella) scale
uniform float uMonsterStrength;// Profile 1 (Monster Organic Skin) scale
uniform int uDebugView;        // 0: Final, 1: SSS Mask, 2: SSS Delta

layout(location = 0) out vec4 FragColor;

const float kSceneBackgroundDepth = 0.99999;

// 13-tap energy-conserving normalized Jimenez (2015) separable RGB kernels
// .rgb = channel weight (strictly sums to vec3(1.0)), .a = normalized offset in [-1, +1]
// Profile 0: Giant Warm-Orange Thick Jelly Umbrella (wide red, medium green, tight blue)
const vec4 kKernelGiant[13] = vec4[13](
    vec4(0.028735, 0.000527, 0.000000, -1.00),
    vec4(0.052855, 0.005746, 0.000000, -0.75),
    vec4(0.069860, 0.024868, 0.000001, -0.52),
    vec4(0.075327, 0.046186, 0.000661, -0.34),
    vec4(0.096734, 0.081078, 0.012761, -0.20),
    vec4(0.116785, 0.204213, 0.193174, -0.09),
    vec4(0.119408, 0.274767, 0.586806,  0.00),
    vec4(0.116785, 0.204213, 0.193174, +0.09),
    vec4(0.096734, 0.081078, 0.012761, +0.20),
    vec4(0.075327, 0.046186, 0.000661, +0.34),
    vec4(0.069860, 0.024868, 0.000001, +0.52),
    vec4(0.052855, 0.005746, 0.000000, +0.75),
    vec4(0.028735, 0.000527, 0.000000, +1.00)
);

// Profile 1: Organic Monster Skin (crimson-peach scatter, tighter detail retention)
const vec4 kKernelSkin[13] = vec4[13](
    vec4(0.014642, 0.000019, 0.000000, -1.00),
    vec4(0.036324, 0.000822, 0.000000, -0.75),
    vec4(0.058505, 0.008863, 0.000000, -0.52),
    vec4(0.067505, 0.026584, 0.000055, -0.34),
    vec4(0.097997, 0.059085, 0.004827, -0.20),
    vec4(0.145344, 0.227352, 0.163396, -0.09),
    vec4(0.159365, 0.354552, 0.663445,  0.00),
    vec4(0.145344, 0.227352, 0.163396, +0.09),
    vec4(0.097997, 0.059085, 0.004827, +0.20),
    vec4(0.067505, 0.026584, 0.000055, +0.34),
    vec4(0.058505, 0.008863, 0.000000, +0.52),
    vec4(0.036324, 0.000822, 0.000000, +0.75),
    vec4(0.014642, 0.000019, 0.000000, +1.00)
);

float LinearDepth(float depth) {
    return uProjectionZ.y / (depth * 2.0 - 1.0 + uProjectionZ.x);
}

void main() {
    ivec2 extent = textureSize(uDiffuse, 0);
    ivec2 pixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), extent - 1);
    float centerDepth = texelFetch(uGBufferDepth, pixel, 0).r;

    if (centerDepth >= kSceneBackgroundDepth) {
        if (uCombineSpecular != 0 && uDebugView != 0) {
            FragColor = vec4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        discard;
    }

    vec3 centerDiffuse = texelFetch(uDiffuse, pixel, 0).rgb;
    float rawSss = texelFetch(uVelocitySss, pixel, 0).a;
    bool isMonster = rawSss < 0.0;
    float baseMask = abs(rawSss);
    float profileScale = isMonster ? uMonsterStrength : uGiantStrength;
    float mask = clamp(baseMask * profileScale, 0.0, 1.0);

    // Fast early-out for all non-SSS surfaces (stone, terrain, towers, boxes, portals): zero blur & zero bleed!
    if (mask <= 0.001) {
        if (uCombineSpecular != 0) {
            if (uDebugView != 0) {
                FragColor = vec4(0.0, 0.0, 0.0, 1.0);
            } else {
                vec3 spec = texelFetch(uSpecular, pixel, 0).rgb;
                FragColor = vec4(centerDiffuse + spec, 1.0);
            }
        } else {
            FragColor = vec4(centerDiffuse, 1.0);
        }
        return;
    }

    if (uCombineSpecular != 0 && uDebugView == 1) {
        // Color-coded SSS Mask debug view: warm orange = Profile 0 (Giant Jelly), magenta-rose = Profile 1 (Monster Skin).
        vec3 tint = isMonster ? vec3(0.95, 0.22, 0.56) : vec3(1.0, 0.48, 0.08);
        FragColor = vec4(tint * mask, 1.0);
        return;
    }

    float centerLinearZ = max(LinearDepth(centerDepth), 0.25);
    float worldRadius = uSssWidth * mask * (isMonster ? 0.62 : 1.0);
    // Perspective-correct screen-space UV step (strictly isotropic in world space across aspect ratios).
    vec2 axisScale = vec2(0.5 * uProjScale.x, 0.5 * uProjScale.y);
    vec2 stepUv = uDir * min((worldRadius * axisScale) / centerLinearZ, vec2(0.085));
    vec2 stepPx = stepUv * vec2(extent);
    vec2 centerPx = vec2(pixel) + 0.5;

    vec3 accum = vec3(0.0);
    for (int i = 0; i < 13; ++i) {
        vec4 tap = isMonster ? kKernelSkin[i] : kKernelGiant[i];
        if (i == 6) {
            accum += tap.rgb * centerDiffuse;
            continue;
        }
        ivec2 samplePx = clamp(ivec2(floor(centerPx + stepPx * tap.a)), ivec2(0), extent - 1);
        float sampleDepth = texelFetch(uGBufferDepth, samplePx, 0).r;
        float sampleRawSss = texelFetch(uVelocitySss, samplePx, 0).a;

        // Hard silhouette & cross-profile guard: never sample background sky/stone or mismatched material profile.
        bool validSurface = (sampleDepth < kSceneBackgroundDepth) &&
                            (abs(sampleRawSss) > 0.01) &&
                            ((sampleRawSss < 0.0) == isMonster);
        vec3 sampleColor = centerDiffuse;
        if (validSurface) {
            float sampleLinearZ = LinearDepth(sampleDepth);
            float depthDelta = abs(centerLinearZ - sampleLinearZ);
            // Jimenez (2015) depth-aware follow-surface weight: smooth across gently curved caps/skin,
            // sharp rejection across self-occlusion folds and geometric discontinuities.
            float reject = clamp((uFollowSurface * 0.18) * max(depthDelta - 0.04, 0.0), 0.0, 1.0);
            vec3 fetched = texelFetch(uDiffuse, samplePx, 0).rgb;
            sampleColor = mix(fetched, centerDiffuse, reject);
        }
        accum += tap.rgb * sampleColor;
    }

    if (uCombineSpecular != 0) {
        if (uDebugView == 2) {
            // View SSS Delta: warm orange-red = subsurface light gained in shadow terminator;
            // cool cyan-blue = energy conserved/donated from sunlit side (proves energy conservation!).
            vec3 origDiffuse = texelFetch(uOriginalDiffuse, pixel, 0).rgb;
            vec3 delta = accum - origDiffuse;
            vec3 gained = max(delta, vec3(0.0)) * 7.5;
            vec3 donated = max(-delta, vec3(0.0));
            float donatedLuma = dot(donated, vec3(0.35, 0.45, 0.20));
            vec3 vis = gained + vec3(0.14, 0.55, 0.95) * (donatedLuma * 6.0);
            FragColor = vec4(vis, 1.0);
        } else {
            vec3 spec = texelFetch(uSpecular, pixel, 0).rgb;
            FragColor = vec4(accum + spec, 1.0);
        }
    } else {
        FragColor = vec4(accum, 1.0);
    }
}
