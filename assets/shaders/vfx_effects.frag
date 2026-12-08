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
