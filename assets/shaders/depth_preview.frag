#version 450 core

layout(binding = 0) uniform sampler2D uDepth;
uniform vec3 uProjectionAndRange;

in vec2 vUV;
out vec4 FragColor;

void main() {
    float depth = texture(uDepth, vUV).r;
    float ndcDepth = depth * 2.0 - 1.0;
    float distance = uProjectionAndRange.y / (ndcDepth + uProjectionAndRange.x);
    float value = 1.0 - clamp(distance / uProjectionAndRange.z, 0.0, 1.0);
    FragColor = vec4(vec3(value), 1.0);
}
