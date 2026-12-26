#version 450 core
layout(binding=7) uniform sampler2D baseMap;
layout(binding=11) uniform sampler2D glowMap;
uniform vec4 uBaseColorFactor;
uniform vec3 uEmissiveFactor;
uniform bool uHasEmissiveTexture;
uniform float uAlphaCutoff;
in vec3 vNormal, vColor;
in vec2 vUv;
out vec4 frag;
void main(){
    vec4 base = texture(baseMap, vUv) * uBaseColorFactor;
    if(base.a < max(0.02,uAlphaCutoff)) discard;
    vec3 n = normalize(vNormal);
    vec3 eye = normalize(vec3(0,0.27,1));
    vec3 light = normalize(vec3(-0.6,0.85,0.85));
    float rim = pow(1.0-abs(dot(n,eye)),3.0);
    float spec = pow(max(0.0,dot(n,normalize(light+eye))),32.0);
    vec3 lit = base.rgb * vColor * (0.58+1.15*max(0.0,dot(n,light)));
    lit += uEmissiveFactor * (uHasEmissiveTexture ? texture(glowMap,vUv).rgb : vec3(1));
    lit += rim*vec3(0.12,0.35,0.55) + 0.13*spec;
    frag = vec4(pow(lit/(lit+0.73),vec3(1.0/2.2)),1);
}
