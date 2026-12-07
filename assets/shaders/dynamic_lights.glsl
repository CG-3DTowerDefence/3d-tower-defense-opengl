struct DynamicLight {
    vec4 positionRadius;
    vec4 colorIntensity;
    vec4 directionOuter;
    vec4 coneType;
};

layout(std430, binding = 0) readonly buffer DynamicLights {
    DynamicLight lights[];
};
uniform int uLightCount;
