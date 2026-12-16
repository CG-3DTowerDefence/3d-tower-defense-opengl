#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColor;
layout(location = 2) in vec3 aNormal;
layout(location = 5) in vec2 aUv;
layout(location = 8) in vec4 aTangent;

uniform mat4 uViewProjection;
uniform mat4 uUnjitteredViewProj;
uniform mat4 uPrevViewProj;
uniform mat4 uModel;
uniform float uAnimationTime = 0.0;
uniform float uPrevAnimationTime = 0.0;
uniform vec4 uBoardBoundsMinMax = vec4(-6.5, -4.0, 6.5, 4.0);
uniform vec4 uColorTint = vec4(1.0);
uniform int uWaterStyle = 0;

out vec3 vWorldPosition;
out vec2 vBaseWorldXZ;
out vec3 vNormal;
out vec4 vCurrClip;
out vec4 vPrevClip;
out vec4 vColorTint;
out float vWaveHeight;
out float vWaveCrest;

const float kTwoPi = 6.28318530718;
const float kMaxWaveAmp = 0.152;
const float kMaxTerraceAmp = 0.008;

float BoardBoxSdf(vec2 p, vec4 boundsMinMax) {
    vec2 bMin = boundsMinMax.xy;
    vec2 bMax = boundsMinMax.zw;
    vec2 center = 0.5 * (bMin + bMax);
    vec2 halfExt = 0.5 * (bMax - bMin);
    vec2 q = abs(p - center) - halfExt;
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0);
}

void AccumulateGerstnerWave(vec2 xz, float t, float ampScale,
                            vec2 dir, float wavelength, float amp, float steepness, float speed,
                            inout vec3 disp, inout vec3 tangent, inout vec3 binormal) {
    float k = kTwoPi / wavelength;
    float a = amp * ampScale;
    float s = steepness * ampScale;
    float phase = dot(dir, xz) * k - speed * t;
    float c = cos(phase);
    float sn = sin(phase);

    float horiz = s / k;
    disp.x += dir.x * horiz * c;
    disp.z += dir.y * horiz * c;
    disp.y += a * sn;

    float kA = k * a;
    tangent.x -= dir.x * dir.x * s * sn;
    tangent.y += dir.x * kA * c;
    tangent.z -= dir.x * dir.y * s * sn;

    binormal.x -= dir.x * dir.y * s * sn;
    binormal.y += dir.y * kA * c;
    binormal.z -= dir.y * dir.y * s * sn;
}

void EvaluateGerstnerOcean(vec2 xz, float t, float ampScale,
                           out vec3 disp, out vec3 normal) {
    disp = vec3(0.0);
    vec3 tangent = vec3(1.0, 0.0, 0.0);
    vec3 binormal = vec3(0.0, 0.0, 1.0);

    // 4-directional non-harmonic Gerstner swells (sum A = 0.152, sum steepness = 0.34 < 1.0).
    // Evaluated strictly in world XZ so adjacent 32x32 tiles align seamlessly along shared edges.
    AccumulateGerstnerWave(xz, t, ampScale, normalize(vec2( 0.72,  0.69)), 15.5, 0.068, 0.10, 1.25, disp, tangent, binormal);
    AccumulateGerstnerWave(xz, t, ampScale, normalize(vec2(-0.62,  0.78)), 10.2, 0.044, 0.09, 1.62, disp, tangent, binormal);
    AccumulateGerstnerWave(xz, t, ampScale, normalize(vec2( 0.94, -0.34)),  5.8, 0.025, 0.08, 2.18, disp, tangent, binormal);
    AccumulateGerstnerWave(xz, t, ampScale, normalize(vec2(-0.28, -0.96)),  3.7, 0.015, 0.07, 2.75, disp, tangent, binormal);

    vec3 n = cross(binormal, tangent);
    float nLen2 = dot(n, n);
    normal = nLen2 > 1e-10 ? (n * inversesqrt(nLen2)) : vec3(0.0, 1.0, 0.0);
}

