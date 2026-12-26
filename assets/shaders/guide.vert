#version 450 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
layout(location=2) in vec3 normal;
layout(location=3) in uvec4 joints;
layout(location=4) in vec4 weights;
layout(location=5) in vec2 uv;
uniform mat4 uModel, uViewProjection, uJoints[64];
uniform bool uSkinned;
out vec3 vNormal, vColor;
out vec2 vUv;
void main(){
    mat4 model = uModel;
    if (uSkinned) {
        mat4 skin = mat4(0.0);
        for (int i=0; i<4; ++i) skin += weights[i] * uJoints[joints[i]];
        model *= skin;
    }
    gl_Position = uViewProjection * model * vec4(position,1);
    vNormal = transpose(inverse(mat3(model))) * normal;
    vColor = color;
    vUv = uv;
}
