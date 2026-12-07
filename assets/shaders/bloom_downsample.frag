#version 450 core

layout(binding = 0) uniform sampler2D uSource;
uniform bool uFirst;
uniform float uThreshold;
uniform float uKnee;
in vec2 vUV;
out vec3 OutBloom;

vec3 ReadTap(vec2 uv) {
    vec3 color = max(texture(uSource, uv).rgb, 0.0);
    if (uFirst) {
        float brightness = max(color.r, max(color.g, color.b));
        float soft = clamp(brightness - uThreshold + uKnee, 0.0, 2.0 * uKnee);
        soft = soft * soft / max(4.0 * uKnee, 1e-5);
        color *= max(brightness - uThreshold, soft) / max(brightness, 1e-5);
    }
    return color;
}

void AddGroup(inout vec3 sum, inout float weightSum, vec3 group, float weight) {
    if (uFirst) {
        float luma = dot(group, vec3(0.2126, 0.7152, 0.0722));
        weight /= 1.0 + luma;
    }
    sum += group * weight;
    weightSum += weight;
}

void main() {
    vec2 texel = 1.0 / vec2(textureSize(uSource, 0));
    vec3 a = ReadTap(vUV + texel * vec2(-2,  2));
    vec3 b = ReadTap(vUV + texel * vec2( 0,  2));
    vec3 c = ReadTap(vUV + texel * vec2( 2,  2));
    vec3 d = ReadTap(vUV + texel * vec2(-2,  0));
    vec3 e = ReadTap(vUV);
    vec3 f = ReadTap(vUV + texel * vec2( 2,  0));
    vec3 g = ReadTap(vUV + texel * vec2(-2, -2));
    vec3 h = ReadTap(vUV + texel * vec2( 0, -2));
    vec3 i = ReadTap(vUV + texel * vec2( 2, -2));
    vec3 j = ReadTap(vUV + texel * vec2(-1,  1));
    vec3 k = ReadTap(vUV + texel * vec2( 1,  1));
    vec3 l = ReadTap(vUV + texel * vec2(-1, -1));
    vec3 m = ReadTap(vUV + texel * vec2( 1, -1));

    // Five overlapping 2x2 groups yield the 13-tap downsample kernel.
    // Only the first level uses Karis weighting, while preserving flat-field energy.
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    AddGroup(sum, weights, (j + k + l + m) * 0.25, 0.50);
    AddGroup(sum, weights, (a + b + d + e) * 0.25, 0.125);
    AddGroup(sum, weights, (b + c + e + f) * 0.25, 0.125);
    AddGroup(sum, weights, (d + e + g + h) * 0.25, 0.125);
    AddGroup(sum, weights, (e + f + h + i) * 0.25, 0.125);
    OutBloom = sum / weights;
}
