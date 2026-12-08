#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <optional>
#include <vector>

struct TileCoord {
    int x = 0;
    int z = 0;

    bool operator==(const TileCoord& other) const {
        return x == other.x && z == other.z;
    }
    bool operator!=(const TileCoord& other) const { return !(*this == other); }
};

enum class TileKind { Ground, Build, Path, Start, Goal, Obstacle, Pit, Void };
enum class TileEffect { None, Originium, Heal, Haste };

constexpr bool IsRouteTile(TileKind kind) {
    return kind == TileKind::Path || kind == TileKind::Start || kind == TileKind::Goal;
}

struct Tile {
    TileKind kind = TileKind::Ground;
    float height = 0.0F;
    bool boxAllowed = false;
    TileEffect effect = TileEffect::None;
};

struct TileBounds {
    glm::vec3 min;
    glm::vec3 max;
};

// X/Z form the grid; Y is up. CellCenter returns the top surface center.
class MapGrid {
public:
    static constexpr float kBaseHeight = -0.25F;
    static constexpr float kPitDepth = -0.78F;
    static constexpr float kMinPitHeight = -0.90F;

    MapGrid(int cellsX, int cellsZ, float tileSize);

    int CellsX() const { return m_cellsX; }
    int CellsZ() const { return m_cellsZ; }
    float TileSize() const { return m_tileSize; }
    float TileHalfWidth() const { return m_tileSize * 0.47F; }

    glm::vec3 Min() const;
    glm::vec3 Max() const;
    bool Contains(TileCoord cell) const;
    const Tile& At(TileCoord cell) const;
    void SetTile(TileCoord cell, Tile tile);
    glm::vec3 CellCenter(const TileCoord& cell) const;
    TileBounds BoundsOf(TileCoord cell) const;
    std::optional<TileCoord> WorldToCell(const glm::vec3& point) const;

private:
    std::size_t Index(TileCoord cell) const;

    int m_cellsX;
    int m_cellsZ;
    float m_tileSize;
    std::vector<Tile> m_tiles;
};
