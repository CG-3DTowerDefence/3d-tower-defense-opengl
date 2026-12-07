#version 450 core

uniform mat4 uInverseViewProjection;
uniform vec3 uEye;

out vec3 vRay;

void main() {
    const vec2 triangle[3] = vec2[3](vec2(-1, -1), vec2(3, -1), vec2(-1, 3));
    vec2 pos = triangle[gl_VertexID];
    vec4 world = uInverseViewProjection * vec4(pos, 1.0, 1.0);
    vRay = world.xyz - uEye * world.w;
    gl_Position = vec4(pos, 1.0, 1.0);
}
