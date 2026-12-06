#include "ResonanceField.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr std::array<TileCoord, 4> kNeighbors{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

TileCoord Neighbor(TileCoord cell, TileCoord offset) {
    return {cell.x + offset.x, cell.z + offset.z};
}

std::size_t Index(const MapGrid& grid, TileCoord cell) {
    return static_cast<std::size_t>(cell.z) * grid.CellsX() + cell.x;
}

bool EligibleFloor(const MapGrid& grid, TileCoord cell) {
    if (!grid.Contains(cell)) {
        return false;
    }
    const auto& tile = grid.At(cell);
    return tile.height == 0.0F &&
           (tile.kind == TileKind::Ground || tile.kind == TileKind::Build || tile.kind == TileKind::Path);
}

} // namespace

const ResonanceTile& ResonanceField::At(const MapGrid& grid, TileCoord cell) const {
    return m_tiles[Index(grid, cell)];
}

bool ResonanceField::Has(const MapGrid& grid, TileCoord cell) const {
    return grid.Contains(cell) && At(grid, cell).nextSpread.has_value();
}

float ResonanceField::Progress(const MapGrid& grid, TileCoord cell) const {
    if (!Has(grid, cell)) {
        return 0.0F;
    }
    const double remaining = *At(grid, cell).nextSpread - m_time;
    return static_cast<float>(std::clamp(1.0 - remaining / kSpreadSeconds, 0.0, 1.0));
}

void ResonanceField::Reset(const MapGrid& grid, const TileCoord* seeds, std::size_t count) {
    m_tiles.assign(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ(), {});
    m_count = 0;
    m_time = 0.0;
    for (std::size_t i = 0; i < count && m_count < kMaxCells; ++i) {
        const auto cell = seeds[i];
        if (EligibleFloor(grid, cell) && !Has(grid, cell)) {
            m_tiles[Index(grid, cell)].nextSpread = kSpreadSeconds;
            ++m_count;
        }
    }
}

void ResonanceField::Restart(const MapGrid& grid, TileCoord cell) {
    if (Has(grid, cell)) {
        m_tiles[Index(grid, cell)].nextSpread = m_time + kSpreadSeconds;
    }
}

void ResonanceField::Update(const MapGrid& grid, float seconds, bool playing, const Query& query) {
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            auto& tile = m_tiles[Index(grid, cell)];
            tile.washRemaining = std::max(0.0F, tile.washRemaining - seconds);
            if (tile.nextSpread && query(cell).flooded) {
                tile = {std::nullopt, 0.0, kWashSeconds};
                --m_count;
            }
        }
    }
    if (playing) {
        m_time += seconds;
        if (m_count > 0) {
            Spread(grid, m_time, query);
        }
    }
}

void ResonanceField::Spread(const MapGrid& grid, double until, const Query& query) {
    const int width = grid.CellsX();
    const auto cellOf = [width](std::size_t index) {
        return TileCoord{static_cast<int>(index % width), static_cast<int>(index / width)};
    };

    const auto canSpreadTo = [&](TileCoord cell) {
        if (!EligibleFloor(grid, cell) || Has(grid, cell)) {
            return false;
        }
        const auto rules = query(cell);
        return !rules.blocksSpread && !rules.flooded;
    };
    // Process the oldest source first. A newborn cell gets a full interval before it can spread.
    while (m_count < kMaxCells) {
        auto source = m_tiles.size();
        double firstDue = until;
        for (std::size_t index = 0; index < m_tiles.size(); ++index) {
            const auto due = m_tiles[index].nextSpread;
            if (!due || *due > firstDue) {
                continue;
            }
            const auto cell = cellOf(index);
            if (!query(cell).suppressesSource &&
                std::any_of(kNeighbors.begin(), kNeighbors.end(), [&](TileCoord offset) {
                    return canSpreadTo(Neighbor(cell, offset));
                })) {
                source = index;
                firstDue = *due;
            }
        }
        if (source == m_tiles.size()) {
            break;
        }
        const double next = firstDue + kSpreadSeconds;
        m_tiles[source].nextSpread = next;
        for (const auto offset : kNeighbors) {
            const auto cell = Neighbor(cellOf(source), offset);
            if (m_count < kMaxCells && canSpreadTo(cell)) {
                m_tiles[Index(grid, cell)] = {next, firstDue, 0.0F};
                ++m_count;
            }
        }
    }
    // Sources with no eligible neighbor still keep their normal cadence.
    for (std::size_t index = 0; index < m_tiles.size(); ++index) {
        auto& due = m_tiles[index].nextSpread;
        if (!due) {
            continue;
        }
        if (query(cellOf(index)).suppressesSource) {
            due = until + kSpreadSeconds;
        } else if (*due <= until) {
            const double elapsed = std::fmod(until - *due, kSpreadSeconds);
            due = until + (kSpreadSeconds - elapsed);
        }
    }
}
