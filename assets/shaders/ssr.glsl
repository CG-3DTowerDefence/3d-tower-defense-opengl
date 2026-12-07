// Shared view-space Screen-Space Reflections (SSR) with IGN jitter,
// thickness rejection, 6-step binary search refinement, and smooth edge fade.

layout(binding = 10) uniform sampler2D uSceneColor;
layout(binding = 15) uniform sampler2D uSceneDepth;

uniform mat4 uSsrProjection;
uniform vec2 uSsrProjZ; // projection[2][2], projection[3][2]
uniform int uSsrMaxSteps;
uniform float uSsrMaxDistance;
uniform float uSsrThickness;

float SsrViewZ(float depth) {
    return -uSsrProjZ.y / (depth * 2.0 - 1.0 + uSsrProjZ.x);
}

vec2 SsrProjectUv(vec3 posVS) {
    vec4 clip = uSsrProjection * vec4(posVS, 1.0);
    return (clip.xy / max(clip.w, 1e-5)) * 0.5 + 0.5;
}

vec4 TraceSsr(vec3 fragPosVS, vec3 normalVS, float roughness) {
    vec3 viewDirVS = normalize(fragPosVS);
    vec3 reflectDir = normalize(reflect(viewDirVS, normalVS));

    // Rays pointing sharply back toward the camera cannot reliably intersect front-facing depth.
    float facingFade = smoothstep(-0.65, 0.05, -reflectDir.z);
    if (facingFade <= 0.001) {
        return vec4(0.0);
    }

    int steps = clamp(uSsrMaxSteps, 8, 96);
    float maxDist = max(uSsrMaxDistance, 1.0);
    float thickness = max(uSsrThickness, 0.04);

    // Exponential (near-dense, far-sparse) raymarching eliminates close-range Venetian-blind step banding.
    float stepLen = 0.035;
    float growth = clamp(pow(clamp(maxDist / (stepLen * 4.0), 4.0, 400.0), 1.0 / float(steps)), 1.045, 1.16);

    // Interleaved Gradient Noise jitter offsets initial ray travel in [0.25, 1.0] * stepLen.
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 rayOrigin = fragPosVS + normalVS * 0.025;
    vec3 prevPos = rayOrigin;
    float travel = (0.25 + 0.75 * ign) * stepLen;

    bool hit = false;
    vec3 hitPos = rayOrigin;
    float hitStepLen = stepLen;
    for (int i = 0; i < steps; ++i) {
        if (travel > maxDist) {
            break;
        }
        vec3 currPos = rayOrigin + reflectDir * travel;
        if (currPos.z >= -0.05) {
            break;
        }
        vec2 uv = SsrProjectUv(currPos);
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
            break;
        }
        float sampledDepth = textureLod(uSceneDepth, uv, 0.0).r;
        if (sampledDepth < 0.99999) {
            float sceneZ = SsrViewZ(sampledDepth);
            float depthDiff = sceneZ - currPos.z;
            float adaptiveThickness = max(thickness * 0.35, stepLen * 1.25);
            if (depthDiff > 0.0 && depthDiff < adaptiveThickness) {
                // 6-step binary search refinement strictly inside [prevPos, currPos].
                vec3 lo = prevPos;
                vec3 hi = currPos;
                for (int b = 0; b < 6; ++b) {
                    vec3 mid = 0.5 * (lo + hi);
                    vec2 midUv = SsrProjectUv(mid);
                    float midDepth = textureLod(uSceneDepth, clamp(midUv, vec2(0.001), vec2(0.999)), 0.0).r;
                    float midDiff = (midDepth < 0.99999) ? (SsrViewZ(midDepth) - mid.z) : -1.0;
                    if (midDiff > 0.0 && midDiff < adaptiveThickness * 1.15) {
                        hi = mid;
                    } else {
                        lo = mid;
                    }
                }
                hitPos = hi;
                hitStepLen = stepLen;
                hit = true;
                break;
            }
        }
        prevPos = currPos;
        travel += stepLen;
        stepLen *= growth;
    }

    if (!hit) {
        return vec4(0.0);
    }

    vec2 hitUv = SsrProjectUv(hitPos);
    if (any(lessThan(hitUv, vec2(0.0))) || any(greaterThan(hitUv, vec2(1.0)))) {
        return vec4(0.0);
    }
    float finalDepth = textureLod(uSceneDepth, hitUv, 0.0).r;
    if (finalDepth >= 0.99999) {
        return vec4(0.0);
    }
    float finalSceneZ = SsrViewZ(finalDepth);
    float finalThickness = max(thickness * 0.35, hitStepLen * 1.25);
    float finalDiff = finalSceneZ - hitPos.z;
    if (finalDiff < -0.04 || finalDiff > finalThickness) {
        return vec4(0.0);
    }

    // Foreground occlusion guard: attenuate false ghost reflections when a receding ray samples
    // a foreground block edge that is closer to the camera than the water surface itself.
    float fgFade = 1.0;
    if (finalSceneZ > fragPosVS.z + 0.04 && reflectDir.z < 0.05) {
        fgFade = 1.0 - smoothstep(0.04, 0.18, finalSceneZ - fragPosVS.z);
    }
    float thickFade = 1.0 - smoothstep(finalThickness * 0.55, finalThickness, max(finalDiff, 0.0));

    vec2 border = min(hitUv, 1.0 - hitUv);
    float edgeFade = smoothstep(0.0, 0.12, min(border.x, border.y));
    float distFade = 1.0 - smoothstep(0.65, 1.0, length(hitPos - rayOrigin) / maxDist);
    float confidence = clamp(edgeFade * distFade * facingFade * fgFade * thickFade, 0.0, 1.0);

    float mip = clamp(roughness * 4.0, 0.0, 4.0);
    vec3 hitColor = textureLod(uSceneColor, hitUv, mip).rgb;
    return vec4(max(hitColor, vec3(0.0)), confidence);
}
