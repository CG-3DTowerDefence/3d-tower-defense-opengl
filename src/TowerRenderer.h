#pragma once

#include "MapGrid.h"
#include "Mesh.h"
#include "Shader.h"
#include "TowerSystem.h"

#include <glm/glm.hpp>

// 用单位立方体绘制已建塔和拖动中的幽灵塔。
class TowerRenderer {
public:
    TowerRenderer();

    void Draw(const TowerSystem& towers, const MapGrid& grid, Shader& shader) const;

    void DrawGhost(const TowerDefinition& definition, const glm::vec3& cellCenter,
                   bool valid, Shader& shader) const;

private:
    Mesh m_unitCube;
};
