#version 450 core
#include "wboit.glsl"
layout(binding=5) uniform sampler2D uDepth;
uniform vec3 uProjZ;
uniform float uGlow;
in vec2 vLocal;
in vec4 vTint;
flat in int vKind;
float LinearDepth(float d) { return uProjZ.y/(d*2.0-1.0+uProjZ.x); }
void main() {
    if (vKind >= 7) {
        float across = abs(vLocal.y);
        float core = 1.0 - smoothstep(0.0, 0.7, across);
        if (vKind == 10) {
            float edge = 1.0 - smoothstep(0.72, 1.0, abs(vLocal.x) + abs(vLocal.y));
            WriteTransparent(vTint.rgb * 1.35, vTint.a * edge, edge * 0.75);
        } else if (vKind == 11) {
            // High-contrast beam: dark saturated outer rim + vivid luminous core for daylight/snow legibility.
            float outer = 1.0 - smoothstep(0.72, 1.0, across);
            float inner = 1.0 - smoothstep(0.0, 0.48, across);
            vec3 darkRim = min(vTint.rgb, vec3(1.0)) * 0.14;
            vec3 brightCore = mix(vTint.rgb * 1.55, vec3(1.0) * max(max(vTint.r, vTint.g), vTint.b), 0.28 * inner);
            vec3 color = mix(darkRim, brightCore, smoothstep(0.28, 0.62, inner));
            float alpha = vTint.a * outer;
            WriteTransparent(color, alpha, outer * vTint.a * 0.90);
        } else {
            float edge = 1.0 - smoothstep(vKind == 9 ? 0.76 : 0.12, 1.0, across);
            float intensity = vKind == 9 ? mix(0.65, 1.2, core) : mix(0.75, 2.1, core);
            if (vKind == 8) intensity *= mix(0.65, 1.2, vLocal.y * 0.5 + 0.5);
            WriteTransparent(vTint.rgb * intensity, vTint.a * edge, edge * vTint.a * 0.8);
        }
        return;
    }
    float distance01 = vKind >= 4 ? length(vLocal) : abs(vLocal.y);
    if (vKind == 5) distance01 = max(abs(vLocal.x) + 0.42*abs(vLocal.y),abs(vLocal.y));
    float falloff = 1.0 - smoothstep(0.0,1.0,distance01);
    if (vKind == 0) falloff *= smoothstep(0.01,0.57,vLocal.x);
    float depth = texelFetch(uDepth,ivec2(gl_FragCoord.xy),0).r;
    float soft = smoothstep(0.0,vKind==6 ? 0.32 : 0.12,LinearDepth(depth)-LinearDepth(gl_FragCoord.z));
    float a = falloff * vTint.a * soft;
    float brightness = vKind==6 ? 0.78 : mix(2.3,7.0,falloff) * uGlow;
    vec3 color = mix(vTint.rgb,vec3(0.85,0.94,1),vKind==6 ? 0.0 : pow(falloff,5)*0.35) * brightness;
    WriteTransparent(color, a, (vKind == 6 ? 0.75 : 1.0) * smoothstep(0.015, 0.16, a));
}
