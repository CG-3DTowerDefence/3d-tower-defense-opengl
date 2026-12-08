#version 450 core

layout(binding = 0) uniform sampler2D uPortalView;

uniform vec3 uPortalColor;
uniform float uTime;
uniform int uPerspectiveMode; // 0 = Energy Vortex, 1 = True Perspective Portal-in-Portal

in vec2 vUv;
in vec4 vUnjitteredClip;
in vec3 vWorld;

layout(location = 0) out vec4 FragColor;
layout(location = 2) out float ReactiveOut;

void main() {
    // Oval / gothic arched portal mask inside the aperture quad (vUv in [0, 1]).
    vec2 p = vUv * 2.0 - 1.0;
    // Slight gothic arch taper toward top while keeping flat threshold at bottom.
    float topArch = p.y > 0.0 ? length(vec2(p.x, p.y * 0.92)) : max(abs(p.x), -p.y);
    if (topArch > 1.0) {
        discard;
    }

    float r = clamp(topArch, 0.0, 1.0);
    float angle = atan(p.y, p.x);
    float swirlA = sin(angle * 5.0 - uTime * 3.4 + r * 9.0);
    float swirlB = cos(angle * 3.0 + uTime * 2.3 - r * 7.0);
    float ripple = 0.5 + 0.5 * (0.6 * swirlA + 0.4 * swirlB);

    // Energetic swirling portal rim border (eats Bloom + high ReactiveMask for crisp TAA).
    float rimMask = smoothstep(0.80, 0.98, r);
    float innerEdge = smoothstep(0.88, 0.99, r);
    vec3 rimGlow = uPortalColor * (1.35 + 1.45 * ripple) + vec3(0.40, 0.50, 0.60) * innerEdge * 1.15;

    vec3 color;
    float reactive;
    if (uPerspectiveMode != 0) {
        vec2 screenUv = (vUnjitteredClip.xy / max(vUnjitteredClip.w, 1e-5)) * 0.5 + 0.5;
        // Tiny wavy heat-shimmer distortion ONLY near the outer energy rim, crystal-clear inside!
        vec2 wobble = vec2(cos(angle + uTime * 3.0), sin(angle - uTime * 2.6)) * (0.0038 * rimMask * rimMask);
        vec2 sampleUv = clamp(screenUv + wobble, vec2(0.001), vec2(0.999));
        vec3 portalScene = texture(uPortalView, sampleUv).rgb * 1.10;
        // Blend crystal-clear destination world with luminous energy rim border.
        color = mix(portalScene, rimGlow, rimMask * 0.68) + uPortalColor * (0.10 * rimMask + 0.28 * innerEdge);
        // High reactivity inside & on rim so orbiting camera never smears portal-in-portal parallax in TAA!
        reactive = mix(0.62, 0.95, rimMask);
    } else {
        // Lightweight pure energy vortex fallback mode.
        float core = exp(-r * r * 2.8);
        float rings = 0.5 + 0.5 * sin(r * 18.0 - uTime * 4.5 + swirlA * 1.6);
        vec3 deepCenter = uPortalColor * (0.28 + 0.65 * rings) + vec3(0.25, 0.35, 0.45) * core * 0.95;
        color = mix(deepCenter, rimGlow, rimMask * 0.85);
        reactive = 0.78;
    }

    FragColor = vec4(max(color, vec3(0.0)), 1.0);
    ReactiveOut = reactive;
}
