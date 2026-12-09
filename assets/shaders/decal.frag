#version 450 core

// Copied scene depth for the deferred pass, terrain height for portal projection.
layout(binding = 0) uniform sampler2D uProjectionInput;

uniform mat4 uInvViewProj;
uniform mat4 uInvDecalModel;
uniform ivec2 uExtent;
uniform int uDecalType; // 0–2 runtime marks, 3–7 authored surface decals
uniform bool uPlanar;
uniform bool uMirrored;
uniform vec3 uTerrainGrid;
in vec2 vPlanar;
in vec3 vDecalWorld;
uniform float uTime;
uniform float uIntensity;
uniform float uSeed;

layout(location = 0) out vec4 OutAlbedo;
layout(location = 1) out vec4 OutRoughness;
layout(location = 2) out vec4 OutEmissive;

vec2 Hash2(vec2 p) {
    p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
    return fract(sin(p) * 43758.5453);
}

// Returns distance to nearest Voronoi cell border (0 at crack center).
float VoronoiEdge(vec2 x) {
    vec2 n = floor(x);
    vec2 f = fract(x);
    vec2 mg, mr;
    float md = 8.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            vec2 g = vec2(float(i), float(j));
            vec2 o = Hash2(n + g);
            vec2 r = g + o - f;
            float d = dot(r, r);
            if (d < md) {
                md = d;
                mr = r;
                mg = g;
            }
        }
    }
    float edge = 8.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            vec2 g = mg + vec2(float(i), float(j));
            vec2 o = Hash2(n + g);
            vec2 r = g + o - f;
            if (dot(mr - r, mr - r) > 1e-4) {
                edge = min(edge, dot(0.5 * (mr + r), normalize(r - mr)));
            }
        }
    }
    return edge;
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = fract(sin(dot(i + vec2(0.0, 0.0), vec2(127.1, 311.7))) * 43758.5453);
    float b = fract(sin(dot(i + vec2(1.0, 0.0), vec2(127.1, 311.7))) * 43758.5453);
    float c = fract(sin(dot(i + vec2(0.0, 1.0), vec2(127.1, 311.7))) * 43758.5453);
    float d = fract(sin(dot(i + vec2(1.0, 1.0), vec2(127.1, 311.7))) * 43758.5453);
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float Stroke(vec2 p, vec2 a, vec2 b, float width) {
    vec2 ab = b - a;
    float t = clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0);
    return 1.0 - smoothstep(width, width + 0.017, length(p - (a + t * ab)));
}

void AuthoredDecal(vec2 p, float coverage) {
    if (uMirrored) p.x = -p.x;
    float radius = length(p);
    vec3 color = vec3(0.0);
    vec3 emission = vec3(0.0);
    float mask = 0.0;
    if (uDecalType == 3) {
        vec2 edge = abs(p) - vec2(0.91, 0.35);
        mask = 1.0 - smoothstep(-0.038, 0.005, max(edge.x, edge.y));
        float stripe = fract((p.x + p.y * 0.62 + 1.2) * 2.6);
        float paint = smoothstep(0.03, 0.09, stripe) * (1.0 - smoothstep(0.48, 0.55, stripe));
        color = mix(vec3(0.052, 0.046, 0.037), vec3(0.68, 0.43, 0.085), paint);
    } else if (uDecalType == 4 || uDecalType == 6) {
        const vec2 a = vec2(-0.78, -0.37), b = vec2(-0.30, -0.16);
        const vec2 c = vec2(-0.05, 0.21), d = vec2(0.37, 0.06), e = vec2(0.78, 0.38);
        float mainVein = max(max(Stroke(p, a, b, 0.025), Stroke(p, b, c, 0.038)),
                             max(Stroke(p, c, d, 0.031), Stroke(p, d, e, 0.014)));
        float branch = max(Stroke(p, c, vec2(-0.38, 0.67), 0.014),
                           Stroke(p, d, vec2(0.59, -0.38), 0.011));
        mask = max(mainVein, branch * 0.73);
        color = vec3(0.10, 0.083, 0.073);
        if (uDecalType == 6) {
            float stain = (1.0 - smoothstep(0.10, 0.87, radius)) * 0.54;
            color = mix(vec3(0.19, 0.085, 0.052), vec3(0.40, 0.17, 0.071), mainVein);
            emission = vec3(0.21, 0.048, 0.011) * mainVein * coverage;
            mask = max(mask, stain);
        }
    } else if (uDecalType == 5) {
        float broadVariation = ValueNoise(p * 1.85 + vec2(4.1, 9.3));
        float edge = radius + (broadVariation - 0.5) * 0.24;
        float rim = smoothstep(0.36, 0.49, edge) * (1.0 - smoothstep(0.55, 0.65, edge));
        mask = 0.83 * (1.0 - smoothstep(0.28, 0.87, edge));
        color = mix(vec3(0.047, 0.032, 0.027), vec3(0.21, 0.14, 0.084), rim);
    } else if (uDecalType == 7) {
        // Positive local Z matches a searchlight's authored forward direction.
        float shaft = max(abs(p.x) - 0.118, abs(p.y + 0.24) - 0.49);
        float head = max(0.15 - p.y, abs(p.x) * 1.58 + p.y - 0.84);
        mask = 1.0 - smoothstep(-0.026, 0.013, min(shaft, head));
        color = vec3(0.57, 0.67, 0.60);
    }
    OutAlbedo = vec4(color + (uPlanar ? emission : vec3(0.0)), clamp(mask * coverage, 0.0, 1.0));
    OutRoughness = vec4(0.0, 0.0, 0.0, 1.0);
    OutEmissive = vec4(emission, 0.0);
}

