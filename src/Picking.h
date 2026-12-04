#pragma once

#include "Camera.h"

#include <glm/glm.hpp>

#include <optional>

struct Ray {
    glm::vec3 origin{0.0F};
    glm::vec3 direction{0.0F, 0.0F, -1.0F};
};

// 把鼠标位置转换成世界空间射线。
// mouseX/mouseY 是相对于场景视口左上角的逻辑像素坐标；
// viewportWidth/viewportHeight 是场景视口的逻辑尺寸（不含底部 UI）。
// 宽高比的缩放会在 NDC 换算中抵消，因此不需要再乘帧缓冲缩放。
Ray BuildRayFromScreen(const Camera& camera, float mouseX, float mouseY,
                       int viewportWidth, int viewportHeight);

// 射线与水平面求交。地形接入后，这个函数会被替换成与高度图求交。
std::optional<glm::vec3> IntersectGroundPlane(const Ray& ray,
                                              float groundY = 0.0F);
