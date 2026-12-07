#version 450 core

layout(binding = 0) uniform sampler2D uSource;
uniform float uRadius;
in vec2 vUV;
out vec3 OutBloom;

void main() {
    vec2 offset = uRadius / vec2(textureSize(uSource, 0));
    vec3 sum = vec3(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float weight = float((2 - abs(x)) * (2 - abs(y)));
            sum += texture(uSource, vUV + vec2(x, y) * offset).rgb * weight;
        }
    }
    OutBloom = sum * (1.0 / 16.0);
}
