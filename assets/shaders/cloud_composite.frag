#version 450 core
layout(early_fragment_tests) in;
in vec2 vUV;
out vec4 FragColor;
layout(binding = 0) uniform sampler2D uCloudResult;
uniform bool uPreview;
void main() {
    if (uPreview) {
        float t = texture(uCloudResult, vUV).r;
        FragColor = vec4(vec3(t), 1.0);
    } else {
        FragColor = texture(uCloudResult, vUV);
    }
}
