#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColor;
layout(location = 5) in vec2 aUv;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform float uAnimationTime = 0.0;
uniform int uIsLeafPart = 1;

out vec2 vUv;

vec3 EvaluateFoliageWind(vec3 baseWorld, vec3 localPos, vec2 uv, vec3 vtxColor, float t, int isLeafPart) {
    if (isLeafPart == 0) {
        return vec3(0.0);
    }
    float tipWeight = clamp(uv.y * 0.72 + abs(uv.x - 0.5) * 0.56, 0.0, 1.0);
    float heightWeight = smoothstep(0.55, 3.6, localPos.y);
    float crownWeight = clamp(dot(vtxColor, vec3(0.50, 0.35, 0.15)), 0.35, 1.15);

    const vec2 windDir = vec2(0.8412, 0.5407);
    const vec2 windPerp = vec2(-0.5407, 0.8412);

    float macroPhase = t * 1.12 + dot(baseWorld.xz, vec2(0.42, 0.31)) + baseWorld.y * 0.24;
    float gust = 0.65 + 0.35 * sin(t * 0.41 + dot(baseWorld.xz, vec2(0.17, -0.21)));
    float macroSway = (sin(macroPhase) * 0.68 + sin(macroPhase * 1.73 + 1.1) * 0.32) * gust;

    float flutterPhase = t * 3.05 + dot(baseWorld, vec3(2.65, 1.85, 2.25));
    float flutter = sin(flutterPhase) * 0.56 + cos(flutterPhase * 1.61 + 0.72) * 0.44;

    float canopyAmp = (0.044 * heightWeight) * (0.45 + 0.55 * crownWeight);
    float tipAmp = (0.022 * tipWeight) * (0.48 + 0.52 * heightWeight);

    return vec3(
        windDir.x * (macroSway * canopyAmp) + windPerp.x * (flutter * tipAmp),
        sin(macroPhase * 1.31 + 0.48) * 0.28 * canopyAmp + flutter * 0.42 * tipAmp,
        windDir.y * (macroSway * canopyAmp) + windPerp.y * (flutter * tipAmp)
    );
}

void main() {
    vec4 baseWorld = uModel * vec4(aPosition, 1.0);
    vec3 disp = EvaluateFoliageWind(baseWorld.xyz, aPosition, aUv, aColor, uAnimationTime, uIsLeafPart);
    gl_Position = uViewProjection * vec4(baseWorld.xyz + disp, 1.0);
    vUv = aUv;
}
