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

flat in float vSpeed;
layout(location = 0) out vec4 FragColor;
layout(location = 2) out float Reactive;

float LinearDepth(float d) {
    return uProjZ.y / (d * 2.0 - 1.0 + uProjZ.x);
}

void main() {
    float shape;
    if (uStorm != 0 || uWeather == 3) {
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
            softFade = smoothstep(0.0, max(uSoftParticleFade, 0.01), sceneZ - particleZ);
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
        // Restrained gilded incense dust & cinnabar shimmer with soft luminous core.
        color *= (0.95 + 0.65 * shape);
    }
    Reactive = mix(0.10, 0.55, smoothstep(0.7, 9.0, vSpeed)) * smoothstep(0.01, 0.35, alpha);
    FragColor = vec4(color, alpha);
}
