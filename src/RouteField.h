#pragma once

#include "MapGrid.h"

#include <optional>
#include <vector>

// Four-connected shortest-path distances from the goal over designated route tiles.
class RouteField {
public:
    RouteField(const MapGrid& grid, TileCoord goal, const std::vector<TileCoord>& boxes,
               std::optional<TileCoord> candidate = std::nullopt);

    bool ReachesGoal(TileCoord cell) const;
    std::optional<TileCoord> Next(TileCoord cell) const;

private:
    int Distance(TileCoord cell) const;
    std::size_t Index(TileCoord cell) const;

    int m_width;
    int m_height;
    std::vector<int> m_distance;
};
