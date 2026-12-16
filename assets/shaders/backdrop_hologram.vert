#version 450 core

// Matches StaticMesh VAO attribute layout (0=pos, 2=normal, 5=uv, 8=tangent).
layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec3 aNormal;
layout(location = 5) in vec2 aUv;
layout(location = 8) in vec4 aTangent;

uniform mat4 uViewProjection;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform float uAnimationTime = 0.0;
uniform int uHoloStyle = 0;   // 0 = holo_ring, 1 = glass_curtain
uniform int uHoloSubKind = 0; // 0 = orbital ring, 1 = floating RHINE LAB data screen
uniform int uPartIndex = 0;
uniform float uPulsePhase = 0.0;

out vec3 vWorldPosition;
out vec3 vLocalPosition;
out vec3 vWorldNormal;
out vec2 vUv;
out vec4 vWorldTangent;

void main() {
    vec3 localPos = aPosition;
    vec3 localNormal = aNormal;
    vec3 localTangent = aTangent.xyz;

    // Smooth steady uniform orbital precession around local Y axis for suspended holo rings.
    // Strictly driven by uAnimationTime (Environment::AnimationTime) -> exact zero drift on Space pause.
    if (uHoloStyle == 0 && uHoloSubKind == 0) {
        float omega = (uPartIndex == 0) ? 0.105 : ((uPartIndex == 1) ? -0.165 : 0.235);
        float angle = uAnimationTime * omega + uPulsePhase * 0.35;
        float ca = cos(angle);
        float sa = sin(angle);
        mat2 rotY = mat2(ca, sa, -sa, ca);
        localPos.xz = rotY * localPos.xz;
        localNormal.xz = rotY * localNormal.xz;
        localTangent.xz = rotY * localTangent.xz;
    }

    vec4 world = uModel * vec4(localPos, 1.0);
    vWorldPosition = world.xyz;
    vLocalPosition = localPos;

    vec3 n = uNormalMatrix * localNormal;
    float nLen = length(n);
    vWorldNormal = nLen > 1e-5 ? (n / nLen) : vec3(0.0, 1.0, 0.0);

    vec3 t = uNormalMatrix * localTangent;
    float tLen = length(t);
    vWorldTangent = vec4(tLen > 1e-5 ? (t / tLen) : vec3(1.0, 0.0, 0.0), aTangent.w);

    vUv = aUv;
    gl_Position = uViewProjection * world;
}
