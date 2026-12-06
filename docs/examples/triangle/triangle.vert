#version 450 core

layout (location = 0) in vec3 aPosition;
layout (location = 1) in vec3 aColor;

uniform float uAspect;

out vec3 vColor;

void main() {
    // NDC 的 1 个单位在横向占 W/2 像素、纵向占 H/2 像素。
    // 除以宽高比后，同样的位移在两个方向上占相同像素，形状不会随窗口拉伸。
    // 这正是后续投影矩阵要负责的工作之一，这里先用一个 uniform 演示。
    gl_Position = vec4(aPosition.x / uAspect, aPosition.y, aPosition.z, 1.0);
    vColor = aColor;
}
