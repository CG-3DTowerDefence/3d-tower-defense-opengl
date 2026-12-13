#pragma once

#include "MapGrid.h"

#include <array>
#include <cstdlib>

enum class TowerPreset { Line, Fan, Push, Pull, Slow };
enum class Facing { North, East, South, West };

inline constexpr std::array<Facing, 4> kFacings{
    Facing::North, Facing::East, Facing::South, Facing::West
};
inline constexpr std::array<TowerPreset, 5> kTowerPresets{
    TowerPreset::Line, TowerPreset::Fan, TowerPreset::Push, TowerPreset::Pull, TowerPreset::Slow
};

struct TowerStats {
    const char* name;
    const char* type;
    const char* range;
    int cost;
    int damage;
    int displacementSign = 0;
    int skillRange = 0;
    int blockCount = 0;
    bool canTargetAir = false;
};

inline constexpr TowerStats StatsOf(TowerPreset preset) {
    switch (preset) {
        case TowerPreset::Fan: return {"Fan Tower", "High ground / splash", "Fan: 1 / 3 / 3 tiles", 12, 1, 0, 0, 0, true};
        case TowerPreset::Push: return {"Pusher", "Ground / displacement", "1st tile ahead", 10, 1, 1, 1, 1, false};
        case TowerPreset::Pull: return {"Puller", "Ground / displacement", "2nd tile ahead", 10, 1, -1, 2, 1, false};
        case TowerPreset::Line: return {"Line Tower", "Ground / single target", "Straight line: 4 tiles", 8, 1, 0, 0, 2, false};
        case TowerPreset::Slow: return {"Frost Tower", "Ground / slows target", "Straight line: 3 tiles", 9, 1, 0, 0, 0, true};
    }
    return {"Line Tower", "Ground / single target", "Straight line: 4 tiles", 8, 1, 0, 0, 2, false};
}

inline constexpr std::size_t PresetIndex(TowerPreset preset) {
    return static_cast<std::size_t>(preset);
}

inline constexpr int RetreatRefund(TowerPreset preset) { return StatsOf(preset).cost / 2; }

struct TowerPlacement {
    TileCoord cell;
    TowerPreset preset;
    Facing facing;
};

struct TowerPart {
    glm::vec3 center;
    glm::vec3 size;
};

inline constexpr std::array<TowerPart, 4> kTowerParts{{
    {{0.0F, 0.12F, 0.0F}, {0.70F, 0.24F, 0.70F}},
    {{0.0F, 0.43F, 0.0F}, {0.38F, 0.40F, 0.38F}},
    {{0.0F, 0.64F, 0.16F}, {0.16F, 0.14F, 0.32F}},
    {{0.0F, 0.64F, 0.32F}, {0.26F, 0.19F, 0.08F}}
}};

inline constexpr float kFacingPi = 3.14159265358979323846F;

inline constexpr TileCoord ForwardStep(Facing facing) {
    switch (facing) {
        case Facing::North: return {0, -1};
        case Facing::East: return {1, 0};
        case Facing::South: return {0, 1};
        case Facing::West: return {-1, 0};
    }
    return {0, -1};
}

// 权威朝向角（将模型局部 +Z 旋转至 ForwardStep(facing)）：
// North = π, East = +π/2, South = 0, West = -π/2。
inline constexpr float FacingToYaw(Facing facing) {
    switch (facing) {
        case Facing::North: return kFacingPi;
        case Facing::East: return 0.5F * kFacingPi;
        case Facing::South: return 0.0F;
        case Facing::West: return -0.5F * kFacingPi;
    }
    return kFacingPi;
}

inline glm::vec3 BarrelTip(const TowerPlacement& tower, const MapGrid& grid) {
    const TileCoord forward = ForwardStep(tower.facing);
    return grid.CellCenter(tower.cell) +
           glm::vec3{forward.x * 0.36F, 0.64F, forward.z * 0.36F};
}

// Grid coordinates use X right and Z down in the unrotated top view.
inline bool CoversCell(const TowerPlacement& tower, TileCoord cell) {
    const TileCoord direction = ForwardStep(tower.facing);
    const int dx = cell.x - tower.cell.x;
    const int dz = cell.z - tower.cell.z;
    const int forward = dx * direction.x + dz * direction.z;
    const int across = -dx * direction.z + dz * direction.x;
    const int skillRange = StatsOf(tower.preset).skillRange;
    if (skillRange > 0) {
        return forward == skillRange && across == 0;
    }
    if (tower.preset == TowerPreset::Line || tower.preset == TowerPreset::Slow) {
        return forward >= 1 && forward <= (tower.preset == TowerPreset::Line ? 4 : 3) && across == 0;
    }
    return forward >= 1 && forward <= 3 &&
           std::abs(across) <= (forward == 1 ? 0 : 1);
}
