#include "TowerSystem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace {

constexpr std::array<TowerDefinition, kTowerTypeCount> kDefinitions{{
    {TowerType::SingleTarget, "单体塔", 4, 4,
     glm::vec3(0.30F, 0.55F, 1.00F), glm::vec3(0.8F, 1.8F, 0.8F)},
    {TowerType::Splash, "溅射塔", 6, 5,
     glm::vec3(0.95F, 0.55F, 0.20F), glm::vec3(1.1F, 1.2F, 1.1F)},
    {TowerType::Slow, "减速塔", 5, 4,
     glm::vec3(0.70F, 0.45F, 0.95F), glm::vec3(0.9F, 1.6F, 0.9F)},
}};

constexpr float kSellRefundRate = 0.7F;

} // namespace

TowerSystem::TowerSystem(const MapGrid& grid)
    : m_grid(grid),
      m_towers(static_cast<std::size_t>(grid.CellsX() * grid.CellsZ())),
      m_buildable(static_cast<std::size_t>(grid.CellsX() * grid.CellsZ()), true) {}

const TowerDefinition& TowerSystem::Definition(TowerType type) const {
    return kDefinitions[static_cast<std::size_t>(type)];
}

void TowerSystem::Update(float deltaSeconds) {
    if (deltaSeconds <= 0.0F || m_dp >= kDpCap) {
        return;
    }

    m_dpTimer += deltaSeconds;
    while (m_dpTimer >= kDpIntervalSeconds && m_dp < kDpCap) {
        m_dpTimer -= kDpIntervalSeconds;
        ++m_dp;
    }

    if (m_dp >= kDpCap) {
        m_dpTimer = 0.0F;
    }
}

float TowerSystem::RegenProgress() const {
    if (m_dp >= kDpCap) {
        return 1.0F;
    }
    return std::clamp(m_dpTimer / kDpIntervalSeconds, 0.0F, 1.0F);
}

bool TowerSystem::CanAfford(TowerType type) const {
    return m_dp >= Definition(type).cost;
}

PlaceError TowerSystem::CheckPlacement(TowerType type, const TileCoord& cell) const {
    if (!InBounds(cell)) {
        return PlaceError::NotBuildable;
    }

    const int index = Index(cell);
    if (!m_buildable[static_cast<std::size_t>(index)]) {
        return PlaceError::NotBuildable;
    }
    if (m_towers[static_cast<std::size_t>(index)].has_value()) {
        return PlaceError::Occupied;
    }
    if (!CanAfford(type)) {
        return PlaceError::NotEnoughDp;
    }
    return PlaceError::None;
}

std::optional<int> TowerSystem::Place(TowerType type, const TileCoord& cell) {
    if (CheckPlacement(type, cell) != PlaceError::None) {
        return std::nullopt;
    }

    const TowerDefinition& definition = Definition(type);
    m_dp -= definition.cost;

    TowerInstance tower;
    tower.id = m_nextTowerId++;
    tower.type = type;
    tower.cell = cell;
    tower.level = 1;
    tower.investedDp = definition.cost;

    m_towers[static_cast<std::size_t>(Index(cell))] = tower;
    return tower.id;
}

bool TowerSystem::Upgrade(int towerId) {
    TowerInstance* tower = FindTower(towerId);
    if (tower == nullptr || tower->level >= kMaxTowerLevel) {
        return false;
    }

    const TowerDefinition& definition = Definition(tower->type);
    if (m_dp < definition.upgradeCost) {
        return false;
    }

    m_dp -= definition.upgradeCost;
    ++tower->level;
    tower->investedDp += definition.upgradeCost;
    return true;
}

int TowerSystem::SellRefund(int towerId) const {
    const TowerInstance* tower = FindTower(towerId);
    if (tower == nullptr) {
        return 0;
    }

    return static_cast<int>(
        std::floor(static_cast<float>(tower->investedDp) * kSellRefundRate));
}

bool TowerSystem::Sell(int towerId) {
    for (auto& slot : m_towers) {
        if (slot.has_value() && slot->id == towerId) {
            const int refund = SellRefund(towerId);
            m_dp = std::min(m_dp + refund, kDpCap);
            slot.reset();
            return true;
        }
    }
    return false;
}

bool TowerSystem::InBounds(const TileCoord& cell) const {
    return cell.x >= 0 && cell.x < m_grid.CellsX() &&
           cell.z >= 0 && cell.z < m_grid.CellsZ();
}

int TowerSystem::Index(const TileCoord& cell) const {
    return cell.z * m_grid.CellsX() + cell.x;
}

TowerInstance* TowerSystem::FindTower(int towerId) {
    for (auto& slot : m_towers) {
        if (slot.has_value() && slot->id == towerId) {
            return &*slot;
        }
    }
    return nullptr;
}

const TowerInstance* TowerSystem::FindTower(int towerId) const {
    for (const auto& slot : m_towers) {
        if (slot.has_value() && slot->id == towerId) {
            return &*slot;
        }
    }
    return nullptr;
}
