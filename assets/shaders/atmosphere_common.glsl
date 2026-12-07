const float kAtmoPi = 3.14159265359;
const float kBottomRadius = 6360.0;
const float kTopRadius = 6460.0;
const float kRayleighScaleHeight = 8.0;
const float kMieScaleHeight = 1.2;

const vec3 kBaseRayleighScat = vec3(5.802e-3, 13.558e-3, 33.1e-3);
const float kBaseMieScat = 3.996e-3;
const float kBaseMieExt = 4.40e-3;
const vec3 kBaseOzoneAbs = vec3(0.650e-3, 1.881e-3, 0.085e-3);
const vec3 kGroundAlbedo = vec3(0.18, 0.20, 0.24);

float RaySphereIntersectNearest(vec3 ro, vec3 rd, float rad) {
    float b = dot(ro, rd);
    float c = dot(ro, ro) - rad * rad;
    float disc = b * b - c;
    if (disc < 0.0) {
        return -1.0;
    }
    float s = sqrt(disc);
    float t0 = -b - s;
    float t1 = -b + s;
    if (t0 >= 0.0) {
        return t0;
    }
    return t1 >= 0.0 ? t1 : -1.0;
}

float RayleighPhase(float cosTheta) {
    return (3.0 / (16.0 * kAtmoPi)) * (1.0 + cosTheta * cosTheta);
}

float MiePhase(float cosTheta, float g) {
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return (1.0 - g2) / (4.0 * kAtmoPi * pow(denom, 1.5));
}

void SampleMedium(float altitudeKm, float rayleighScale, float mieTurbidity, float ozoneScale,
                  vec3 mieTint, out vec3 rayleighScat, out vec3 mieScat, out vec3 extinction) {
    float h = max(altitudeKm, 0.0);
    float densityR = exp(-h / kRayleighScaleHeight);
    float densityM = exp(-h / kMieScaleHeight);
    float densityO = max(0.0, 1.0 - abs(h - 25.0) / 15.0);

    rayleighScat = kBaseRayleighScat * rayleighScale * densityR;
    mieScat = (kBaseMieScat * mieTurbidity * densityM) * mieTint;
    vec3 mieExt = vec3(kBaseMieExt * mieTurbidity * densityM);
    vec3 ozoneExt = kBaseOzoneAbs * ozoneScale * densityO;
    extinction = rayleighScat + mieExt + ozoneExt;
}

vec2 TransmittanceLutUv(float r, float mu) {
    float H = sqrt(max(kTopRadius * kTopRadius - kBottomRadius * kBottomRadius, 1e-4));
    float rho = sqrt(max(r * r - kBottomRadius * kBottomRadius, 0.0));
    float disc = r * r * (mu * mu - 1.0) + kTopRadius * kTopRadius;
    float d = max(0.0, -r * mu + sqrt(max(disc, 0.0)));
    float dMin = kTopRadius - r;
    float dMax = rho + H;
    float u = clamp((d - dMin) / max(dMax - dMin, 1e-4), 0.0, 1.0);
    float v = clamp(rho / H, 0.0, 1.0);
    return vec2(u, v);
}

void UvToTransmittanceParams(vec2 uv, out float r, out float mu) {
    float H = sqrt(max(kTopRadius * kTopRadius - kBottomRadius * kBottomRadius, 1e-4));
    float rho = H * uv.y;
    r = sqrt(rho * rho + kBottomRadius * kBottomRadius);
    float dMin = kTopRadius - r;
    float dMax = rho + H;
    float d = dMin + uv.x * (dMax - dMin);
    mu = (d <= 1e-4) ? 1.0 : (H * H - rho * rho - d * d) / (2.0 * r * d);
    mu = clamp(mu, -1.0, 1.0);
}

vec2 DirToSkyViewUv(vec3 dir) {
    vec3 d = normalize(dir);
    float lon = atan(d.z, d.x);
    float u = lon / (2.0 * kAtmoPi) + 0.5;
    float lat = asin(clamp(d.y, -1.0, 1.0));
    float v = (lat < 0.0)
        ? (0.5 - 0.5 * sqrt(clamp(-lat / (kAtmoPi * 0.5), 0.0, 1.0)))
        : (0.5 + 0.5 * sqrt(clamp(lat / (kAtmoPi * 0.5), 0.0, 1.0)));
    return vec2(u, clamp(v, 0.0, 1.0));
}

vec3 SkyViewUvToDir(vec2 uv) {
    float lon = (uv.x - 0.5) * 2.0 * kAtmoPi;
    float coord = (uv.y < 0.5) ? -(1.0 - 2.0 * uv.y) : (2.0 * uv.y - 1.0);
    float lat = sign(coord) * coord * coord * (kAtmoPi * 0.5);
    float cosLat = cos(lat);
    return vec3(cosLat * cos(lon), sin(lat), cosLat * sin(lon));
}
