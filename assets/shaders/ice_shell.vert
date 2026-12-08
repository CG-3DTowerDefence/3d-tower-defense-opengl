#version 450 core
layout(location=0) in vec3 aPosition;
layout(location=2) in vec3 aNormal;
uniform mat4 uModel, uViewProj;
uniform mat3 uNormal;
out vec3 vWorld, vNormal, vLocal;
void main() {
    vWorld = (uModel*vec4(aPosition,1)).xyz;
    vNormal = normalize(uNormal*aNormal);
    vLocal = aPosition;
    gl_Position = uViewProj*vec4(vWorld,1);
}
