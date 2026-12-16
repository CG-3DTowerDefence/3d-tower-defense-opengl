#version 450 core

layout(binding = 5) uniform sampler2D uSceneDepth;

uniform int uStorm;
uniform int uWeather;
uniform float uEmissiveBoost;
uniform float uOpacity;
uniform bool uSoftParticles;
uniform float uSoftParticleFade;
uniform vec2 uProjZ;

in vec2 vLocal;
in vec3 vColor;
in float vAlpha;
in float vLeafFaceLight;

flat in float vSpeed;
flat in float vSeed;
layout(location = 0) out vec4 FragColor;
layout(location = 2) out float Reactive;

float LinearDepth(float d) {
    return uProjZ.y / (d * 2.0 - 1.0 + uProjZ.x);
}

// Evaluate one pointed serrated Acer palmatum maple lobe + distance to its central vein.
float MapleLobeSdf(vec2 q, vec2 dir, float len, float halfWidth, inout float minVein) {
    vec2 perp = vec2(-dir.y, dir.x);
    float along = dot(q, dir);
    float across = abs(dot(q, perp));
    float t = clamp(along / len, 0.0, 1.0);

    // Track crisp central vein running from hub to ~86% of lobe length.
    if (along >= -0.02 && along <= len * 0.88) {
        float veinTaper = mix(0.010, 0.002, t);
        minVein = min(minVein, max(across - veinTaper, 0.0));
    }

    // Classic lanceolate Japanese maple lobe profile: narrow sinus base -> broad palm -> acuminate sharp tip.
    float env = sin(pow(t, 0.70) * 3.14159265) * mix(1.0, 0.34, smoothstep(0.62, 1.0, t));
    // Crisp marginal serrations along the outer sides of each lobe.
    float toothMask = smoothstep(0.20, 0.38, t) * smoothstep(0.95, 0.76, t);
    float teeth = 1.0 + 0.16 * sin(t * 25.0) * toothMask;

    float sideDist = across - halfWidth * env * teeth;
    float capDist = max(-along - 0.04, along - len);
    return max(sideDist, capDist);
}

