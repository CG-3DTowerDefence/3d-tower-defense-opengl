#include "MapGrid.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

MapGrid::MapGrid(int cellsX, int cellsZ, float tileSize)
    : m_cellsX(cellsX), m_cellsZ(cellsZ), m_tileSize(tileSize) {
    if (cellsX <= 0 || cellsZ <= 0 || !(tileSize > 0.0F) || !std::isfinite(tileSize)) {
        throw std::invalid_argument("Invalid grid dimensions");
    }
    m_tiles.resize(static_cast<std::size_t>(cellsX) * static_cast<std::size_t>(cellsZ));
}

glm::vec3 MapGrid::Min() const {
    return {-static_cast<float>(m_cellsX) * m_tileSize * 0.5F, 0.0F,
            -static_cast<float>(m_cellsZ) * m_tileSize * 0.5F};
}

glm::vec3 MapGrid::Max() const {
    float maxH = 0.0F;
    for (const Tile& t : m_tiles) {
        if (t.kind != TileKind::Void) {
            maxH = std::max(maxH, t.height);
        }
    }
    return {static_cast<float>(m_cellsX) * m_tileSize * 0.5F, maxH,
            static_cast<float>(m_cellsZ) * m_tileSize * 0.5F};
}

bool MapGrid::Contains(TileCoord cell) const {
    return cell.x >= 0 && cell.x < m_cellsX && cell.z >= 0 && cell.z < m_cellsZ;
}

std::size_t MapGrid::Index(TileCoord cell) const {
    if (!Contains(cell)) {
        throw std::out_of_range("Tile outside grid");
    }
    return static_cast<std::size_t>(cell.z) * static_cast<std::size_t>(m_cellsX) +
           static_cast<std::size_t>(cell.x);
}

const Tile& MapGrid::At(TileCoord cell) const {
    return m_tiles[Index(cell)];
}

void MapGrid::SetTile(TileCoord cell, Tile tile) {
    if (tile.kind == TileKind::Void) {
        tile.height = 0.0F;
        tile.boxAllowed = false;
        tile.effect = TileEffect::None;
    } else {
        const float minimum = tile.kind == TileKind::Pit ? kMinPitHeight : 0.0F;
        if (!std::isfinite(tile.height) || tile.height < minimum) {
            throw std::invalid_argument("Invalid tile height");
        }
    }
    m_tiles[Index(cell)] = tile;
}

glm::vec3 MapGrid::CellCenter(const TileCoord& cell) const {
    const glm::vec3 min = Min();
    return {min.x + (static_cast<float>(cell.x) + 0.5F) * m_tileSize,
            At(cell).height,
            min.z + (static_cast<float>(cell.z) + 0.5F) * m_tileSize};
}

TileBounds MapGrid::BoundsOf(TileCoord cell) const {
    const glm::vec3 top = CellCenter(cell);
    const float halfWidth = TileHalfWidth();
    return {{top.x - halfWidth, std::min(kBaseHeight, top.y - 0.10F), top.z - halfWidth},
            {top.x + halfWidth, top.y, top.z + halfWidth}};
}

std::optional<TileCoord> MapGrid::WorldToCell(const glm::vec3& point) const {
    const glm::vec3 min = Min();
    if (!(point.x >= min.x && point.x < -min.x &&
          point.z >= min.z && point.z < -min.z)) {
        return std::nullopt;
    }

    const int x = static_cast<int>(std::floor((point.x - min.x) / m_tileSize));
    const int z = static_cast<int>(std::floor((point.z - min.z) / m_tileSize));
    const TileCoord cell{x, z};
    return Contains(cell) ? std::optional<TileCoord>{cell} : std::nullopt;
}