void main() {
    if (uPlanar) {
        ivec2 cell = ivec2(floor((vDecalWorld.xz - uTerrainGrid.xy) * uTerrainGrid.z));
        if (any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, textureSize(uProjectionInput, 0)))) discard;
        if (abs(texelFetch(uProjectionInput, cell, 0).r - vDecalWorld.y) > 0.018) discard;
        AuthoredDecal(vPlanar * 2.0, uIntensity);
        return;
    }
    ivec2 pixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), uExtent - ivec2(1));
    float depth = texelFetch(uProjectionInput, pixel, 0).r;
    if (depth >= 0.99999) {
        discard;
    }

    vec2 uv = (vec2(pixel) + 0.5) / vec2(uExtent);
    vec4 worldClip = uInvViewProj * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec3 worldPos = worldClip.xyz / worldClip.w;

    vec3 localPos = (uInvDecalModel * vec4(worldPos, 1.0)).xyz;
    if (any(greaterThan(abs(localPos), vec3(0.5)))) {
        discard;
    }

    // Reconstruct geometric face normal to prevent stretching on steep vertical high-ground walls.
    vec3 dpdx = dFdx(worldPos);
    vec3 dpdy = dFdy(worldPos);
    vec3 crossN = cross(dpdx, dpdy);
    float crossLen = length(crossN);
    vec3 geoNormal = crossLen > 1e-6 ? (crossN / crossLen) : vec3(0.0, 1.0, 0.0);
    float slopeFade = smoothstep(0.35, 0.70, abs(geoNormal.y));
    if (slopeFade <= 0.005) {
        discard;
    }

    vec2 decalUv = localPos.xz + 0.5;
    vec2 centered = localPos.xz * 2.0; // [-1, 1]
    float radial = length(centered);
    float radialFade = 1.0 - smoothstep(0.68, 1.0, radial);
    float verticalFade = 1.0 - smoothstep(0.32, 0.5, abs(localPos.y));
    if (uDecalType >= 3) {
        AuthoredDecal(centered, verticalFade * slopeFade * uIntensity);
        return;
    }
    float baseMask = radialFade * verticalFade * slopeFade * clamp(uIntensity, 0.0, 1.5);
    if (baseMask <= 0.005) {
        discard;
    }

    vec3 albedo = vec3(0.0);
    float albedoAlpha = 0.0;
    float roughnessScale = 1.0;
    vec3 emissive = vec3(0.0);

    if (uDecalType == 0) {
        // 0: Originium Resonance Energy Cracks (deep obsidian-violet fracture + subtle mystical fluorescence)
        float edge = VoronoiEdge(decalUv * 4.2 + vec2(uSeed * 3.7, uSeed * 1.9));
        float crack = 1.0 - smoothstep(0.018, 0.085, edge);
        float halo = 1.0 - smoothstep(0.05, 0.22, edge);
        float pulse = 0.78 + 0.22 * sin(uTime * 3.6 + uSeed * 6.28 + radial * 4.0);
        albedo = mix(vec3(0.06, 0.03, 0.12), vec3(0.16, 0.08, 0.32), crack);
        albedoAlpha = clamp((crack * 0.74 + halo * 0.24) * baseMask, 0.0, 0.85);
        roughnessScale = mix(1.0, 0.58, clamp((crack + halo * 0.5) * baseMask, 0.0, 1.0));
        vec3 veinColor = mix(vec3(0.30, 0.14, 0.74), vec3(0.14, 0.44, 0.78), 0.35 + 0.35 * sin(uTime * 2.0 + decalUv.x * 5.0));
        emissive = veinColor * (crack * 0.36 + halo * 0.06) * pulse * baseMask;
    } else if (uDecalType == 1) {
        // 1: Frost Ice Fractures (crisp white-cyan ice cracks + glossy low roughness for SSR reflections)
        float e1 = VoronoiEdge(decalUv * 5.0 + vec2(uSeed * 2.3, uSeed * 5.1));
        float e2 = VoronoiEdge(decalUv * 9.5 + vec2(uSeed * 4.1, -uSeed * 1.7));
        float primaryCrack = 1.0 - smoothstep(0.012, 0.055, e1);
        float fineCrack = (1.0 - smoothstep(0.010, 0.045, e2)) * 0.65;
        float frostSheet = (0.32 + 0.35 * ValueNoise(decalUv * 7.5 + uSeed)) * (1.0 - smoothstep(0.45, 0.95, radial));
        float crackMask = max(primaryCrack, fineCrack);
        albedo = mix(vec3(0.68, 0.86, 0.96), vec3(0.92, 0.97, 1.0), crackMask);
        albedoAlpha = clamp((frostSheet * 0.42 + crackMask * 0.68) * baseMask, 0.0, 0.85);
        // Strongly lower roughness on frozen ground so Step 7A SSR catches real icy reflections!
        roughnessScale = mix(1.0, 0.20, clamp((frostSheet + crackMask) * baseMask, 0.0, 1.0));
        emissive = vec3(0.16, 0.34, 0.48) * crackMask * 0.30 * baseMask;
    } else {
        // 2: Combat Scorch / Pillar Impact Crater (charred soot + radial fracture ring + matte roughness)
        float n = ValueNoise(decalUv * 6.5 + vec2(uSeed * 7.3, uSeed * 2.9));
        float soot = (1.0 - smoothstep(0.15, 0.92, radial + (n - 0.5) * 0.28));
        float edge = VoronoiEdge(decalUv * 5.5 + vec2(uSeed * 1.3, uSeed * 4.7));
        float impactCrack = (1.0 - smoothstep(0.015, 0.065, edge)) * (1.0 - smoothstep(0.35, 0.90, radial));
        albedo = mix(vec3(0.06, 0.05, 0.055), vec3(0.14, 0.11, 0.10), n * 0.5);
        albedoAlpha = clamp((soot * 0.68 + impactCrack * 0.48) * baseMask, 0.0, 0.88);
        roughnessScale = mix(1.0, 1.25, clamp((soot + impactCrack) * baseMask, 0.0, 1.0));
        // Subtle cooling ember glint near fresh scorch center.
        float ember = (1.0 - smoothstep(0.0, 0.42, radial)) * impactCrack * max(0.0, uIntensity - 0.65);
        emissive = vec3(1.15, 0.38, 0.08) * ember * 0.9;
    }

    OutAlbedo = vec4(albedo, albedoAlpha);
    OutRoughness = vec4(0.0, 0.0, 0.0, roughnessScale);
    OutEmissive = vec4(emissive, 0.0);
}
