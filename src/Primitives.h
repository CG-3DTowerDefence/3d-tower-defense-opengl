#pragma once

#include "Mesh.h"

// 生成以原点为中心、位于 y = 0 平面的网格线。
// cellsX 沿 X 方向（屏幕横向），cellsZ 沿 Z 方向（屏幕纵深）。
Mesh CreateGridMesh(int cellsX, int cellsZ, float tileSize);

// 生成边长为 1、以原点为中心的单位立方体。
// 面与面之间用灰度区分，绘制时再乘上 uTint 得到塔的颜色。
Mesh CreateUnitCubeMesh();

// 生成平铺在 y = 0 平面上、边长为 tileSize 的单个格子高亮面（白色，靠 uTint 上色）。
Mesh CreateCellHighlightMesh(float tileSize);
