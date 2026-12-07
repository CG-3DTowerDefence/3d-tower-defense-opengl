#version 450 core

#include "atmosphere_common.glsl"

layout(early_fragment_tests) in;

in vec3 vRay;
out vec4 FragColor;

layout(binding = 4) uniform samplerCube uSkybox;
layout(binding = 5) uniform sampler2D uSkyViewLut;

uniform vec3 uSkyTint;
uniform int uUseAtmosphere;
uniform vec3 uSunDirection;
uniform vec3 uSunDiskColor;
uniform float uSunDiskIntensity;

void main() {
    vec3 dir = normalize(vRay);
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
