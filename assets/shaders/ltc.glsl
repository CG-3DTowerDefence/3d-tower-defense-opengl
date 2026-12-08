layout(binding = 17) uniform sampler2D uLtcMat;
layout(binding = 18) uniform sampler2D uLtcAmp;

struct LtcRectangle {
    vec4 vertex[4]; // vertex[0].w indicates a two-sided emitter.
    vec4 colorIntensity;
    vec4 centerRadius;
};
layout(std430, binding = 8) readonly buffer LtcAreaLightSSBO {
    LtcRectangle ltcLights[];
};
uniform int uLtcCount;
uniform bool uViewLtcOnly;
uniform float uLtcIntensity;

vec3 IntegrateEdgeVec(vec3 a, vec3 b) {
    vec3 axis = cross(a, b);
    float sinTheta = length(axis);
    float cosTheta = clamp(dot(a, b), -1.0, 1.0);
    // Half the oriented spherical edge angle is the unnormalized cosine integral.
    return 0.5 * axis * (sinTheta > 1e-6 ? atan(sinTheta, cosTheta) / sinTheta : 1.0);
}

float LtcPolygonIntegral(vec3 inputPolygon[4], mat3 inverseLobe) {
    vec3 clip[5];
    int count = 0;
    vec3 a = inverseLobe * inputPolygon[3];
    bool aInside = a.z > 0.0;
    for (int i = 0; i < 4; ++i) {
        vec3 b = inverseLobe * inputPolygon[i];
        bool bInside = b.z > 0.0;
        if (aInside != bInside) {
            vec3 p = mix(a, b, a.z / (a.z - b.z));
            clip[count++] = vec3(p.xy, 0);
        }
        if (bInside) clip[count++] = b;
        a = b;
        aInside = bInside;
    }
    if (count < 3) return 0.0;

    float integral = 0.0;
    a = SafeUnit(clip[count - 1], vec3(0, 0, 1));
    for (int i = 0; i < count; ++i) {
        vec3 b = SafeUnit(clip[i], vec3(0, 0, 1));
        integral += IntegrateEdgeVec(a, b).z;
        a = b;
    }
    // Emitting side is tested separately against the world-space rectangle plane.
    return clamp(abs(integral), 0.0, PbrPi);
}

LitSplit LtcLightingSplit(vec3 world, vec3 n, vec3 v, float roughness, vec3 f0, vec3 diffuseAlbedo) {
    if (uLtcCount == 0 || uLtcIntensity <= 0.0) return LitSplit(vec3(0.0), vec3(0.0));
    float ndotv = clamp(dot(n, v), 0.0, 1.0);
    vec3 tangentSeed = abs(n.y) < 0.98 ? vec3(0,1,0) : vec3(1,0,0);
    vec3 t1 = SafeUnit(v - n * dot(n, v), normalize(cross(tangentSeed, n)));
    vec3 t2 = cross(n, t1);
    mat3 toLocal = transpose(mat3(t1, t2, n));
    vec2 uv = vec2(clamp(roughness, 0.0, 1.0), sqrt(1.0 - ndotv)) * (63.0 / 64.0) + (0.5 / 64.0);
    vec4 m = textureLod(uLtcMat, uv, 0);
    vec2 amp = textureLod(uLtcAmp, uv, 0).rg;
    mat3 inverseLobe = mat3(vec3(m.x, 0, m.y), vec3(0, 1, 0), vec3(m.z, 0, m.w));
    vec3 fresnel = f0 * amp.x + (1.0 - f0) * amp.y;
    bool hasDiffuse = any(greaterThan(diffuseAlbedo, vec3(0.0)));

    vec3 diffSum = vec3(0.0);
    vec3 specSum = vec3(0.0);
    for (int i = 0; i < uLtcCount; ++i) {
        vec4 bounds = ltcLights[i].centerRadius;
        vec3 delta = world - bounds.xyz;
        float distanceSquared = dot(delta, delta);
        float radiusSquared = bounds.w * bounds.w;
        if (distanceSquared >= radiusSquared) continue;
        LtcRectangle light = ltcLights[i];
        vec3 side = cross(light.vertex[1].xyz - light.vertex[0].xyz,
                          light.vertex[3].xyz - light.vertex[0].xyz);
        if (light.vertex[0].w < 0.5 && dot(side, delta) <= 0.0) continue;
        vec3 polygon[4];
        for (int j = 0; j < 4; ++j) polygon[j] = toLocal * (light.vertex[j].xyz - world);
        if (max(max(polygon[0].z, polygon[1].z), max(polygon[2].z, polygon[3].z)) <= 0.0) continue;

        float specular = LtcPolygonIntegral(polygon, inverseLobe);
        float diffuse = hasDiffuse ? LtcPolygonIntegral(polygon, mat3(1.0)) : 0.0;
        // The solid-angle integral already includes geometric falloff. Fade only near the artistic range limit.
        float window = 1.0 - smoothstep(0.55, 1.0, distanceSquared / radiusSquared);
        vec4 radiance = light.colorIntensity;
        vec3 scale = radiance.rgb * radiance.w * window / PbrPi;
        diffSum += (diffuse * diffuseAlbedo) * scale;
        specSum += (specular * fresnel) * scale;
    }
    return LitSplit(diffSum * uLtcIntensity, specSum * uLtcIntensity);
}

vec3 LtcLighting(vec3 world, vec3 n, vec3 v, float roughness, vec3 f0, vec3 diffuseAlbedo) {
    LitSplit lit = LtcLightingSplit(world, n, v, roughness, f0, diffuseAlbedo);
    return lit.diffuse + lit.specular;
}
