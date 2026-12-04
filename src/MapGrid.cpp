#include "MapGrid.h"

#include <cmath>

MapGrid::MapGrid(int cellsX, int cellsZ, float tileSize)
    : m_cellsX(cellsX), m_cellsZ(cellsZ), m_tileSize(tileSize) {}

glm::vec3 MapGrid::Min() const {
    return glm::vec3(-static_cast<float>(m_cellsX) * m_tileSize * 0.5F, 0.0F,
                     -static_cast<float>(m_cellsZ) * m_tileSize * 0.5F);
}

glm::vec3 MapGrid::Max() const {
    return glm::vec3(static_cast<float>(m_cellsX) * m_tileSize * 0.5F, 0.0F,
                     static_cast<float>(m_cellsZ) * m_tileSize * 0.5F);
}

glm::vec3 MapGrid::CellCenter(const TileCoord& cell) const {
    const glm::vec3 min = Min();
    return glm::vec3(min.x + (static_cast<float>(cell.x) + 0.5F) * m_tileSize,
                     0.0F,
                     min.z + (static_cast<float>(cell.z) + 0.5F) * m_tileSize);
}

std::optional<TileCoord> MapGrid::WorldToCell(const glm::vec3& point) const {
    const glm::vec3 min = Min();
    const glm::vec3 max = Max();
    if (point.x < min.x || point.x >= max.x ||
        point.z < min.z || point.z >= max.z) {
        return std::nullopt;
    }

    const int x = static_cast<int>(std::floor((point.x - min.x) / m_tileSize));
    const int z = static_cast<int>(std::floor((point.z - min.z) / m_tileSize));
    return TileCoord{x, z};
}
