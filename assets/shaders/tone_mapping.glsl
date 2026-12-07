vec3 AcesFilmic(vec3 x) {
    return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
}

vec3 LinearToSrgb(vec3 linearRgb) {
    vec3 low = linearRgb * 12.92;
    vec3 high = 1.055 * pow(max(linearRgb, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(linearRgb, vec3(0.0031308)));
}

vec3 SrgbToLinear(vec3 srgb) {
    vec3 low = srgb / 12.92;
    vec3 high = pow(max((srgb + 0.055) / 1.055, vec3(0.0)), vec3(2.4));
    return mix(high, low, lessThanEqual(srgb, vec3(0.04045)));
}
