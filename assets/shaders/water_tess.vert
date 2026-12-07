#version 450 core

layout(location = 0) in vec3 aPosition;

out vec3 vPatchWorldPos;

void main() {
    vPatchWorldPos = aPosition;
}
