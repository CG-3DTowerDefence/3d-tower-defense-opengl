#include "TowerRange.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace td {
namespace {

// 3x4 朝前标准格阵：f in [0, 3], r in [-1, 1]（#01 狙击精准、#02 术士）
constexpr std::array<LocalTileOffset, 12> kRectForward3x4{{
    {0, -1}, {0, 0}, {0, 1},
    {1, -1}, {1, 0}, {1, 1},
    {2, -1}, {2, 0}, {2, 1},
    {3, -1}, {3, 0}, {3, 1},
}};

// #01 狙击扇射近宽扇形：f in [0, 1]: r in [-1, 1]；f = 2: r in [-2, 2]
constexpr std::array<LocalTileOffset, 11> kSniperFan{{
    {0, -1}, {0, 0}, {0, 1},
    {1, -1}, {1, 0}, {1, 1},
    {2, -2}, {2, -1}, {2, 0}, {2, 1}, {2, 2},
}};

// #01 狙击贯穿：常态 f in [0, 5], r = 0；超载 f in [0, 8], r = 0
constexpr std::array<LocalTileOffset, 6> kSniperPierceNormal{{
    {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0},
}};
constexpr std::array<LocalTileOffset, 9> kSniperPierceOverload{{
    {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0},
}};

// #03 近卫解放者朝向 3x3：f in [0, 2], r in [-1, 1]
constexpr std::array<LocalTileOffset, 9> kGuardLiberator3x3{{
    {0, -1}, {0, 0}, {0, 1},
    {1, -1}, {1, 0}, {1, 1},
    {2, -1}, {2, 0}, {2, 1},
}};

// #04 重装普攻 / #05 先锋普攻：自身 + 正前 1 格 f in [0, 1], r = 0
constexpr std::array<LocalTileOffset, 2> kSelfAndFront1{{
    {0, 0}, {1, 0},
}};

// #04 重装技能 / #08 特种技能：自身中心 3x3，f in [-1, 1], r in [-1, 1]
constexpr std::array<LocalTileOffset, 9> kCentered3x3{{
    {-1, -1}, {-1, 0}, {-1, 1},
    {0, -1},  {0, 0},  {0, 1},
    {1, -1},  {1, 0},  {1, 1},
}};

// #06 医疗固定 12 格投影 3x4：背后 1 格 + 自身 + 前方 2 格，f in [-1, 2], r in [-1, 1]
constexpr std::array<LocalTileOffset, 12> kMedic3x4{{
    {-1, -1}, {-1, 0}, {-1, 1},
    {0, -1},  {0, 0},  {0, 1},
    {1, -1},  {1, 0},  {1, 1},
    {2, -1},  {2, 0},  {2, 1},
}};

// #07 辅助固定 13 格菱形：|f| + |r| <= 2
constexpr std::array<LocalTileOffset, 13> kSupporterDiamond13{{
    {-2, 0},
    {-1, -1}, {-1, 0}, {-1, 1},
    {0, -2},  {0, -1}, {0, 0}, {0, 1}, {0, 2},
    {1, -1},  {1, 0},  {1, 1},
    {2, 0},
}};

// #08 特种推离正前直推：f in [0, 2], r = 0
constexpr std::array<LocalTileOffset, 3> kSpecialistPushLine{{
    {0, 0}, {1, 0}, {2, 0},
}};

// #08 特种牵引正前长条：f in [0, 3], r = 0
constexpr std::array<LocalTileOffset, 4> kSpecialistPullLine{{
    {0, 0}, {1, 0}, {2, 0}, {3, 0},
}};

bool PointOverlapsCellXZ(const MapGrid& grid, TileCoord cell, const glm::vec3& targetPos, float radiusXZ) {
    const glm::vec3 min = grid.Min();
    const float tileSize = grid.TileSize();
    const float half = 0.5F * tileSize;
    const float cx = min.x + (static_cast<float>(cell.x) + 0.5F) * tileSize;
    const float cz = min.z + (static_cast<float>(cell.z) + 0.5F) * tileSize;
    const float dx = std::max(0.0F, std::abs(targetPos.x - cx) - half);
    const float dz = std::max(0.0F, std::abs(targetPos.z - cz) - half);
    const float r = std::max(0.0F, radiusXZ);
    return dx * dx + dz * dz <= r * r;
}

} // namespace

