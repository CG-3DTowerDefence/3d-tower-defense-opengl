#version 450 core

#include "pbr.glsl"

in vec3 vColor;
in vec3 vNormal;
in vec3 vWorldPosition;
in vec4 vTangent;
in vec4 vBaseMrUv;
in vec4 vNormalAoUv;
in vec2 vEmissiveUv;
in float vAlpha;

uniform vec4 uTint;
uniform int uLit;
uniform int uDarkness;
uniform float uEmission;
uniform float uHitFlash;
uniform float uLighten;
uniform vec4 uResonance; // Opacity, suppression, animation time and spread progress.
uniform int uFrostSurface;
uniform int uStormAtmosphere;
uniform vec3 uEye;
uniform vec3 uGrid; // World origin X/Z and reciprocal tile width.
uniform vec3 uLightDirection;
uniform bool uShadows;
uniform bool uUseCascades;
uniform bool uVisualizeCascades;
uniform mat4 uView;
uniform mat4 uShadowMatrices[4];
uniform vec4 uShadowMetrics[4]; // Orthographic width, height and depth span, in world units.
uniform vec4 uCascadeSplits;
uniform float uShadowNear;
uniform float uCascadeBlend;
uniform float uShadowResolution;
uniform vec4 uShadowFilter; // Constant bias, slope bias, PCF radius, tan(light angular radius).
uniform float uMaxFilterRadius;
uniform int uFilterMode; // Hard, PCF 3x3, PCF 5x5, PCSS.
layout(binding = 0) uniform sampler2D uTerrain;
layout(binding = 2) uniform sampler2D uShadowDepth;
layout(binding = 3) uniform sampler2DArray uCascadeDepth;
layout(binding = 4) uniform samplerCube uIrradiance;
layout(binding = 5) uniform samplerCube uPrefiltered;
layout(binding = 6) uniform sampler2D uBrdfLut;
layout(binding = 7) uniform sampler2D uBaseColor;
layout(binding = 8) uniform sampler2D uMetallicRoughness;
layout(binding = 9) uniform sampler2D uNormal;
layout(binding = 10) uniform sampler2D uOcclusion;
layout(binding = 11) uniform sampler2D uEmissive;

uniform bool uPbr;
uniform int uPbrDebugView;
uniform vec4 uBaseColorFactor = vec4(1.0);
uniform vec4 uMaterialFactors; // Metallic, roughness, normal scale, AO strength.
uniform vec3 uEmissiveFactor;
uniform bool uHasEmissiveTexture;
uniform float uAlphaCutoff;
uniform bool uIblDiffuse;
uniform bool uIblSpecular;
uniform vec3 uSunRadiance;
uniform vec3 uEnvironmentRadiance;
uniform float uNormalStrength;

out vec4 FragColor;

const vec2 poisson[16] = vec2[16](
    vec2(0.0000, 0.0000),
    vec2(0.6779, 0.0047),
    vec2(-0.6517, 0.0340),
    vec2(0.2489, 0.5636),
    vec2(0.1532, -0.6451),
    vec2(-0.3046, 0.5416),
    vec2(-0.3767, -0.5179),
    vec2(0.3971, -0.3105),
    vec2(0.6985, 0.4201),
    vec2(0.7514, -0.4335),
    vec2(-0.1501, -0.8411),
    vec2(-0.6805, -0.3379),
    vec2(-0.6587, 0.4406),
    vec2(-0.1275, 0.8373),
    vec2(0.3919, 0.2324),
    vec2(-0.3216, -0.1430)
);

struct ShadowReceiver {
    vec3 coord;
    vec2 gradient;
    vec3 extent;
    int layer;
    float bias;
};

float CasterDepth(vec2 uv, int layer) {
    if (uUseCascades) {
        return textureLod(uCascadeDepth, vec3(uv, layer), 0.0).r;
    }
    return textureLod(uShadowDepth, uv, 0.0).r;
}

float PlaneDepthOffset(ShadowReceiver receiver, vec2 uv) {
    // GL_NEAREST samples the selected texel center.
    vec2 center = (floor(uv * uShadowResolution) + 0.5) / uShadowResolution;
    return dot(receiver.gradient, center - receiver.coord.xy);
}

float ShadowTap(ShadowReceiver receiver, vec2 uv) {
    float depth = receiver.coord.z + PlaneDepthOffset(receiver, uv) - receiver.bias;
    return step(min(depth, 1.0), CasterDepth(uv, receiver.layer));
}

