#pragma once

#include "Camera.h"
#include "Game.h"

#include <glm/glm.hpp>

#include <optional>

struct Ray {
    glm::vec3 origin{0.0F};
    glm::vec3 direction{0.0F, 0.0F, -1.0F};
};

// 把鼠标位置转换成世界空间射线。
// mouseX/mouseY 使用窗口逻辑坐标（GLFW 的坐标系），内部会换算到帧缓冲像素。
Ray BuildRayFromScreen(const Camera& camera, float mouseX, float mouseY,
                       int windowWidth, int windowHeight,
                       int framebufferWidth, int framebufferHeight);

// 射线与水平面求交。地形接入后，这个函数会被替换成与高度图求交。
std::optional<glm::vec3> IntersectGroundPlane(const Ray& ray,
                                              float groundY = 0.0F);

// Returns the nearest visible tile, including the sides of raised tiles.
// When includeVoid is true (editor mode), rays hitting empty Void slots on the y=0 plane also resolve.
std::optional<TileCoord> PickTile(const Ray& ray, const MapGrid& grid, bool includeVoid = false);
std::optional<TileCoord> PickStructure(const Ray& ray, const Game& game);

struct InspectionHit {
    std::optional<TileCoord> cell;
    std::optional<std::uint32_t> enemy;
};

InspectionHit PickInspection(const Ray& ray, const Game& game);