// Smooth minimum so the 5 lobes fuse gracefully into the central maple palm with crisp deep sinuses.
float SmoothMin(float a, float b, float k) {
    float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

void main() {
    float shape = 0.0;
    float veinMask = 0.0;
    float stemMask = 0.0;
    float leafRadial = 0.0;

    if (uWeather == 4) {
        // Analytic high-precision 5-lobe Acer palmatum red maple leaf + curved petiole stem + 5 veins.
        vec2 hub = vec2(0.0, -0.22);
        vec2 q = vLocal - hub;
        float minVein = 10.0;

        // 5 lobes: central (0 deg), upper pair (+/-46 deg), basal pair (+/-98 deg).
        float dCenter = MapleLobeSdf(q, vec2( 0.0000,  1.0000), 1.02, 0.235, minVein);
        float dUpL    = MapleLobeSdf(q, vec2(-0.7193,  0.6947), 0.86, 0.195, minVein);
        float dUpR    = MapleLobeSdf(q, vec2( 0.7193,  0.6947), 0.86, 0.195, minVein);
        float dLowL   = MapleLobeSdf(q, vec2(-0.9903, -0.1392), 0.56, 0.150, minVein);
        float dLowR   = MapleLobeSdf(q, vec2( 0.9903, -0.1392), 0.56, 0.150, minVein);

        float dPalm = length(q) - 0.135;
        float dLobes = min(dCenter, min(min(dUpL, dUpR), min(dLowL, dLowR)));
        float dBlade = SmoothMin(dLobes, dPalm, 0.045);

        // Slender gently curved petiole stem extending below the hub.
        float stemT = clamp((-0.20 - vLocal.y) / 0.64, 0.0, 1.0);
        float stemCurve = (vSeed > 0.5 ? 1.0 : -1.0) * 0.065 * stemT * stemT;
        float stemHalfW = mix(0.026, 0.015, stemT);
        float dStem = max(abs(vLocal.x - stemCurve) - stemHalfW,
                          max(vLocal.y - (-0.18), (-0.84) - vLocal.y));

        float dLeaf = min(dBlade, dStem);
        float aa = max(fwidth(dLeaf), 0.020);
        shape = 1.0 - smoothstep(-aa * 0.35, aa * 1.15, dLeaf);
        stemMask = (dStem < dBlade) ? 1.0 : 0.0;
        veinMask = (1.0 - smoothstep(0.004, 0.032, minVein)) * (1.0 - stemMask);
        leafRadial = clamp(length(q) / 0.95, 0.0, 1.0);
    } else if (uStorm != 0 || uWeather == 3) {
        // Soft tapered wind-streak capsule.
        float dist = length(vec2(vLocal.x, vLocal.y * 1.25));
        shape = 1.0 - smoothstep(0.18, 1.0, dist);
    } else {
        // Soft circular snowflake with bright core.
        float dist = length(vLocal);
        shape = 1.0 - smoothstep(0.15, 0.98, dist);
    }
    if (shape <= 0.002) {
        discard;
    }

    float softFade = 1.0;
    if (uSoftParticles) {
        ivec2 depthSize = textureSize(uSceneDepth, 0);
        ivec2 px = clamp(ivec2(gl_FragCoord.xy), ivec2(0), depthSize - ivec2(1));
        float sceneRaw = texelFetch(uSceneDepth, px, 0).r;
        if (sceneRaw < 0.99999) {
            float sceneZ = LinearDepth(sceneRaw);
            float particleZ = LinearDepth(gl_FragCoord.z);
            float fadeDist = (uWeather == 4) ? max(uSoftParticleFade * 0.55, 0.14) : max(uSoftParticleFade, 0.01);
            softFade = smoothstep(0.0, fadeDist, sceneZ - particleZ);
        }
    }

    float alpha = shape * vAlpha * softFade * uOpacity;
    if (alpha <= 0.002) {
        discard;
    }

    vec3 color = vColor;
    if (uStorm != 0) {
        // HDR boost triggers soft Step 5A Bloom on Originium Storm dust.
        color *= max(uEmissiveBoost, 0.1) * (0.75 + 0.55 * shape);
    } else if (uWeather == 1 && uEmissiveBoost > 1.01) {
        // Supporter global winter snow: crisp cool-ice core contrast for 2.5K legibility without inflating particle count.
        color = mix(color * vec3(0.72, 0.88, 1.06), vec3(0.92, 0.98, 1.12) * uEmissiveBoost,
                    smoothstep(0.16, 0.80, shape));
    } else if (uWeather == 4) {
        // Sunlit translucent ruby-crimson vs dignified shadowed wine-crimson (strictly no Bloom blowout!).
        vec3 darkSide = vColor * vec3(0.38, 0.28, 0.34);
        vec3 litFace = vColor * vec3(1.12, 0.86, 0.78) + vec3(0.14, 0.022, 0.010) * leafRadial;
        color = mix(darkSide, litFace, vLeafFaceLight);
        // Subtle 5-vein micro-contrast and darker woody petiole stem.
        vec3 veinTone = mix(color * 0.65, color * 1.24 + vec3(0.05, 0.010, 0.004), vLeafFaceLight);
        color = mix(color, veinTone, veinMask * 0.50);
        color = mix(color, vec3(0.22, 0.06, 0.04) * mix(0.65, 1.15, vLeafFaceLight), stemMask);
        color = min(color, vec3(0.94, 0.18, 0.08));
    }
    Reactive = (uWeather == 4)
        ? (0.52 * smoothstep(0.05, 0.55, alpha))
        : (mix(0.10, 0.55, smoothstep(0.7, 9.0, vSpeed)) * smoothstep(0.01, 0.35, alpha));
    FragColor = vec4(color, alpha);
}
