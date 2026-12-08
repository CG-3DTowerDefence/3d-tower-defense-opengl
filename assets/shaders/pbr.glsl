const float PbrPi = 3.14159265359;

float DistributionGGX(float nDotH, float alpha) {
    float a2 = alpha * alpha;
    // This algebra avoids cancellation at N.H = 1 for very smooth surfaces.
    float d = (1.0 - nDotH * nDotH) + nDotH * nDotH * a2;
    return a2 / max(PbrPi * d * d, 1e-12);
}

float GeometrySchlickGGX(float nDot, float k) {
    return nDot / max(nDot * (1.0 - k) + k, 1e-5);
}

float GeometrySmith(float nDotV, float nDotL, float k) {
    return GeometrySchlickGGX(nDotV, k) * GeometrySchlickGGX(nDotL, k);
}

vec3 FresnelSchlick(float cosine, vec3 f0) {
    return f0 + (1.0 - f0) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
}

vec3 FresnelSchlickRoughness(float cosine, vec3 f0, float roughness) {
    return f0 + (max(vec3(1.0 - roughness), f0) - f0) *
                pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
}

vec3 SafeUnit(vec3 value, vec3 fallbackValue) {
    float norm2 = dot(value, value);
    return norm2 > 1e-10 ? value * inversesqrt(norm2) : fallbackValue;
}

struct LitSplit {
    vec3 diffuse;
    vec3 specular;
};

LitSplit CookTorranceSplit(vec3 albedo, float metallic, float roughness, vec3 n, vec3 v, vec3 l) {
    float nDotL = max(dot(n, l), 0.0);
    if (nDotL <= 0.0) {
        return LitSplit(vec3(0.0), vec3(0.0));
    }
    vec3 h = SafeUnit(v + l, n);
    float nDotV = max(dot(n, v), 0.001);
    float nDotH = max(dot(n, h), 0.0);
    float alpha = roughness * roughness;
    float k = (alpha + 1.0) * (alpha + 1.0) / 8.0;
    vec3 f = FresnelSchlick(max(dot(h, v), 0.0), mix(vec3(0.04), albedo, metallic));
    vec3 diffuse = (1.0 - f) * (1.0 - metallic) * albedo / PbrPi;
    vec3 specular = f * DistributionGGX(nDotH, alpha) * GeometrySmith(nDotV, nDotL, k) /
                    max(4.0 * nDotV * nDotL, 0.001);
    return LitSplit(diffuse * nDotL, specular * nDotL);
}

vec3 CookTorrance(vec3 albedo, float metallic, float roughness, vec3 n, vec3 v, vec3 l) {
    LitSplit lit = CookTorranceSplit(albedo, metallic, roughness, n, v, l);
    return lit.diffuse + lit.specular;
}
