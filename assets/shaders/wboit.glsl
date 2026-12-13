// McGuire and Bavoil, Weighted Blended Order-Independent Transparency (2013).
vec4 WeightedTransparency(vec3 color, float alpha) {
    float distance = 1.0 / max(gl_FragCoord.w, 1e-6);
    float nearTerm = distance * 0.2;
    float farTerm = distance * 0.005;
    float farCube = farTerm * farTerm * farTerm;
    float weight = alpha * clamp(10.0 / (1e-5 + nearTerm*nearTerm + farCube*farCube), 0.01, 3000.0) / 32.0;
    return vec4(min(color, vec3(24.0)) * alpha, alpha) * weight;
}

#ifndef WBOIT_WEIGHT_ONLY
layout(location=0) out vec4 Accum;
layout(location=1) out float Reveal;
layout(location=2) out float Reactive;
uniform bool uOit;
void WriteTransparent(vec3 color, float a, float reactivity) {
    if (a <= 0.001) discard;
    Reactive = reactivity;
    if (!uOit) {
        Accum = vec4(color,a);
        Reveal = 0.0;
        return;
    }
    Accum = WeightedTransparency(color, a);
    Reveal = a;
}
#endif
