#version 450 core

in vec2 vUv;

uniform vec4 uBaseColorFactor = vec4(1.0);
uniform float uAlphaCutoff = -1.0;

layout(binding = 7) uniform sampler2D uBaseColor;

void main() {
    if (uAlphaCutoff > 0.0) {
        float alpha = texture(uBaseColor, vUv).a * uBaseColorFactor.a;
        if (alpha < uAlphaCutoff) {
            discard;
        }
    }
}
