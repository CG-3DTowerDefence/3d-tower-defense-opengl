#version 450 core

#include "atmosphere_common.glsl"

layout(early_fragment_tests) in;

in vec3 vRay;
out vec4 FragColor;

layout(binding = 4) uniform samplerCube uSkybox;
layout(binding = 5) uniform sampler2D uSkyViewLut;

uniform vec3 uSkyTint;
uniform int uUseAtmosphere;
uniform int uSpaceSky;
uniform vec3 uSunDirection;
uniform vec3 uSunDiskColor;
uniform float uSunDiskIntensity;

float SpaceHash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.53);
    return fract(p.x * p.y);
}

vec2 SpaceHash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

vec2 SpaceOctUv(vec3 d) {
    vec3 n = d / max(abs(d.x) + abs(d.y) + abs(d.z), 1e-5);
    vec2 uv = n.xy;
    if (n.z < 0.0) {
        vec2 sgn = vec2(uv.x >= 0.0 ? 1.0 : -1.0, uv.y >= 0.0 ? 1.0 : -1.0);
        uv = (1.0 - abs(uv.yx)) * sgn;
    }
    return uv;
}

vec3 SpaceStarLayer(vec2 uv, float scale, float density, float crossChance) {
    vec2 gv = fract(uv * scale) - 0.5;
    vec2 id = floor(uv * scale);
    vec2 rnd = SpaceHash22(id);
    if (rnd.x > density) {
        return vec3(0.0);
    }
    vec2 offs = (rnd - 0.5) * 0.68;
    vec2 delta = gv - offs;
    float d = length(delta);
    float seed = SpaceHash21(id + 17.3);
    float radius = mix(0.014, 0.038, seed);
    float core = smoothstep(radius, 0.0, d);
    float star = core * core * mix(0.45, 1.25, seed * seed);

    // Multi-spectral deep-space stars: crisp blue-white, warm amber-gold, pale rose-red.
    float hue = SpaceHash21(id + 61.7);
    vec3 col = vec3(0.82, 0.90, 1.00);
    if (hue < 0.28) {
        col = vec3(1.00, 0.84, 0.56); // Warm gold
    } else if (hue < 0.42) {
        col = vec3(1.00, 0.62, 0.54); // Pale crimson-amber
    } else if (hue < 0.72) {
        col = vec3(0.66, 0.84, 1.00); // Ice-azure
    }

    if (seed > (1.0 - crossChance)) {
        float spH = exp(-abs(delta.y) * 145.0) * exp(-abs(delta.x) * 20.0);
        float spV = exp(-abs(delta.x) * 145.0) * exp(-abs(delta.y) * 20.0);
        star += (spH + spV) * 0.72 + exp(-d * 28.0) * 0.14;
    }
    return col * star;
}

void main() {
    vec3 dir = normalize(vRay);
    if (uSpaceSky != 0) {
        // Pitch-black outer-space vacuum backdrop for Rhine Lab Lonetrail orbital station.
        // Strictly deterministic & static so Space-pause diff stays exact zero and TAA stays razor-sharp.
        float upFade = smoothstep(-0.20, 0.65, dir.y);
        vec3 deepVoid = mix(vec3(0.0008, 0.0012, 0.0032), vec3(0.0004, 0.0006, 0.0018), upFade);

        // Very faint distant cosmic dust ribbon sweeping high across the panoramic horizon (85%+ pure black!).
        vec2 octUv = SpaceOctUv(dir);
        float bandCoord = dir.y * 0.85 + dir.x * 0.38 - 0.16;
        float bandEnv = exp(-bandCoord * bandCoord * 24.0) * smoothstep(-0.08, 0.14, dir.y);
        float dustWave = 0.5 + 0.5 * sin(dir.x * 7.0 + dir.z * 5.0) * cos(dir.y * 9.0 - dir.x * 4.0);
        vec3 faintNebula = mix(vec3(0.006, 0.014, 0.036), vec3(0.024, 0.009, 0.011), smoothstep(0.35, 0.85, dustWave));
        vec3 sky = deepVoid + faintNebula * (bandEnv * 0.40);

        // Sparse crisp multi-scale starfield (zero time drift).
        sky += SpaceStarLayer(octUv + vec2(1.7, -2.3), 46.0, 0.22, 0.00) * 0.55;
        sky += SpaceStarLayer(octUv - vec2(4.1,  3.5), 26.0, 0.14, 0.06) * 0.92;
        sky += SpaceStarLayer(octUv + vec2(6.8,  5.2), 14.0, 0.06, 0.24) * 1.18;

        // Subtle razor-sharp orbital sun pinpoint (no foggy daytime halo).
        if (uSunDiskIntensity > 0.001) {
            vec3 sunDir = normalize(uSunDirection);
            float cosAngle = dot(dir, sunDir);
            float disk = smoothstep(cos(0.0125), cos(0.0075), cosAngle);
            float glint = pow(max(cosAngle, 0.0), 1200.0) * 0.35;
            sky += vec3(1.00, 0.95, 0.86) * (disk * 4.5 + glint);
        }

        FragColor = vec4(sky, 1.0);
        return;
    }

    if (uUseAtmosphere == 0) {
        FragColor = vec4(textureLod(uSkybox, dir, 0.0).rgb * uSkyTint, 1.0);
        return;
    }

    // Shift virtual horizon downward slightly so the elevated RTS diorama camera
    // frames the physical Rayleigh sky, Mie sunset horizon glow, and sun disk behind the board.
    vec3 skyDir = normalize(vec3(dir.x, dir.y + 0.36, dir.z));
    vec2 skyUv = DirToSkyViewUv(skyDir);
    vec3 sky = max(textureLod(uSkyViewLut, skyUv, 0.0).rgb, vec3(0.0));

    // Add physical sun disk attenuated by atmospheric transmittance and horizon clip.
    if (uSunDiskIntensity > 0.001 && skyDir.y > -0.02) {
        vec3 sunDir = normalize(uSunDirection);
        float cosAngle = dot(skyDir, sunDir);
        float disk = smoothstep(cos(0.0155), cos(0.0092), cosAngle);
        float halo = pow(max(cosAngle, 0.0), 420.0) * 0.25;
        float horizonMask = smoothstep(-0.015, 0.015, skyDir.y);
        sky += uSunDiskColor * (disk * uSunDiskIntensity + halo * uSunDiskIntensity * 0.35) * horizonMask;
    }

    FragColor = vec4(sky, 1.0);
}
