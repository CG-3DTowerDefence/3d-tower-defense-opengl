#include "RouteField.h"

#include <array>

namespace {

constexpr int kUnreachable = -1;
constexpr int kBlocked = -2;
constexpr std::array<TileCoord, 4> kSteps{{{1, 0}, {0, -1}, {0, 1}, {-1, 0}}};

} // namespace

RouteField::RouteField(const MapGrid& grid, TileCoord goal, const std::vector<TileCoord>& boxes,
                       std::optional<TileCoord> candidate)
    : m_width(grid.CellsX()), m_height(grid.CellsZ()),
      m_distance(static_cast<std::size_t>(m_width) * m_height, kBlocked) {
    for (int z = 0; z < m_height; ++z) {
        for (int x = 0; x < m_width; ++x) {
            if (IsRouteTile(grid.At({x, z}).kind)) {
                m_distance[Index({x, z})] = kUnreachable;
            }
        }
    }
    for (const auto box : boxes) {
        m_distance[Index(box)] = kBlocked;
    }
    if (candidate) {
        m_distance[Index(*candidate)] = kBlocked;
    }

    std::vector<TileCoord> queue;
    queue.reserve(m_distance.size());
    queue.push_back(goal);
    m_distance[Index(goal)] = 0;
    for (std::size_t i = 0; i < queue.size(); ++i) {
        const TileCoord cell = queue[i];
        for (const auto step : kSteps) {
            const TileCoord neighbor{cell.x + step.x, cell.z + step.z};
            if (Distance(neighbor) == kUnreachable) {
                m_distance[Index(neighbor)] = Distance(cell) + 1;
                queue.push_back(neighbor);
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

std::optional<TileCoord> RouteField::Next(TileCoord cell) const {
    const int distance = Distance(cell);
    if (distance <= 0) {
        return std::nullopt;
    }
    for (const auto step : kSteps) {
        const TileCoord neighbor{cell.x + step.x, cell.z + step.z};
        if (Distance(neighbor) == distance - 1) {
            return neighbor;
        }
    }
    return std::nullopt;
}