TowerRangeSpec GetTowerRangeSpec(TowerClass cls, TowerMode mode, bool skillActive) {
    const TowerMode effective = EffectiveTowerMode(cls, mode);
    switch (cls) {
        case TowerClass::Sniper:
            if (effective == TowerMode::Sniper_Fan) {
                return {kSniperFan.data(), kSniperFan.size(), 1.6F, false, false, false};
            }
            if (effective == TowerMode::Sniper_Pierce) {
                if (skillActive) {
                    return {kSniperPierceOverload.data(), kSniperPierceOverload.size(), 1.6F, false, false, false};
                }
                return {kSniperPierceNormal.data(), kSniperPierceNormal.size(), 1.6F, false, false, false};
            }
            return {kRectForward3x4.data(), kRectForward3x4.size(), 1.6F, false, false, false};

        case TowerClass::Caster:
            return {kRectForward3x4.data(), kRectForward3x4.size(), 1.6F, false, false, false};

        case TowerClass::Guard:
            return {kGuardLiberator3x3.data(), kGuardLiberator3x3.size(), 1.2F, false, false, false};

        case TowerClass::Defender:
            if (skillActive) {
                return {kCentered3x3.data(), kCentered3x3.size(), 1.0F, false, false, false};
            }
            return {kSelfAndFront1.data(), kSelfAndFront1.size(), 1.2F, false, false, false};

        case TowerClass::Vanguard:
            return {kSelfAndFront1.data(), kSelfAndFront1.size(), 1.2F, false, true, false};

        case TowerClass::Medic:
            return {kMedic3x4.data(), kMedic3x4.size(), 3.0F, false, false, true};

        case TowerClass::Supporter:
            return {kSupporterDiamond13.data(), kSupporterDiamond13.size(), 3.0F, skillActive, false, false};

        case TowerClass::Specialist:
            if (skillActive) {
                return {kCentered3x3.data(), kCentered3x3.size(), 1.5F, false, true, false};
            }
            if (effective == TowerMode::Specialist_Pull) {
                return {kSpecialistPullLine.data(), kSpecialistPullLine.size(), 1.5F, false, true, false};
            }
            return {kSpecialistPushLine.data(), kSpecialistPushLine.size(), 1.5F, false, true, false};

        case TowerClass::Count:
            break;
    }
    return {};
}

std::size_t FillTowerRangeCells(TowerClass cls,
                                TowerMode mode,
                                TileCoord origin,
                                Facing facing,
                                bool skillActive,
                                const MapGrid* grid,
                                TileCoord* outCells,
                                std::size_t maxOutCells,
                                bool clipVoid) {
    if (outCells == nullptr || maxOutCells == 0) {
        return 0;
    }
    const TowerRangeSpec spec = GetTowerRangeSpec(cls, mode, skillActive);
    std::size_t written = 0;
    for (std::size_t i = 0; i < spec.count && written < maxOutCells; ++i) {
        const TileCoord cell = LocalToWorldCell(origin, facing, spec.offsets[i]);
        if (grid != nullptr) {
            if (!grid->Contains(cell)) {
                continue;
            }
            if (clipVoid && grid->At(cell).kind == ::TileKind::Void) {
                continue;
            }
        }
        outCells[written++] = cell;
    }
    return written;
}