void EvaluateTerraceMirror(vec2 xz, float t, out vec3 disp, out vec3 normal) {
    // Ultra-calm mirror paddy ripples strictly bounded within +/-0.008m (sum A = 0.0050m).
    const vec2 d0 = vec2( 0.819152,  0.573576);
    const vec2 d1 = vec2(-0.469472,  0.882948);
    const vec2 d2 = vec2( 0.927184, -0.374607);

    float k0 = kTwoPi / 6.2;
    float k1 = kTwoPi / 3.9;
    float k2 = kTwoPi / 2.5;

    float p0 = dot(d0, xz) * k0 - 0.36 * t;
    float p1 = dot(d1, xz) * k1 - 0.48 * t;
    float p2 = dot(d2, xz) * k2 - 0.62 * t;

    float a0 = 0.0023;
    float a1 = 0.0017;
    float a2 = 0.0010;

    float h = a0 * sin(p0) + a1 * sin(p1) + a2 * sin(p2);
    vec2 grad = d0 * (k0 * a0 * cos(p0))
              + d1 * (k1 * a1 * cos(p1))
              + d2 * (k2 * a2 * cos(p2));

    disp = vec3(0.0, h, 0.0);
    normal = normalize(vec3(-grad.x, 1.0, -grad.y));
}

void main() {
    vec4 baseWorld = uModel * vec4(aPosition, 1.0);
    vec3 currDisp;
    vec3 currNormal;
    vec3 prevDisp;
    vec3 unusedPrevNormal;

    if (uWaterStyle == 2) {
        // Frozen cracked black-ice mirror lake: strictly zero vertex wave displacement for razor-flat reflections.
        currDisp = vec3(0.0);
        prevDisp = vec3(0.0);
        currNormal = vec3(0.0, 1.0, 0.0);
    } else if (uWaterStyle == 1) {
        EvaluateTerraceMirror(baseWorld.xz, uAnimationTime, currDisp, currNormal);
        EvaluateTerraceMirror(baseWorld.xz, uPrevAnimationTime, prevDisp, unusedPrevNormal);
    } else {
        float boardSdf = BoardBoxSdf(baseWorld.xz, uBoardBoundsMinMax);
        // Gently damp wave amplitude near/under the board perimeter so crests never clip terrain underside (-0.39) or SWE water.
        float ampScale = mix(0.32, 1.0, smoothstep(-0.8, 2.4, boardSdf));
        EvaluateGerstnerOcean(baseWorld.xz, uAnimationTime, ampScale, currDisp, currNormal);
        EvaluateGerstnerOcean(baseWorld.xz, uPrevAnimationTime, ampScale, prevDisp, unusedPrevNormal);
    }

    vec4 world = vec4(baseWorld.xyz + currDisp, 1.0);
    vec4 prevWorld = vec4(baseWorld.xyz + prevDisp, 1.0);

    gl_Position = uViewProjection * world;
    vCurrClip = uUnjitteredViewProj * world;
    vPrevClip = uPrevViewProj * prevWorld;
    vWorldPosition = world.xyz;
    vBaseWorldXZ = baseWorld.xz;
    vNormal = currNormal;
    vColorTint = uColorTint;

    if (uWaterStyle == 2) {
        vWaveHeight = 0.0;
        vWaveCrest = 0.0;
    } else if (uWaterStyle == 1) {
        vWaveHeight = clamp(currDisp.y / kMaxTerraceAmp, -1.0, 1.0);
        vWaveCrest = 0.0;
    } else {
        float normHeight = clamp(currDisp.y / kMaxWaveAmp, -1.0, 1.0);
        float slope = length(currNormal.xz);
        vWaveHeight = normHeight;
        vWaveCrest = clamp(smoothstep(0.16, 0.92, normHeight) * 0.68 + smoothstep(0.05, 0.22, slope) * 0.52, 0.0, 1.0);
    }
}
