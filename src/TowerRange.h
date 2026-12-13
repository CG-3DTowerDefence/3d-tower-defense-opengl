#pragma once
// 八职业无头朝向格阵单一事实源：零堆分配、零 OpenGL/GLFW/ImGui 依赖。
// 无头战斗索敌与未来 Phase 2C 地砖高亮共用本模块，保证“亮哪几格就打哪几格”。
#include "MapGrid.h"
#include "TowerCombatTypes.h"
#include "TowerPattern.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>

namespace td {

constexpr std::size_t kMaxTowerRangeCells = 32;
constexpr std::size_t kMaxVanguardStampedeCells = 8;
constexpr float kVanguardStampedeMaxStepDeltaH = 0.35F;
constexpr float kCasterTetherExpandCells = 1.5F;
constexpr float kCasterTetherMaxDeltaY = 3.0F;

// 8 职业 .glb 资产本地正面校准表（全 8 塔与独立猫经 glTF Socket/关键帧实测均为局部 -Z 正面，
// 相对 FacingToYaw 的 +Z 基准统一叠加 +π；保留逐职业槽位便于未来个别资产微调）。
inline constexpr float ClassModelYawOffset(TowerClass cls) {
    switch (cls) {
        case TowerClass::Sniper:     return kFacingPi;
        case TowerClass::Caster:     return kFacingPi;
        case TowerClass::Guard:      return kFacingPi;
        case TowerClass::Defender:   return kFacingPi;
        case TowerClass::Vanguard:   return kFacingPi;
        case TowerClass::Medic:      return kFacingPi;
        case TowerClass::Supporter:  return kFacingPi;
        case TowerClass::Specialist: return kFacingPi;
        case TowerClass::Count:      break;
    }
    return kFacingPi;
}

// 权威 8 职业世界旋转角：虚影、落位实体塔、战马与 Socket 挂点共用同一换算。
inline constexpr float ClassFacingToYaw(TowerClass cls, Facing facing) {
    return FacingToYaw(facing) + ClassModelYawOffset(cls);
}

struct LocalTileOffset {
    std::int8_t forward = 0; // 沿朝向正前方为正
    std::int8_t right = 0;   // 面向正前方时右手侧为正
};

// 权威局部坐标 -> 世界格坐标唯一换算（与 TowerPattern.h::ForwardStep 右手系一致）。
inline constexpr TileCoord LocalToWorldCell(TileCoord origin, Facing facing, LocalTileOffset offset) {
    const TileCoord fwd = ForwardStep(facing);
    const TileCoord right{-fwd.z, fwd.x};
    return {origin.x + fwd.x * static_cast<int>(offset.forward) + right.x * static_cast<int>(offset.right),
            origin.z + fwd.z * static_cast<int>(offset.forward) + right.z * static_cast<int>(offset.right)};
}

// 权威世界格坐标 -> 局部坐标唯一逆换算。
inline constexpr LocalTileOffset WorldDeltaToLocal(TileCoord origin, Facing facing, TileCoord cell) {
    const TileCoord fwd = ForwardStep(facing);
    const int dx = cell.x - origin.x;
    const int dz = cell.z - origin.z;
    return {static_cast<std::int8_t>(dx * fwd.x + dz * fwd.z),
            static_cast<std::int8_t>(-dx * fwd.z + dz * fwd.x)};
}

struct TowerRangeSpec {
    const LocalTileOffset* offsets = nullptr;
    std::size_t count = 0;
    float maxDeltaY = 1.6F;
    bool isGlobal = false;   // 辅助技能期全图凛冬/脉冲
    bool groundOnly = false; // 仅地面目标（先锋/特种）
    bool alliesOnly = false; // 仅友方塔目标（医疗）
};

// O(1) 获取静态格阵描述符（纯常量表，零分配）。
// 注：近卫蛰伏期仍返回 3x3 解放格阵供部署选向，战斗侧须单独保持蛰伏不攻击。
TowerRangeSpec GetTowerRangeSpec(TowerClass cls, TowerMode mode, bool skillActive = false);

// 零分配填充世界格阵到调用方固定缓冲；grid != nullptr 时自动按 MapGrid::Contains 裁剪越界格。
// 战斗侧传 clipVoid = false（允许对飞越 Void 上空的空军生效），地砖渲染传 clipVoid = true。
std::size_t FillTowerRangeCells(TowerClass cls,
                                TowerMode mode,
                                TileCoord origin,
                                Facing facing,
                                bool skillActive,
                                const MapGrid* grid,
                                TileCoord* outCells,
                                std::size_t maxOutCells,
                                bool clipVoid = false);

// 零分配预演 #05 先锋千骑沿路出击路径（最多 8 格）：
// 首步沿朝向切入 IsGroundWalkable 且 |Δh| <= 0.35F 的道路，
// 后续优先直行、遇非道路正交顺弯不回头、左右均通优先右手侧；无合法路安全返回 0。
std::size_t FillVanguardStampedeCells(TileCoord origin,
                                      Facing facing,
                                      const MapGrid& grid,
                                      TileCoord* outCells,
                                      std::size_t maxOutCells);

// 格心命中判定（适用于友方塔/石柱等格对齐实体；自动裁剪越界格）。
bool IsCellInTowerRange(TowerClass cls,
                        TowerMode mode,
                        TileCoord origin,
                        Facing facing,
                        bool skillActive,
                        const MapGrid& grid,
                        TileCoord cell);

// 连续世界坐标点/圆命中判定（格阵 AABB x 目标水平碰撞圆 + |Δy| + 越界裁剪，零分配）。
// 敌人建议传 targetRadiusXZ = Game::kEnemyHalfWidth (0.23F)；格心实体传 0.0F。
bool IsTargetInTowerRange(TowerClass cls,
                          TowerMode mode,
                          TileCoord origin,
                          Facing facing,
                          bool skillActive,
                          const MapGrid& grid,
                          const glm::vec3& towerBase,
                          const glm::vec3& targetPos,
                          float targetRadiusXZ,
                          bool isFlying);

// #02 术士预留只读接口：独立猫圆柱牵引区（在母塔 3x4 格阵基础上水平外扩 1.5 格，|Δy| <= 3.0F）。
bool IsPointInCasterTetherCylinder(TileCoord origin,
                                   Facing facing,
                                   const MapGrid& grid,
                                   const glm::vec3& towerBase,
                                   const glm::vec3& targetPos,
                                   float targetRadiusXZ = 0.0F);

} // namespace td
