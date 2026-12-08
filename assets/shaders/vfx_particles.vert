#version 450 core
struct Particle { vec4 positionKind; vec4 velocityLife; vec4 colorDuration; };
layout(std430,binding=9) readonly buffer Pool { Particle particles[]; };
uniform mat4 uViewProj;
uniform vec3 uRight, uUp;
out vec2 vLocal;
out vec4 vTint;
flat out int vKind;
const vec2 Quad[6] = vec2[](vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(-1,1),vec2(1,-1),vec2(1,1));
void main() {
    Particle p = particles[gl_InstanceID];
    vLocal = Quad[gl_VertexID];
    vKind = int(p.positionKind.w) + 4;
    float life = clamp(p.velocityLife.w / max(p.colorDuration.w, 0.001), 0, 1);
    float size = vKind == 6 ? mix(0.48,0.12,life) : (vKind == 5 ? 0.078 : 0.047);
    if (vKind == 8) size = mix(0.14,0.055,life);
    vec3 position = p.positionKind.xyz + size * (uRight*vLocal.x + uUp*vLocal.y);
    vTint = vec4(p.colorDuration.rgb, life * (vKind == 6 ? 0.37 : 0.93));
    gl_Position = life > 0.0 ? uViewProj * vec4(position,1) : vec4(2,2,2,1);
}
