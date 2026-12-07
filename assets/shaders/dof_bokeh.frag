#version 450 core

layout(binding = 0) uniform sampler2D uSceneColor;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform vec2 uProjZ;          // projection[2][2], projection[3][2]
uniform vec2 uExtent;         // renderW, renderH
uniform float uFocusDistance; // linear view-space distance to focal plane
uniform float uFocusRange;    // sharp in-focus band width (world units)
uniform float uAperture;      // blur strength multiplier
uniform float uMaxBlurPx;     // max CoC radius in pixels
uniform int uSampleCount;     // 16 (High) .. 32 (Ultra)
uniform int uDofMode;         // 0: Auto Focus on Tower, 1: Tilt-Shift Overview, 2: Manual
uniform float uIntensity;     // 0..1 smooth transition weight (driven by Camera::FocusWeight in Auto mode)
uniform int uViewCoC;         // 1: debug Red(near) / Green(focus) / Blue(far)

out vec4 FragColor;

float LinearDepth(float depth) {
    if (depth >= 0.99999) {
        return 500.0;
    }
    return uProjZ.y / (depth * 2.0 - 1.0 + uProjZ.x);
}

// Signed Circle of Confusion in [-1, 1]: negative = near blur, 0 = in-focus, positive = far blur.
float ComputeCoC(vec2 uv, float linZ) {
    if (uDofMode == 1) {
        // Tilt-Shift Overview: horizontal focal band centered at uv.y = 0.50 for miniature diorama look.
        float halfBand = clamp(uFocusRange / (2.0 * max(uFocusDistance, 1.0)), 0.025, 0.4);
        float band = abs(uv.y - 0.50) - halfBand;
        if (band <= 0.0) {
            return 0.0;
        }
        float tiltSign = (uv.y < 0.50) ? -1.0 : 1.0;
        return tiltSign * clamp(band * uAperture * 2.8, 0.0, 1.0);
    }

    float delta = linZ - uFocusDistance;
    float absDist = abs(delta) - uFocusRange * 0.5;
    if (absDist <= 0.0) {
        return 0.0;
    }
    float coc = (absDist / max(linZ, 0.5)) * uAperture * 2.6;
    return sign(delta) * clamp(coc, 0.0, 1.0) * uIntensity;
}

void main() {
    vec2 vUv = gl_FragCoord.xy / max(uExtent, vec2(1.0));
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float centerDepth = texelFetch(uSceneDepth, pixel, 0).r;
    float centerZ = LinearDepth(centerDepth);
    float centerCoC = ComputeCoC(vUv, centerZ);

    if (uViewCoC != 0) {
        float absCoC = abs(centerCoC);
        vec3 nearCol = vec3(0.95, 0.20, 0.18);
        vec3 focusCol = vec3(0.14, 0.86, 0.34);
        vec3 farCol = vec3(0.18, 0.48, 0.98);
        vec3 vis = centerCoC < 0.0 ? mix(focusCol, nearCol, smoothstep(0.02, 0.65, absCoC))
                                   : mix(focusCol, farCol, smoothstep(0.02, 0.65, absCoC));
        FragColor = vec4(vis, 1.0);
        return;
    }

    vec3 centerColor = texelFetch(uSceneColor, pixel, 0).rgb;
    float absCenterCoC = abs(centerCoC);
    float maxRadius = max(uMaxBlurPx, 1.0);
    float gatherRadius = absCenterCoC * maxRadius;
    if (gatherRadius < 0.5) {
        FragColor = vec4(centerColor, 1.0);
        return;
    }

    int samples = clamp(uSampleCount, 8, 32);
    vec2 texel = 1.0 / max(uExtent, vec2(1.0));

    // Per-pixel golden-angle jitter eliminates Vogel disk ring artifacts.
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float angleOffset = ign * 6.2831853;
    const float kGoldenAngle = 2.39996323;

    vec3 colorSum = centerColor;
    float weightSum = 1.0;

    for (int i = 0; i < samples; ++i) {
        float r = sqrt((float(i) + 0.5) / float(samples)) * gatherRadius;
        float theta = float(i) * kGoldenAngle + angleOffset;
        vec2 offsetUv = vec2(cos(theta), sin(theta)) * r * texel;
        vec2 sampleUv = clamp(vUv + offsetUv, vec2(0.001), vec2(0.999));

        ivec2 samplePixel = ivec2(sampleUv * uExtent);
        float sampleDepth = texelFetch(uSceneDepth, samplePixel, 0).r;
        float sampleZ = LinearDepth(sampleDepth);
        float sampleCoC = ComputeCoC(sampleUv, sampleZ);
        float sampleRadius = abs(sampleCoC) * maxRadius;

        // Sharp neighbors stay on their own focal layer. Reject the farther
        // layer when gathering across the boundary of a foreground surface.
        float depthGap = max(sampleZ - centerZ, 0.0);
        float edgeTolerance = max(0.08, 0.015 * centerZ);
        float layerWeight = centerCoC < 0.0
            ? 1.0 - smoothstep(edgeTolerance, 2.0 * edgeTolerance, depthGap) : 1.0;
        float w = smoothstep(r - 0.5, r + 0.5, sampleRadius) *
                  smoothstep(0.5, 1.5, sampleRadius) * layerWeight;

        if (w > 0.001) {
            vec3 sampleCol = texelFetch(uSceneColor, samplePixel, 0).rgb;
            // Mild HDR bokeh highlight emphasis so defocused tower cores bloom into soft bokeh orbs.
            float luma = dot(sampleCol, vec3(0.2126, 0.7152, 0.0722));
            float bokehBoost = 1.0 + smoothstep(0.85, 2.5, luma) * 0.45 * abs(sampleCoC);
            colorSum += sampleCol * (w * bokehBoost);
            weightSum += w * bokehBoost;
        }
    }

    vec3 blurred = colorSum / weightSum;
    FragColor = vec4(mix(centerColor, blurred, smoothstep(0.5, 2.0, gatherRadius)), 1.0);
}
