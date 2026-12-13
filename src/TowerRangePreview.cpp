#include "TowerRangePreview.h"
#include "TowerRange.h"

#include <array>

void CollectTowerRangeCells(td::TowerClass cls,
                            td::TowerMode mode,
                            TileCoord origin,
                            Facing facing,
                            std::vector<TileCoord>& primary,
                            std::vector<TileCoord>& secondary,
                            bool skillActive) {
    primary.clear();
    secondary.clear();
    std::array<TileCoord, td::kMaxTowerRangeCells> buffer{};
    const std::size_t count = td::FillTowerRangeCells(
        cls, mode, origin, facing, skillActive, nullptr, buffer.data(), buffer.size(), false);
    primary.assign(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(count));
}