float GridPcf(ShadowReceiver receiver, vec2 radiusUv) {
    vec2 spacing = radiusUv / float(uFilterMode);
    float lit = 0.0;
    for (int y = -uFilterMode; y <= uFilterMode; ++y) {
        for (int x = -uFilterMode; x <= uFilterMode; ++x) {
            lit += ShadowTap(receiver, receiver.coord.xy + vec2(x, y) * spacing);
        }
    }
    float width = float(2 * uFilterMode + 1);
    return lit / (width * width);
}

float Pcss(ShadowReceiver receiver) {
    // Interleaved Gradient Noise (Jorge Jimenez, SIGGRAPH 2014).
    // No frame index here, so a stationary pixel does not flicker.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float angle = 6.28318530718 * noise;
    mat2 rotation = mat2(cos(angle), sin(angle), -sin(angle), cos(angle));

    float worldTexel = max(receiver.extent.x, receiver.extent.y) / uShadowResolution;
    float lightSize = uShadowFilter.w;
    float distanceFromNear = receiver.coord.z * receiver.extent.z;
    float searchRadius = clamp(distanceFromNear * lightSize, worldTexel, max(worldTexel, uMaxFilterRadius));
    vec2 searchUv = searchRadius / receiver.extent.xy;
    float blockerDepth = 0.0;
    int blockers = 0;
    for (int i = 0; i < poisson.length(); ++i) {
        vec2 uv = receiver.coord.xy + (rotation * poisson[i]) * searchUv;
        float sampleDepth = CasterDepth(uv, receiver.layer);
        // Compare on the plane at this tap, then express the blocker depth
        // relative to the receiver at the center before taking the average.
        float relativeDepth = sampleDepth - PlaneDepthOffset(receiver, uv);
        if (sampleDepth < 1.0 && relativeDepth < receiver.coord.z - receiver.bias) {
            blockerDepth += relativeDepth;
            ++blockers;
        }
    }
    if (blockers == 0) {
        return 1.0;
    }

    float meanBlocker = blockerDepth / float(blockers);
    float separation = (receiver.coord.z - meanBlocker) * receiver.extent.z;
    // An orthographic directional light has angular size. Multiply the
    // world-space separation by tan(angular radius), with no perspective division.
    float penumbra = clamp(separation * lightSize, 0.0, uMaxFilterRadius);
    vec2 filterUv = penumbra / receiver.extent.xy;
    float lit = 0.0;
    for (int i = 0; i < poisson.length(); ++i) {
        lit += ShadowTap(receiver, receiver.coord.xy + (rotation * poisson[i]) * filterUv);
    }
    return lit / float(poisson.length());
}

float LayerVisibility(int layer, vec3 dxWorld, vec3 dyWorld, float worldBias) {
    mat4 matrix = uShadowMatrices[layer];
    vec3 coord = (matrix * vec4(vWorldPosition, 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(coord, vec3(0.0))) || any(greaterThan(coord, vec3(1.0)))) {
        return 1.0;
    }
    // Derivatives were taken before selecting a cascade, so adjacent pixels
    // choosing different layers still compare the correct receiver plane.
    vec3 extent = uShadowMetrics[layer].xyz;
    vec3 plane = cross((matrix * vec4(dxWorld, 0.0)).xyz, (matrix * vec4(dyWorld, 0.0)).xyz);
    vec2 gradient = vec2(0.0);
    if (abs(plane.z) > length(plane) * 0.0001) {
        vec2 units = uUseCascades ? vec2(extent.z) / extent.xy : vec2(1.0);
        gradient = clamp((-plane.xy / plane.z) * units, vec2(-12.0), vec2(12.0)) / units;
    }
    ShadowReceiver receiver = ShadowReceiver(coord, gradient, extent, layer, worldBias / extent.z);
    if (uFilterMode == 0) {
        return ShadowTap(receiver, coord.xy);
    }
    if (uFilterMode == 3) {
        return Pcss(receiver);
    }
    // Single keeps the 2A texel control. Cascades share one world-space radius.
    vec2 radiusUv = uUseCascades ? uShadowFilter.z / extent.xy
                                 : vec2(uShadowFilter.z / uShadowResolution);
    return GridPcf(receiver, radiusUv);
}

int CascadeForDepth(float depth) {
    return int(depth > uCascadeSplits.x) + int(depth > uCascadeSplits.y) +
           int(depth > uCascadeSplits.z) + int(depth > uCascadeSplits.w);
}

float BlendWeight(int layer, float depth) {
    float start = layer == 0 ? uShadowNear : uCascadeSplits[layer - 1];
    float end = uCascadeSplits[layer];
    float band = (end - start) * uCascadeBlend;
    return band > 0.0 ? clamp((depth - (end - band)) / band, 0.0, 1.0) : 0.0;
}

