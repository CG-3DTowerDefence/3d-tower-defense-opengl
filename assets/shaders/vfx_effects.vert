#version 450 core
struct Beam { vec4 fromKind; vec4 toAge; vec4 colorWidth; };
layout(std430,binding=11) readonly buffer Instances { Beam beams[]; };
uniform mat4 uViewProj;
uniform vec3 uEye, uRight;
out vec2 vLocal;
out vec4 vTint;
flat out int vKind;
const vec2 Quad[6] = vec2[](vec2(0,-1),vec2(1,-1),vec2(0,1),vec2(0,1),vec2(1,-1),vec2(1,1));
const float Tau = 6.2831853;
vec3 Unit(vec3 v, vec3 f) { return dot(v,v)>1e-8 ? normalize(v) : f; }
void main() {
    Beam b = beams[gl_InstanceID];
    vKind = int(b.fromKind.w);
    float age = b.toAge.w;
    int segment = gl_VertexID / 6;
    vec2 uv = Quad[gl_VertexID % 6];
    float t = (float(segment)+uv.x) / 12.0;
    float width = b.colorWidth.w;
    vec3 from = b.fromKind.xyz;
    vec3 to = b.toAge.xyz;
    vec3 axis = Unit(to-from, vec3(0,0,1));
    vec3 side = Unit(cross(axis,vec3(0,1,0)),uRight);
    vec3 p;
    float opacity = 1.0-age;
    if (vKind==1 || vKind==2) {
        float arc = vKind==1 ? (t-0.5)*2.3 : t*Tau;
        vec3 radial = vKind==1 ? cos(arc)*axis + sin(arc)*side :
                                 cos(arc)*side + sin(arc)*vec3(0,1,0);
        vec3 center = from + (vKind==2 ? axis*(age*1.45) : vec3(0));
        p = center + radial * (width*mix(0.18,1.48,age) + uv.y*0.082*(1.0+age));
        if (vKind==1) opacity *= 1.0 - smoothstep(0.33,0.50,abs(t-0.5));
    } else {
        float envelope = sin(t*3.14159265);
        p = mix(from,to,t);
        if (vKind==3) {
            p += envelope * (side * sin(37.6991*t + age*15.0) + vec3(0,1,0)*cos(53.4*t-age*17.0))*width;
        }
        vec3 faceSide = Unit(cross(axis, uEye-p), uRight);
        p += faceSide * width * uv.y * (vKind==0 ? mix(0.10,1.0,t) : 0.52);
    }
    vLocal = vec2(t,uv.y);
    vTint = vec4(b.colorWidth.rgb, opacity);
    gl_Position = uViewProj * vec4(p,1);
}
