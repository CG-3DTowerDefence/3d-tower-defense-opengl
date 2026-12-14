#version 450 core
struct Beam { vec4 fromKind; vec4 toAge; vec4 colorWidth; };
layout(std430,binding=11) readonly buffer Instances { Beam beams[]; };
struct SocketStrip { vec4 a, b, c, d, tintA, tintB; };
struct RibbonPoint { vec4 position, previous; };
struct RibbonCommand { vec4 top, bottom, tint, collider; uvec4 metadata; };
layout(std430,binding=12) readonly buffer SocketStrips { SocketStrip strips[]; };
layout(std430,binding=13) readonly buffer RibbonPool { RibbonPoint ribbonPoints[]; };
layout(std430,binding=14) readonly buffer RibbonInputs { RibbonCommand ribbons[]; };
uniform int uSocketDrawMode;
uniform mat4 uViewProj;
uniform vec3 uEye, uRight;
out vec2 vLocal;
out vec4 vTint;
flat out int vKind;
const vec2 Quad[6] = vec2[](vec2(0,-1),vec2(1,-1),vec2(0,1),vec2(0,1),vec2(1,-1),vec2(1,1));
const float Tau = 6.2831853;
vec3 Unit(vec3 v, vec3 f) { return dot(v,v)>1e-8 ? normalize(v) : f; }
void main() {
    vec2 uv = Quad[gl_VertexID % 6];
    if (uSocketDrawMode == 1) {
        SocketStrip strip = strips[gl_InstanceID];
        vec3 low = mix(strip.a.xyz, strip.c.xyz, uv.x);
        vec3 high = mix(strip.b.xyz, strip.d.xyz, uv.x);
        vLocal = uv;
        vTint = mix(strip.tintA, strip.tintB, uv.x);
        int style = int(strip.a.w + 0.5);
        vKind = style == 2 ? 11 : (style == 1 ? 8 : 7);
        gl_Position = uViewProj * vec4(mix(low, high, uv.y * 0.5 + 0.5), 1.0);
        return;
    }
    if (uSocketDrawMode == 2) {
        RibbonCommand ribbon = ribbons[gl_InstanceID];
        const int segments = 8;
        int base = int(ribbon.metadata.x) * (segments + 1);
        int segment = gl_VertexID / 6;
        vTint = ribbon.tint;
        if (segment == segments) {
            vTint.rgb = mix(vTint.rgb, vec3(1.0, 0.79, 0.51), 0.56);
            vec3 tip = ribbonPoints[base + segments].position.xyz;
            vec3 right = Unit(uRight, vec3(1,0,0));
            vec3 up = Unit(cross(Unit(uEye - tip, vec3(0,0,1)), right), vec3(0,1,0));
            vLocal = vec2(2.0 * uv.x - 1.0, uv.y);
            vKind = 10;
            float tipRadius = max(0.031, clamp(length(uEye - tip) * 0.0026, 0.0, 0.052));
            gl_Position = uViewProj * vec4(tip + (right * vLocal.x + up * vLocal.y) * tipRadius, 1.0);
        } else {
            int knot = segment + int(uv.x);
            vec3 point = ribbonPoints[base + knot].position.xyz;
            vec3 tangent = ribbonPoints[base + min(knot + 1, segments)].position.xyz -
                           ribbonPoints[base + max(knot - 1, 0)].position.xyz;
            float t = float(knot) / float(segments);
            vec3 side = Unit(cross(tangent, uEye - point), uRight);
            vLocal = vec2(t, uv.y);
            vKind = 9;
            float dist = length(uEye - point);
            float halfWidth = max(mix(0.034, 0.020, t), clamp(dist * 0.0028, 0.0, 0.056));
            gl_Position = uViewProj * vec4(point + uv.y * side * halfWidth, 1.0);
        }
        return;
    }
    Beam b = beams[gl_InstanceID];
    vKind = int(b.fromKind.w);
    float age = b.toAge.w;
    int segment = gl_VertexID / 6;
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
