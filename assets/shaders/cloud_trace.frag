#version 450 core
#include "atmosphere_common.glsl"
#include "cloud_density.glsl"

in vec2 vUV;
out vec4 FragColor;
layout(binding = 2) uniform sampler2D uHistory;
layout(binding = 3) uniform sampler2D uCloudTransmittance;
layout(binding = 4) uniform sampler2D uCloudSkyView;
uniform mat4 uInvViewProj;
uniform mat4 uPrevViewProj;
uniform vec3 uCloudSunDirection;
uniform vec3 uCloudSunRadiance;
uniform vec3 uCloudAmbient;
uniform float uSilver;
uniform int uBayerFrame;
uniform int uStepCount;
uniform bool uHistoryValid;
uniform bool uPhysicalSky;

float ShellExit(vec3 eye, vec3 ray, float radius) {
    float b = dot(eye, ray);
    float c = (length(eye) - radius) * (length(eye) + radius);
    return -b + sqrt(max(0.0, b * b - c));
}

vec4 TraceCloud(vec3 ray, float jitter) {
    vec3 eye = vec3(0.0, kBottomRadius + 0.1, 0.0);
    if (ray.y < -0.006 || uCloudLayer.z <= 0.001) return vec4(0);
    float inner = kBottomRadius + uCloudLayer.x;
    float start = ShellExit(eye, ray, inner);
    float end = ShellExit(eye, ray, inner + uCloudLayer.y);
    float stride = (end - start) / float(uStepCount);
    float phaseCos = dot(ray, uCloudSunDirection);
    float phase = 0.32 * MiePhase(phaseCos, 0.80) * uSilver + 0.68 * MiePhase(phaseCos, -0.30);
    vec3 zenith = uPhysicalSky ? texture(uCloudSkyView, DirToSkyViewUv(vec3(0,1,0))).rgb : uCloudAmbient;
    vec3 horizon = uPhysicalSky ? texture(uCloudSkyView, DirToSkyViewUv(normalize(vec3(ray.x, 0.04, ray.z)))).rgb
                                : uCloudAmbient;
    vec3 aerial = uPhysicalSky ? texture(uCloudSkyView, DirToSkyViewUv(ray)).rgb : uCloudAmbient;
    vec3 horizonSun = uPhysicalSky ? texture(uCloudTransmittance,
        TransmittanceLutUv(kBottomRadius + 0.10, uCloudSunDirection.y)).rgb : vec3(1);
    float sunset = 1.0 - smoothstep(0.08, 0.45, uCloudSunDirection.y);
    // The low cloud layer sees a longer near-surface air path at grazing sun angles.
    vec3 grazingTint = clamp(horizonSun / max(horizonSun.r, 0.001), vec3(0), vec3(1));
    vec3 color = vec3(0);
    float t = 1.0;
    for (int i = 0; i < uStepCount && t > 0.015; ++i) {
        float distanceKm = start + (float(i) + jitter) * stride;
        vec3 p = eye + ray * distanceKm;
        float radius = length(p);
        float h = radius - inner;
        float density = CloudDensity(p, h);
        if (density < 0.001) continue;

        float lightTau = 0.0;
        for (int j = 1; j <= 4; ++j) {
            vec3 lightPoint = p + uCloudSunDirection * (float(j) * 0.32);
            lightTau += CloudDensity(lightPoint, length(lightPoint) - inner) * 0.32;
        }
        vec3 sunAtAltitude = uPhysicalSky ? texture(uCloudTransmittance,
            TransmittanceLutUv(radius, dot(p / radius, uCloudSunDirection))).rgb : vec3(1);
        vec3 sunColor = mix(sunAtAltitude, horizonSun, 0.72 * sunset);
        sunColor *= mix(vec3(1), grazingTint * grazingTint, sunset);
        vec3 direct = uCloudSunRadiance * sunColor * smoothstep(-0.035, 0.06, uCloudSunDirection.y);
        float powder = 1.0 - exp(-2.0 * (lightTau + 0.13 * density));
        vec3 ambient = mix(horizon, zenith, smoothstep(0.0, uCloudLayer.y, h));
        vec3 light = ambient * (0.23 + 0.37 * exp(-0.9 * lightTau)) * mix(1.0, 0.65, sunset) +
                     direct * (min(phase * 4.6, 2.1) + 0.045) *
                     (exp(-lightTau) + 0.31 * powder * exp(-0.36 * lightTau));
        float opacity = 1.0 - exp(-density * stride);
        float air = 1.0 - exp(-distanceKm * 0.018);
        color += t * opacity * mix(light, aerial, air * 0.88);
        t *= 1.0 - opacity;
    }
    float horizonMask = smoothstep(-0.006, 0.065, ray.y);
    return vec4(color, 1.0 - t) * horizonMask;
}

void main() {
    vec4 ws = uInvViewProj * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec4 center = uInvViewProj * vec4(vUV * 2.0 - 1.0, -1.0, 1.0);
    vec3 ray = normalize(ws.xyz / ws.w - center.xyz / center.w);
    vec4 previous = uPrevViewProj * vec4(ray, 0);
    vec2 historyUv = previous.xy / max(previous.w, 0.0001) * 0.5 + 0.5;
    bool valid = uHistoryValid && previous.w > 0.0 &&
                 all(greaterThanEqual(historyUv, vec2(0))) && all(lessThanEqual(historyUv, vec2(1)));
    const int bayer[16] = int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
    ivec2 pixel = ivec2(gl_FragCoord.xy) & 3;
    int tile = bayer[pixel.y * 4 + pixel.x];
    if (valid && tile != uBayerFrame) {
        FragColor = texture(uHistory, historyUv);
        return;
    }
    vec3 skyDir = normalize(ray + vec3(0.0, 0.36, 0.0));
    vec4 current = TraceCloud(skyDir, 0.50);
    FragColor = valid ? mix(texture(uHistory, historyUv), current, 0.72) : current;
}