std::size_t FillVanguardStampedeCells(TileCoord origin,
                                      Facing facing,
                                      const MapGrid& grid,
                                      TileCoord* outCells,
                                      std::size_t maxOutCells) {
    if (outCells == nullptr || maxOutCells == 0 || !grid.Contains(origin)) {
        return 0;
    }
    const std::size_t limit = std::min(maxOutCells, kMaxVanguardStampedeCells);
    TileCoord dir = ForwardStep(facing);
    const TileCoord first{origin.x + dir.x, origin.z + dir.z};
    if (!grid.Contains(first)) {
        return 0;
    }
    const Tile& originTile = grid.At(origin);
    const Tile& firstTile = grid.At(first);
    if (!IsGroundWalkable(firstTile.kind) ||
        std::abs(firstTile.height - originTile.height) > kVanguardStampedeMaxStepDeltaH) {
        return 0;
    }

    std::size_t count = 0;
    outCells[count++] = first;
    TileCoord current = first;

    const auto alreadyVisited = [&](TileCoord candidate) {
        if (candidate == origin) {
            return true;
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (outCells[i] == candidate) {
                return true;
            }
        }
        return false;
    };

    while (count < limit) {
        // 优先直行；遇尽头/非道路时检查正交两向且不回头，左右均通优先右手侧。
        const std::array<TileCoord, 3> candidates{{
            dir,
            {-dir.z, dir.x}, // 右转 90°
            {dir.z, -dir.x}, // 左转 90°
        }};
        const float currentHeight = grid.At(current).height;
        bool advanced = false;
        for (const TileCoord stepDir : candidates) {
            const TileCoord next{current.x + stepDir.x, current.z + stepDir.z};
            if (!grid.Contains(next) || alreadyVisited(next)) {
                continue;
            }
            const Tile& nextTile = grid.At(next);
            if (!IsGroundWalkable(nextTile.kind) ||
                std::abs(nextTile.height - currentHeight) > kVanguardStampedeMaxStepDeltaH) {
                continue;
            }
            outCells[count++] = next;
            current = next;
            dir = stepDir;
            advanced = true;
            break;
        }
        if (!advanced) {
            break;
        }
    }
    return count;
}

bool IsCellInTowerRange(TowerClass cls,
                        TowerMode mode,
                        TileCoord origin,
                        Facing facing,
                        bool skillActive,
                        const MapGrid& grid,
                        TileCoord cell) {
    if (!grid.Contains(cell)) {
        return false;
    }
    const TowerRangeSpec spec = GetTowerRangeSpec(cls, mode, skillActive);
    if (spec.isGlobal) {
        return true;
    }
    for (std::size_t i = 0; i < spec.count; ++i) {
        if (LocalToWorldCell(origin, facing, spec.offsets[i]) == cell) {
            return true;
        }
    }
    return false;
}

bool IsTargetInTowerRange(TowerClass cls,
                          TowerMode mode,
                          TileCoord origin,
                          Facing facing,
                          bool skillActive,
                          const MapGrid& grid,
                          const glm::vec3& towerBase,
                          const glm::vec3& targetPos,
                          float targetRadiusXZ,
                          bool isFlying) {
    const TowerRangeSpec spec = GetTowerRangeSpec(cls, mode, skillActive);
    if (spec.groundOnly && isFlying) {
        return false;
    }
    if (spec.isGlobal) {
        return true;
    }
    if (std::abs(targetPos.y - towerBase.y) > spec.maxDeltaY) {
        return false;
    }
    for (std::size_t i = 0; i < spec.count; ++i) {
        const TileCoord cell = LocalToWorldCell(origin, facing, spec.offsets[i]);
        if (!grid.Contains(cell)) {
            continue;
        }
        if (PointOverlapsCellXZ(grid, cell, targetPos, targetRadiusXZ)) {
            return true;
        }
    }
    return false;
}

bool IsPointInCasterTetherCylinder(TileCoord origin,
                                   Facing facing,
                                   const MapGrid& grid,
                                   const glm::vec3& towerBase,
                                   const glm::vec3& targetPos,
                                   float targetRadiusXZ) {
    if (std::abs(targetPos.y - towerBase.y) > kCasterTetherMaxDeltaY) {
        return false;
    }
    const float expandedRadius = kCasterTetherExpandCells * grid.TileSize() + std::max(0.0F, targetRadiusXZ);
    const TowerRangeSpec spec = GetTowerRangeSpec(TowerClass::Caster, TowerMode::Default, false);
    for (std::size_t i = 0; i < spec.count; ++i) {
        const TileCoord cell = LocalToWorldCell(origin, facing, spec.offsets[i]);
        if (!grid.Contains(cell)) {
            continue;
        }
        if (PointOverlapsCellXZ(grid, cell, targetPos, expandedRadius)) {
            return true;
        }
    }
    return false;
}

} // namespace td
