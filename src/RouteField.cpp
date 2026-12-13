#include "RouteField.h"

#include "CombatCapacity.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr int kUnreachable = -1;
constexpr int kBlocked = -2;
constexpr std::array<TileCoord, 4> kSteps{{{1, 0}, {0, -1}, {0, 1}, {-1, 0}}};

} // namespace

RouteField::RouteField(const MapGrid& grid, TileCoord goal, const std::vector<TileCoord>& boxes,
                       std::optional<TileCoord> candidate, const std::vector<PortalPair>& portals)
    : RouteField(grid, std::vector<TileCoord>{goal}, boxes, candidate, portals) {}

RouteField::RouteField(const MapGrid& grid, const std::vector<TileCoord>& goals,
                       const std::vector<TileCoord>& boxes,
                       std::optional<TileCoord> candidate, const std::vector<PortalPair>& portals)
    : m_width(grid.CellsX()), m_height(grid.CellsZ()),
      m_distance(static_cast<std::size_t>(m_width) * m_height, kBlocked),
      m_heights(static_cast<std::size_t>(m_width) * m_height, 0.0F),
      m_portals(portals) {
    m_queue.reserve(m_distance.size());
    Rebuild(grid, goals.data(), goals.size(), boxes, nullptr, candidate);
}

void RouteField::Rebuild(const MapGrid& grid, const TileCoord* goals, std::size_t count,
                         const std::vector<TileCoord>& boxes, const std::vector<TileCoord>* rocks,
                         std::optional<TileCoord> candidate, const std::int16_t* stoneIndex,
                         RoutePolicy policy) {
    if (grid.CellsX() != m_width || grid.CellsZ() != m_height)
        throw std::logic_error("route workspace size mismatch");
    std::fill(m_distance.begin(), m_distance.end(), kBlocked);
    for (int z = 0; z < m_height; ++z) {
        for (int x = 0; x < m_width; ++x) {
            const Tile& tile = grid.At({x, z});
            const std::size_t idx = Index({x, z});
            m_heights[idx] = tile.height;
            if (IsGroundWalkable(tile.kind) &&
                (policy == RoutePolicy::Breacher || !stoneIndex || stoneIndex[idx] < 0)) {
                m_distance[idx] = kUnreachable;
            }
        }
    }
    auto inBounds = [&](TileCoord cell) {
        return cell.x >= 0 && cell.x < m_width && cell.z >= 0 && cell.z < m_height;
    };
    if (policy == RoutePolicy::Normal) {
        for (const auto box : boxes) if (inBounds(box)) m_distance[Index(box)] = kBlocked;
    }
    if (rocks) {
        for (const auto rock : *rocks) {
            if (inBounds(rock)) m_distance[Index(rock)] = kBlocked;
        }
    }
    if (candidate && inBounds(*candidate)) {
        m_distance[Index(*candidate)] = kBlocked;
    }

    auto& queue = m_queue;
    queue.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const auto goal = goals[i];
        if (Distance(goal) == kUnreachable) {
            CheckedPush(queue, goal);
            m_distance[Index(goal)] = 0;
        }
    }
    for (std::size_t i = 0; i < queue.size(); ++i) {
        const TileCoord cell = queue[i];
        const int cellDist = Distance(cell);
        const float cellH = m_heights[Index(cell)];

        // 1) Standard 4-neighbor walking edges restricted to walkable height difference <= 0.35.
        for (const auto step : kSteps) {
            const TileCoord neighbor{cell.x + step.x, cell.z + step.z};
            // A portal entrance has no walking successors, only its directed exit.
            if (Distance(neighbor) == kUnreachable &&
                std::none_of(m_portals.begin(), m_portals.end(),
                             [neighbor](const PortalPair& p) { return p.entryCell == neighbor; }) &&
                std::abs(m_heights[Index(neighbor)] - cellH) <= kMaxWalkableStep) {
                m_distance[Index(neighbor)] = cellDist + 1;
                CheckedPush(queue, neighbor);
            }
        }

        // 2) Directed portal edges (reverse BFS from goal: exitCell -> entryCell with cost 1).
        for (const auto& portal : m_portals) {
            if (portal.exitCell == cell && Distance(portal.entryCell) == kUnreachable) {
                m_distance[Index(portal.entryCell)] = cellDist + 1;
                CheckedPush(queue, portal.entryCell);
            }
        }
    }
}

std::size_t RouteField::Index(TileCoord cell) const {
    return static_cast<std::size_t>(cell.z) * m_width + cell.x;
}

int RouteField::Distance(TileCoord cell) const {
    if (cell.x < 0 || cell.x >= m_width || cell.z < 0 || cell.z >= m_height) {
        return kBlocked;
    }
    return m_distance[Index(cell)];
}

bool RouteField::ReachesGoal(TileCoord cell) const {
    return Distance(cell) >= 0;
}

int RouteField::DistanceToGoal(TileCoord cell) const {
    return Distance(cell);
}

std::optional<TileCoord> RouteField::Next(TileCoord cell) const {
    const int distance = Distance(cell);
    if (distance <= 0) {
        return std::nullopt;
    }
    for (const auto& portal : m_portals) {
        if (portal.entryCell == cell) {
            if (Distance(portal.exitCell) == distance - 1) return portal.exitCell;
            return std::nullopt;
        }
    }
    const float cellH = m_heights[Index(cell)];
    for (const auto step : kSteps) {
        const TileCoord neighbor{cell.x + step.x, cell.z + step.z};
        if (Distance(neighbor) == distance - 1 &&
            std::abs(m_heights[Index(neighbor)] - cellH) <= kMaxWalkableStep) {
            return neighbor;
        }
    }
    return std::nullopt;
}