float DirectVisibility(float facingLight, int layer, float viewDepth) {
    if (!uShadows) {
        return 1.0;
    }
    vec3 dxWorld = dFdx(vWorldPosition);
    vec3 dyWorld = dFdy(vWorldPosition);
    if (layer >= 4) {
        return 1.0;
    }
    float worldBias = uShadowFilter.x + uShadowFilter.y * (1.0 - facingLight);
    float visibility = LayerVisibility(layer, dxWorld, dyWorld, worldBias);
    if (uUseCascades) {
        float weight = BlendWeight(layer, viewDepth);
        if (weight > 0.0) {
            float next = layer < 3 ? LayerVisibility(layer + 1, dxWorld, dyWorld, worldBias) : 1.0;
            visibility = mix(visibility, next, weight);
        }
    }
    return visibility;
}

vec3 CascadeTint(int layer, float depth, vec3 color) {
    const vec3 colors[4] = vec3[4](vec3(1.0, 0.05, 0.05), vec3(0.05, 1.0, 0.05),
                                 vec3(0.05, 0.22, 1.0), vec3(1.0, 0.87, 0.05));
    if (layer >= 4) {
        return color;
    }
    float weight = BlendWeight(layer, depth);
    vec3 current = mix(color, colors[layer], 0.42);
    vec3 next = layer < 3 ? mix(color, colors[layer + 1], 0.42) : color;
    return mix(current, next, weight);
}

struct PbrSample {
    vec4 base;
    vec3 normal;
    vec3 emission;
    float metallic;
    float roughness;
    float ao;
};

PbrSample SampleMaterial(vec3 geometricNormal) {
    PbrSample material;
    material.base = texture(uBaseColor, vBaseMrUv.xy) * uBaseColorFactor * vec4(vColor, vAlpha);
    material.base.rgb *= uTint.rgb;
    vec2 channels = texture(uMetallicRoughness, vBaseMrUv.zw).gb;
    material.roughness = clamp(channels.x * uMaterialFactors.y, 0.045, 1.0);
    material.metallic = clamp(channels.y * uMaterialFactors.x, 0.0, 1.0);
    material.ao = mix(1.0, texture(uOcclusion, vNormalAoUv.zw).r, uMaterialFactors.w);
    material.emission = uEmissiveFactor;
    if (uHasEmissiveTexture) {
        material.emission *= texture(uEmissive, vEmissiveUv).rgb;
    }
    material.normal = geometricNormal;
    float normalScale = uMaterialFactors.z * uNormalStrength;
    if (normalScale != 0.0) {
        vec3 tangent = vTangent.xyz - geometricNormal * dot(geometricNormal, vTangent.xyz);
        vec3 axis = abs(geometricNormal.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0);
        tangent = SafeUnit(tangent, normalize(cross(axis, geometricNormal)));
        vec3 bitangent = cross(geometricNormal, tangent) * (vTangent.w < 0.0 ? -1.0 : 1.0);
        vec3 tangentNormal = texture(uNormal, vNormalAoUv.xy).xyz * 2.0 - 1.0;
        tangentNormal.xy *= normalScale;
        material.normal = SafeUnit(mat3(tangent, bitangent, geometricNormal) * tangentNormal, geometricNormal);
    }
    if (uFrostSurface != 0) {
        float ice = smoothstep(0.1, 0.95, geometricNormal.y) * 0.52;
        material.base.rgb = mix(material.base.rgb, vec3(0.46, 0.65, 0.81), ice);
        material.roughness = mix(material.roughness, 0.27, ice);
    }
    return material;
}

vec3 PbrDebug(PbrSample m) {
    switch (uPbrDebugView) {
        case 1: return m.base.rgb;
        case 2: return m.normal * 0.5 + 0.5;
        case 3: return vec3(m.metallic);
        case 4: return vec3(m.roughness);
        case 5: return vec3(m.ao);
        default: return m.emission;
    }
}

vec3 EnvironmentLight(PbrSample m, vec3 v) {
    vec3 f0 = mix(vec3(0.04), m.base.rgb, m.metallic);
    float nDotV = clamp(dot(m.normal, v), 0.001, 1.0);
    vec3 f = FresnelSchlickRoughness(nDotV, f0, m.roughness);
    vec3 ambient = vec3(0.0);
    if (uIblDiffuse) {
        vec3 kd = (1.0 - f) * (1.0 - m.metallic);
        ambient += kd * texture(uIrradiance, m.normal).rgb * m.base.rgb / PbrPi;
    }
    if (uIblSpecular) {
        vec3 radiance = textureLod(uPrefiltered, reflect(-v, m.normal), m.roughness * 4.0).rgb;
        vec2 brdf = texture(uBrdfLut, vec2(nDotV, m.roughness)).rg;
        ambient += radiance * (f0 * brdf.x + brdf.y);
    }
    return ambient * uEnvironmentRadiance * m.ao;
}

