#version 450 core

layout(binding = 0) uniform sampler2D uLdrColor;

uniform float uContrastThreshold;
uniform float uRelativeThreshold;
uniform float uSubpixelBlending;
uniform int uShowEdges;

in vec2 vUV;
out vec4 FragColor;

float SampleLuma(vec2 uv) {
    return texture(uLdrColor, uv).a;
}

void main() {
    vec2 texel = 1.0 / vec2(textureSize(uLdrColor, 0));
    vec4 centerSample = texture(uLdrColor, vUV);
    vec3 rgbM = centerSample.rgb;
    float lumaM = centerSample.a;

    float lumaN = SampleLuma(vUV + vec2(0.0, texel.y));
    float lumaS = SampleLuma(vUV - vec2(0.0, texel.y));
    float lumaE = SampleLuma(vUV + vec2(texel.x, 0.0));
    float lumaW = SampleLuma(vUV - vec2(texel.x, 0.0));

    float lumaMin = min(lumaM, min(min(lumaN, lumaS), min(lumaE, lumaW)));
    float lumaMax = max(lumaM, max(max(lumaN, lumaS), max(lumaE, lumaW)));
    float lumaRange = lumaMax - lumaMin;

    float threshold = max(uContrastThreshold, lumaMax * uRelativeThreshold);
    if (lumaRange < threshold) {
        if (uShowEdges != 0) {
            FragColor = vec4(vec3(lumaM * 0.35), 1.0);
        } else {
            FragColor = vec4(rgbM, 1.0);
        }
        return;
    }

    float lumaNW = SampleLuma(vUV + vec2(-texel.x,  texel.y));
    float lumaNE = SampleLuma(vUV + vec2( texel.x,  texel.y));
    float lumaSW = SampleLuma(vUV + vec2(-texel.x, -texel.y));
    float lumaSE = SampleLuma(vUV + vec2( texel.x, -texel.y));

    float lumaNS = lumaN + lumaS;
    float lumaEW = lumaE + lumaW;
    float lumaCornersN = lumaNW + lumaNE;
    float lumaCornersS = lumaSW + lumaSE;
    float lumaCornersW = lumaNW + lumaSW;
    float lumaCornersE = lumaNE + lumaSE;

    // Subpixel aliasing factor (FXAA 3.11 Quality).
    float subpixelFilter = abs((2.0 * (lumaNS + lumaEW) + (lumaCornersN + lumaCornersS)) * (1.0 / 12.0) - lumaM);
    float subpixelFactor = clamp(subpixelFilter / lumaRange, 0.0, 1.0);
    subpixelFactor = smoothstep(0.0, 1.0, subpixelFactor);
    float subpixelBlend = subpixelFactor * subpixelFactor * uSubpixelBlending;

    // Edge orientation: horizontal vs vertical.
    float edgeHorizontal =
        abs(-2.0 * lumaW + lumaCornersW) +
        abs(-2.0 * lumaM + lumaNS) * 2.0 +
        abs(-2.0 * lumaE + lumaCornersE);
    float edgeVertical =
        abs(-2.0 * lumaN + lumaCornersN) +
        abs(-2.0 * lumaM + lumaEW) * 2.0 +
        abs(-2.0 * lumaS + lumaCornersS);
    bool isHorizontal = edgeHorizontal >= edgeVertical;

    if (uShowEdges != 0) {
        vec3 edgeColor = isHorizontal ? vec3(1.0, 0.18, 0.65) : vec3(0.15, 0.92, 1.0);
        float strength = clamp(lumaRange / max(threshold, 1e-4) * 0.5, 0.35, 1.0);
        FragColor = vec4(mix(vec3(lumaM * 0.35), edgeColor, strength), 1.0);
        return;
    }

    float lumaPos = isHorizontal ? lumaN : lumaE;
    float lumaNeg = isHorizontal ? lumaS : lumaW;
    float gradPos = abs(lumaPos - lumaM);
    float gradNeg = abs(lumaNeg - lumaM);

    float stepLength = isHorizontal ? texel.y : texel.x;
    float lumaLocalAvg;
    float gradScaled;
    if (gradPos >= gradNeg) {
        lumaLocalAvg = 0.5 * (lumaPos + lumaM);
        gradScaled = 0.25 * gradPos;
    } else {
        stepLength = -stepLength;
        lumaLocalAvg = 0.5 * (lumaNeg + lumaM);
        gradScaled = 0.25 * gradNeg;
    }

    vec2 currentUv = vUV;
    if (isHorizontal) {
        currentUv.y += stepLength * 0.5;
    } else {
        currentUv.x += stepLength * 0.5;
    }

    vec2 offset = isHorizontal ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);
    vec2 uv1 = currentUv - offset;
    vec2 uv2 = currentUv + offset;

    float lumaEnd1 = SampleLuma(uv1) - lumaLocalAvg;
    float lumaEnd2 = SampleLuma(uv2) - lumaLocalAvg;
    bool reached1 = abs(lumaEnd1) >= gradScaled;
    bool reached2 = abs(lumaEnd2) >= gradScaled;
    bool reachedBoth = reached1 && reached2;

    const float steps[9] = float[9](1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 4.0, 8.0);
    if (!reachedBoth) {
        for (int i = 0; i < 9; ++i) {
            if (!reached1) {
                uv1 -= offset * steps[i];
                lumaEnd1 = SampleLuma(uv1) - lumaLocalAvg;
                reached1 = abs(lumaEnd1) >= gradScaled;
            }
            if (!reached2) {
                uv2 += offset * steps[i];
                lumaEnd2 = SampleLuma(uv2) - lumaLocalAvg;
                reached2 = abs(lumaEnd2) >= gradScaled;
            }
            if (reached1 && reached2) {
                break;
            }
        }
    }

    float dist1 = isHorizontal ? (vUV.x - uv1.x) : (vUV.y - uv1.y);
    float dist2 = isHorizontal ? (uv2.x - vUV.x) : (uv2.y - vUV.y);
    bool closer1 = dist1 < dist2;
    float minDist = min(dist1, dist2);
    float span = max(dist1 + dist2, 1e-5);

    bool lumaCenterSmaller = lumaM < lumaLocalAvg;
    bool goodSpan = ((closer1 ? lumaEnd1 : lumaEnd2) < 0.0) != lumaCenterSmaller;
    float edgeBlend = goodSpan ? (0.5 - minDist / span) : 0.0;
    float finalBlend = max(edgeBlend, subpixelBlend);

    vec2 finalUv = vUV;
    if (isHorizontal) {
        finalUv.y += stepLength * finalBlend;
    } else {
        finalUv.x += stepLength * finalBlend;
    }
    FragColor = vec4(texture(uLdrColor, finalUv).rgb, 1.0);
}
