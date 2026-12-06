#version 450 core

in vec2 vUV;
out vec4 FragColor;
layout(binding = 4) uniform samplerCube uSkybox;
uniform mat4 uInverseViewProjection;
uniform vec3 uEye;
uniform vec3 uSkyTint;

void main() {
    vec4 world = uInverseViewProjection * vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec3 ray = normalize(world.xyz - uEye * world.w);
    FragColor = vec4(textureLod(uSkybox, ray, 0.0).rgb * uSkyTint, 1.0);
}
