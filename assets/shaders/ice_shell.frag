#version 450 core
#include "wboit.glsl"
layout(binding=4) uniform sampler2D uSceneColor;
layout(binding=5) uniform sampler2D uSceneDepth;
uniform vec3 uEye, uSun;
uniform mat4 uViewProj;
uniform float uDispersion;
uniform bool uRefract;
uniform vec3 uIceTint = vec3(1.0);
uniform float uIceDetail = 0.065;
uniform float uIceOpacity = 1.0;
in vec3 vWorld,vNormal,vLocal;

vec2 Guard(vec2 uv, vec2 origin) {
    if (any(lessThan(uv,vec2(0.001))) || any(greaterThan(uv,vec2(0.999)))) return origin;
    float z = texture(uSceneDepth,uv).r;
    return z + 0.00009 < gl_FragCoord.z ? origin : uv;
}
void main() {
    vec3 n = normalize(vNormal);
    vec3 v = normalize(uEye-vWorld);
    vec3 textureNormal = normalize(n + uIceDetail*sin(vLocal.yzx*vec3(19,27,22)));
    float edge = pow(1.0-max(dot(n,v),0.0),3.2);
    vec3 tint = vec3(0.29,0.66,0.91);
    float sss = pow(clamp(dot(-uSun,v),0.0,1.0),3.0);
    vec3 color = tint * (0.36 + sss*0.56) + vec3(0.42,0.78,1.10)*edge;
    if (uRefract) {
        vec2 uv = gl_FragCoord.xy / vec2(textureSize(uSceneColor,0));
        vec3 ray = refract(-v,textureNormal,1.0/1.31);
        vec4 projected = uViewProj * vec4(vWorld + (ray+v)*0.22,1);
        vec2 offset = clamp(projected.xy / projected.w * 0.5 + 0.5 - uv,vec2(-0.023),vec2(0.023));
        vec3 background = vec3(texture(uSceneColor,Guard(uv+offset*(1.0-0.10*uDispersion),uv)).r,
                               texture(uSceneColor,Guard(uv+offset,uv)).g,
                               texture(uSceneColor,Guard(uv+offset*(1.0+0.10*uDispersion),uv)).b);
        color = background * vec3(0.64,0.84,0.94) + color*(0.45+0.55*edge);
    }
    WriteTransparent(color * uIceTint, mix(0.30, 0.73, edge) * uIceOpacity,
                     (0.035 + 0.065 * edge) * uIceOpacity);
}
