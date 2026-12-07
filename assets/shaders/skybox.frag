#version 450 core

layout(early_fragment_tests) in;

in vec3 vRay;
out vec4 FragColor;
layout(binding = 4) uniform samplerCube uSkybox;
uniform vec3 uSkyTint;

void main() {
    FragColor = vec4(textureLod(uSkybox, normalize(vRay), 0.0).rgb * uSkyTint, 1.0);
}
