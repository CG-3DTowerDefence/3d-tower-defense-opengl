#include "TowerRangePreview.h"

#include <cmath>

namespace {

// forward/across 为相对部署朝向的格偏移：forward 沿朝向为正，across 向右为正。
TileCoord OffsetCell(TileCoord origin, Facing facing, int forward, int across) {
    const TileCoord axis = ForwardStep(facing);
    const TileCoord right{-axis.z, axis.x};
    return {origin.x + axis.x * forward + right.x * across,
            origin.z + axis.z * forward + right.z * across};
}

void PushRect(std::vector<TileCoord>& out, TileCoord origin, Facing facing,
              int forwardFrom, int forwardTo, int acrossAbs) {
    for (int forward = forwardFrom; forward <= forwardTo; ++forward) {
        for (int across = -acrossAbs; across <= acrossAbs; ++across) {
            out.push_back(OffsetCell(origin, facing, forward, across));
        }
    }
}

void PushRadius(std::vector<TileCoord>& out, TileCoord origin, float radius) {
    const int extent = static_cast<int>(radius);
    for (int z = -extent; z <= extent; ++z) {
        for (int x = -extent; x <= extent; ++x) {
            if (static_cast<float>(x * x + z * z) <= radius * radius) {
                out.push_back({origin.x + x, origin.z + z});
            }
        }
    }
}

} // namespace

void CollectTowerRangeCells(td::TowerClass cls,
                            td::TowerMode mode,
                            TileCoord origin,
                            Facing facing,
                            std::vector<TileCoord>& primary,
                            std::vector<TileCoord>& secondary,
                            bool skillActive) {
    primary.clear();
    secondary.clear();
    switch (cls) {
        case td::TowerClass::Sniper:
            if (mode == td::TowerMode::Sniper_Pierce) {
                PushRect(primary, origin, facing, 1, skillActive ? 8 : 5, 0);
            } else {
                PushRadius(primary, origin, 4.5F);
            }
            break;
        case td::TowerClass::Caster:
        case td::TowerClass::Supporter:
            PushRadius(primary, origin, 3.5F);
            break;
        case td::TowerClass::Guard:
            PushRadius(primary, origin, 4.5F); // 拔刀后
            break;
        case td::TowerClass::Defender:
            PushRadius(primary, origin, 1.8F);
            break;
        case td::TowerClass::Vanguard:
            PushRadius(primary, origin, 6.5F);
            if (skillActive) PushRect(secondary, origin, facing, 1, 8, 0);
            break;
        case td::TowerClass::Medic:
            PushRadius(primary, origin, 12.0F);
            break;
        case td::TowerClass::Specialist: {
            const bool pull = mode == td::TowerMode::Specialist_Pull;
            // 主色显示前方中轴，辅色显示推离面或牵引锚点周围两格。
            PushRect(primary, origin, facing, 1, pull ? 3 : 2, 0);
            PushRect(secondary, origin, facing, pull ? -1 : 1, pull ? 3 : 2, pull ? 2 : 1);
            break;
        }
        case td::TowerClass::Count:
            break;
    }
}