void main() {
    if (uResonance.x > 0.0) {
        vec2 grid = (vWorldPosition.xz - uGrid.xy) * uGrid.z;
        vec2 edge = abs(fract(grid) - 0.5);
        float time = uResonance.z;
        float waves = sin(dot(grid, vec2(21.0, -17.0)) + sin(grid.y * 21.0 + time) * 2.4);
        float threads = smoothstep(0.45, 0.96, waves * cos(dot(grid, vec2(15.0, 20.0)) - 0.7 * time));
        float rim = smoothstep(0.30, 0.46, max(edge.x, edge.y));
        float pulse = (0.68 + 0.18 * sin(time * 3.0 + dot(grid, vec2(3.0, 4.0)))) *
                      (0.65 + 0.35 * uResonance.w);
        float glow = mix(pulse, 0.13, uResonance.y);
        vec3 color = mix(vec3(0.10, 0.053, 0.24), vec3(0.26, 0.33, 0.71), threads * glow);
        color += vec3(0.18, 0.41, 0.77) * rim * glow;
        float opacity = smoothstep(0.0, 1.0, uResonance.x);
        FragColor = vec4(color, opacity * (0.76 + 0.17 * rim));
        return;
    }
    vec3 lightDirection = uLightDirection;
    vec3 normal = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    float diffuse = max(dot(normal, lightDirection), 0.0);
    float viewDepth = uUseCascades ? abs((uView * vec4(vWorldPosition, 1.0)).z) : 0.0;
    int layer = uUseCascades ? CascadeForDepth(viewDepth) : 0;
    float visibility = uLit != 0 ? DirectVisibility(diffuse, layer, viewDepth) : 1.0;
    float light = uLit != 0 ? 0.48 + 0.52 * diffuse * visibility : 1.0;
    vec3 color = vColor * uBaseColorFactor.rgb * uTint.rgb * light;
    float alpha = uTint.a;
    if (uPbr && uLit != 0) {
        PbrSample m = SampleMaterial(normal);
        if (m.base.a < uAlphaCutoff) {
            discard;
        }
        if (uPbrDebugView != 0) {
            FragColor = vec4(PbrDebug(m), alpha);
            return;
        }
        vec3 v = SafeUnit(uEye - vWorldPosition, normal);
        vec3 sunlight = CookTorrance(m.base.rgb, m.metallic, m.roughness, m.normal, v, lightDirection);
        color = sunlight * uSunRadiance * visibility + EnvironmentLight(m, v) + m.emission;
    } else if (uFrostSurface != 0) {
        float veins = sin(dot(vWorldPosition.xz, vec2(11.0, 23.0))) *
                      sin(dot(vWorldPosition.xz, vec2(-19.0, 15.0)));
        float frost = clamp(0.30 + 0.38 * normal.y + 0.13 * veins, 0.1, 0.78);
        vec3 halfway = normalize(lightDirection + normalize(uEye - vWorldPosition));
        float specular = pow(max(dot(normal, halfway), 0.0), 24.0);
        color = mix(color, vec3(0.55, 0.74, 0.86) * light, frost) +
                vec3(0.30, 0.42, 0.49) * specular * visibility;
    }
    if (uLit != 0 && uStormAtmosphere != 0) {
        vec3 haze = vec3(0.17, 0.088, 0.20);
        color = mix(color * vec3(0.84, 0.57, 0.79), haze, 0.3);
    }
    if (uLit != 0 && uDarkness != 0) {
        ivec2 cell = ivec2(floor((vWorldPosition.xz - uGrid.xy) * uGrid.z));
        cell = clamp(cell, ivec2(0), textureSize(uTerrain, 0) - 1);
        float vision = texelFetch(uTerrain, cell, 0).g;
        vec3 night = vec3(0.11, 0.15, 0.24);
        vec3 lamp = vec3(1.04, 1.03, 0.87);
        color *= uPbr ? mix(vec3(0.35, 0.43, 0.59), vec3(1.0), vision) : mix(night, lamp, vision);
    }
    color = mix(color, uTint.rgb, uEmission);
    color = mix(color, vec3(0.22, 0.93, 1.0), uLighten * (0.64 + 0.19 * diffuse));
    color = mix(color, vec3(1.0, 0.99, 0.94), uHitFlash);
    if (uLit != 0 && uVisualizeCascades) {
        color = CascadeTint(layer, viewDepth, color);
    }
    FragColor = vec4(color, alpha);
}
