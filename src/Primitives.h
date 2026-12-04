#pragma once

#include "Mesh.h"

// 生成以原点为中心、位于 y = 0 平面的网格线。
// cellsX 沿 X 方向（屏幕横向），cellsZ 沿 Z 方向（屏幕纵深）。
Mesh CreateGridMesh(int cellsX, int cellsZ, float tileSize);

// 生成以原点为中心、边长为 2 * halfExtent 的彩色立方体。
Mesh CreateCubeMesh(float halfExtent);

// 生成平铺在 y = 0 平面上、边长为 tileSize 的单个格子高亮面。
Mesh CreateCellHighlightMesh(float tileSize);
