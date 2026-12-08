#version 450 core
layout(binding=0) uniform sampler2D uAccum;
layout(binding=1) uniform sampler2D uReveal;
in vec2 vUV;
out vec4 FragColor;
void main() {
    vec4 accum = texture(uAccum,vUV);
    FragColor = vec4(accum.rgb / max(accum.a,1e-5),1.0-texture(uReveal,vUV).r);
}
