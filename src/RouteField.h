#pragma once

#include "LevelMap.h"
#include "MapGrid.h"

#include <optional>
#include <cstdint>
#include <vector>

enum class RoutePolicy { Normal, Breacher };

// Four-connected shortest-path distances from the goal over designated route tiles,
// enforcing walkable elevation step limits and supporting directed cross-height portal edges.
class RouteField {
public:
    static constexpr float kMaxWalkableStep = 0.35F;

    RouteField(const MapGrid& grid, TileCoord goal, const std::vector<TileCoord>& boxes,
               std::optional<TileCoord> candidate = std::nullopt,
               const std::vector<PortalPair>& portals = {});
    RouteField(const MapGrid& grid, const std::vector<TileCoord>& goals,
               const std::vector<TileCoord>& boxes,
               std::optional<TileCoord> candidate = std::nullopt,
               const std::vector<PortalPair>& portals = {});

    // The grid dimensions and portals are immutable for the lifetime of a level.
    void Rebuild(const MapGrid& grid, const TileCoord* goals, std::size_t count,
                 const std::vector<TileCoord>& boxes, const std::vector<TileCoord>* rocks,
                 std::optional<TileCoord> candidate = std::nullopt,
                 const std::int16_t* stoneIndex = nullptr,
                 RoutePolicy policy = RoutePolicy::Normal);
    bool ReachesGoal(TileCoord cell) const;
    int DistanceToGoal(TileCoord cell) const;
    std::optional<TileCoord> Next(TileCoord cell) const;

private:
    int Distance(TileCoord cell) const;
    std::size_t Index(TileCoord cell) const;

    int m_width;
    int m_height;
    std::vector<TileCoord> m_queue;
    std::vector<int> m_distance;
    std::vector<float> m_heights;
    std::vector<PortalPair> m_portals;
};
