vec3 AcesFilmic(vec3 x) {
    return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
}

vec3 LinearToSrgb(vec3 linearRgb) {
    vec3 low = linearRgb * 12.92;
    vec3 high = 1.055 * pow(linearRgb, vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(linearRgb, vec3(0.0031308)));
}
