#version 450 core

in vec3 vColor;

uniform vec3 uTint;
uniform float uAlpha;

out vec4 FragColor;

void main() {
    FragColor = vec4(vColor * uTint, uAlpha);
}
