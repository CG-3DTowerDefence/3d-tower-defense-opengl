#version 450 core

layout(binding = 1) uniform sampler2D uFont;
in vec2 vUv;
in vec4 vColor;
out vec4 FragColor;

void main() {
    float coverage = vUv.x < 0.0 ? 1.0 : texture(uFont, vUv).r;
    FragColor = vec4(vColor.rgb, vColor.a * coverage);
}
