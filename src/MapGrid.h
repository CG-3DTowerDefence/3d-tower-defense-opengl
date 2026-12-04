#pragma once

#include <glm/glm.hpp>

#include <optional>

struct TileCoord {
    int x = 0;
    int z = 0;
};

// 地图格子的坐标约定：
// - 地图以原点为中心，x 范围 [-halfX, halfX)，z 范围 [-halfZ, halfZ)
// - 格子 (x, z) 的中心是 Min() + ((x + 0.5) * tileSize, 0, (z + 0.5) * tileSize)
class MapGrid {
public:
    MapGrid(int cellsX, int cellsZ, float tileSize);

    int CellsX() const { return m_cellsX; }
    int CellsZ() const { return m_cellsZ; }
    float TileSize() const { return m_tileSize; }

    glm::vec3 Min() const;
    glm::vec3 Max() const;
    glm::vec3 CellCenter(const TileCoord& cell) const;

    // 输入世界空间点，输出所在格子；点在地图外时返回空。
    std::optional<TileCoord> WorldToCell(const glm::vec3& point) const;

private:
    int m_cellsX;
    int m_cellsZ;
    float m_tileSize;
};
