layout(std140, binding = 0) uniform CloudShadowBounds {
    vec2 uCloudShadowMin;
    vec2 uCloudShadowSize;
};
const float kCloudKmPerWorldUnit = 0.32;
