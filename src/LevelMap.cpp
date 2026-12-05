#include "LevelMap.h"

#include <array>
#include <utility>
#include <vector>

namespace {

constexpr std::array<TileCoord, 6> kMainRoute{{
    kEntryCell, {4, 5}, {4, 2}, {10, 2}, {10, 5}, kGoalCell,
}};
constexpr std::array<TileCoord, 4> kNorthBranch{{{5, 2}, {5, 0}, {9, 0}, {9, 2}}};
constexpr std::array<TileCoord, 4> kSouthBranch{{{10, 5}, {10, 7}, {13, 7}, {13, 5}}};
constexpr std::array<TileCoord, 4> kAdjacent{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
constexpr std::array<TileCoord, 8> kObstacles{{
    {2, 1}, {6, 6}, {7, 6}, {12, 1}, {13, 1}, {14, 7}, {2, 0}, {14, 1},
}};
constexpr std::array<TileCoord, 11> kBoxSites{{
    {4, 4}, {6, 2}, {8, 2}, {5, 1}, {7, 0}, {9, 1},
    {11, 5}, {12, 5}, {10, 6}, {11, 7}, {13, 6},
}};

template <std::size_t N>
void AppendRoute(std::vector<TileCoord>& cells, const std::array<TileCoord, N>& corners) {
    cells.push_back(corners.front());
    for (std::size_t i = 1; i < corners.size(); ++i) {
        TileCoord cell = corners[i - 1];
        const TileCoord end = corners[i];
        while (!(cell == end)) {
            if (cell.x != end.x) {
                cell.x += cell.x < end.x ? 1 : -1;
            } else {
                cell.z += cell.z < end.z ? 1 : -1;
            }
            cells.push_back(cell);
        }
    }
}

} // namespace

MapGrid CreateLevelMap() {
    MapGrid grid(16, 8, 1.0F);
    std::vector<TileCoord> roads;
    AppendRoute(roads, kMainRoute);
    AppendRoute(roads, kNorthBranch);
    AppendRoute(roads, kSouthBranch);
    for (const auto cell : roads) {
        for (const auto offset : kAdjacent) {
            const TileCoord neighbor{cell.x + offset.x, cell.z + offset.z};
            if (grid.Contains(neighbor)) {
                const float height = (neighbor.x + neighbor.z) % 3 == 0 ? 1.0F : 0.0F;
                grid.SetTile(neighbor, {TileKind::Build, height});
            }
        }
    }
    for (const auto cell : kObstacles) {
        grid.SetTile(cell, {TileKind::Obstacle, 0.75F});
    }
    for (const auto cell : roads) {
        grid.SetTile(cell, {TileKind::Path, 0.0F});
    }
    for (const auto cell : kBoxSites) {
        Tile tile = grid.At(cell);
        tile.boxAllowed = tile.kind == TileKind::Path;
        grid.SetTile(cell, tile);
    }
    grid.SetTile(kEntryCell, {TileKind::Start, 0.0F});
    grid.SetTile(kGoalCell, {TileKind::Goal, 0.0F, false, TileEffect::Originium});
    grid.SetTile(kPillarCell, {TileKind::Obstacle, 0.0F});
    grid.SetTile(kPillarAttackCell, {TileKind::Build, 0.0F});
    grid.SetTile(kPitCell, {TileKind::Pit, MapGrid::kPitDepth});
    grid.SetTile(kDisplacementPitCell, {TileKind::Pit, MapGrid::kPitDepth});
    grid.SetTile(kPullDemoCell, {TileKind::Build, 0.0F});
    grid.SetTile(kLandingCell, {TileKind::Build, 0.0F});
    for (const auto& [cell, effect] : std::array<std::pair<TileCoord, TileEffect>, 5>{{
        {kOriginiumTowerCell, TileEffect::Originium}, {kHealTowerCell, TileEffect::Heal},
        {kHasteTowerCell, TileEffect::Haste}, {{7, 2}, TileEffect::Originium},
        {{12, 5}, TileEffect::Haste},
    }}) {
        Tile tile = grid.At(cell);
        tile.effect = effect;
        grid.SetTile(cell, tile);
    }
    return grid;
}
