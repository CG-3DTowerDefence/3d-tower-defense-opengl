#pragma once
// 渲染层只读快照：仅依赖 TowerCombatTypes.h 与 glm，零 OpenGL 依赖。
// 渲染层每帧调用 Game::Collect* 填充并复用自己持有的缓冲区，绝不反写逻辑状态。
#include "TowerCombatTypes.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace td {

enum class CombatVfxKind : std::uint8_t {
    MedicHealBeam,
    CasterSkillBeam,
    DefenderRecall,
    SpecialistWallSlam,
    SteedImpact,
    // Phase 2D-1a: #01 Sniper / #03 Guard / #04 Defender read-only combat events
    SniperPierceBeam,
    SniperPierceHit,
    GuardSkillBurst,
    GuardSwordWave,
    DefenderSkillWave,
    DefenderHealPulse,
    // Phase 2D-1b: #05 Vanguard / #06 Medic / #07 Supporter / #08 Specialist read-only combat events
    VanguardSlamWave,
    VanguardSkillCall,
    MedicSkillBurst,
    MedicCleanse,
    SupporterAttackRipple,
    SupporterSkillWave,
    SpecialistWindWave,
    SpecialistPitVortex,
    // Phase 2D-2: Enemy & destructible obstacle read-only combat events
    EnemyDeath,            // slotIndex: 0=Normal, 1=FrozenShatter, 2=VoidSwallow, 3=PillarCrush
    EnemyOriginiumTick,    // Permanent Originium floor corrosion DoT tick
    TowerBurnTick,         // E1-B Burn DoT tick on tower
    EnemyRangedShot,       // B4/E3 ranged projectile streak (flags: kVariant = heavy E3 spear)
    EnemySplitBurst,       // E1_Split / legacy sheep death mitosis
    EnemyExplodeBurst,     // E1_Explode detonation (normal.x = explodeRadius, flags: kVariant = applies burn)
    EnemyOpeningStrike,    // E4 stealth ambush opening strike
    EnemyExecuteStrike,    // E5 charged execution completion
    EnemyExecuteInterrupt, // E5 charged execution interrupted
    EnemyRefractionShatter,// E6 arts-refraction barrier shattered
    EnemyMeleeSplash,      // E7 orthogonal melee splash cross wave
    EnemyOverloadBurst,    // E8 warmup -> permanent overload ignition
    EnemyCarrierUnload,    // E10 carrier passenger unload wave
    EnemyDeflectTrigger,   // E11 3D distance deflection triggered (normal = toward attacker)
    ObstacleHit,           // slotIndex: 0=Pillar, 1=BreachableRock, 2=Box; flags: kCritical=unstable/0 HP
    ObstacleBreak,         // slotIndex: 0=Pillar, 1=BreachableRock, 2=Box; normal = fall/smash dir
};

struct CombatVisualEvent {
    static constexpr std::uint8_t kCritical = 1;
    static constexpr std::uint8_t kSkill = 2;
    static constexpr std::uint8_t kVariant = 4; // Mode/variant bit (e.g. Caster Focus vs Disperse)
    CombatVfxKind kind = CombatVfxKind::MedicHealBeam;
    EntityId sourceId = kInvalidEntity;
    EntityId targetId = kInvalidEntity;
    glm::vec3 startPos{0.0F};
    glm::vec3 endPos{0.0F};
    glm::vec3 normal{0.0F, 1.0F, 0.0F};
    float spawnSimTime = 0.0F;
    float durationSec = 0.0F;
    std::uint8_t slotIndex = 0;
    std::uint8_t flags = 0;
};

// #02 术士：单只卡尔顿幽灵猫渲染快照（停靠时由母塔网格绘制，出击时隐藏母塔节点改绘独立猫）
struct CasterDroneSnapshot {
    EntityId  ownerId     = kInvalidEntity;
    uint8_t   slotIndex   = 0;     // 0..2 对应 Socket_Drone_Dock_1..3
    glm::vec3 worldPos{ 0.0f };    // 目标部署位置（渲染层按 flightRatio 与真实 Dock 坐标平滑衔接）
    float     yawRad      = 0.0f;
    float     pitchRad    = 0.0f;  // 速度平滑前倾/后仰俯仰角
    float     bankRad     = 0.0f;  // 侧向掠飞倾角
    float     flightRatio = 0.0f;  // 0.0 = 停靠 Dock，1.0 = 完全展开出击
    bool      deployed    = false; // true = 隐藏母塔停靠猫、渲染 drone_carlton_pbr.glb
    bool      attacking   = false;
    bool      focusMode   = false; // true = 集火变体，false = 分散变体
    bool      skillActive = false;
    float     animTimeSec = 0.0f;  // 独立猫自身 24f (0.80s) / 45f (1.50s) 采样时间
    uint8_t   rampStacks  = 0;     // 0..5，供渲染层拉高 *_Socket_Halo 星夜紫 Bloom
    bool      hasBeam     = false; // 独立猫 10f (0.333s) 施法光束窗口激活
    float     beamAge     = 0.0f;  // 0..1 施法光束生命周期进度
    glm::vec3 targetPos{ 0.0f };   // 施法光束落点（实时追踪锁定目标）
};

// #05 先锋：在途棱晶幻影战马快照（渲染层复用骑士网格并设 hideBaseStatic = true）
struct PhantomSteedSnapshot {
    EntityId      ownerId      = kInvalidEntity;
    glm::vec3     worldPos{ 0.0f };
    float         yawRad       = 0.0f;
    bool          isSkillSteed = false;
    float         lifeRatio    = 0.0f; // 剩余路程比例，1.0 -> 0.0
    std::uint64_t steedKey     = 0;    // 稳定槽位键（供 MotionSlotCache 做 TAA prevModel 分流）
    std::uint8_t  horseIndex   = 0;    // 0..3（千骑分道错相与可读性分层）
    float         animTimeSec  = 0.0f; // 奔驰动画采样时间（严格绑 AnimationTime）
};
inline constexpr float kPhantomSteedTravelSec = 0.42F;

// #04 重装：禾田地表微光快照（多来源同格已在逻辑层去重合并）
struct GoldenTileSnapshot {
    int   cellX       = 0;
    int   cellZ       = 0;
    float tileHeight  = 0.0f;
    bool  lingering   = false; // 撤退残留 4.0s 期间渐隐
    float lingerRatio = 1.0f;
};

struct TowerAnimSelection {
    const char* trackName = "Idle";
    float       sampleTimeSec = 0.0f;
    bool        loop = true;
};

// 将无头逻辑状态映射为精确的 GLB NLA 轨道名与采样时间
inline TowerAnimSelection SelectTowerAnimation(const TowerCombatState& t) {
    // 1. 技能起势 / 爆发
    if (t.state == TowerState::SkillStart) {
        switch (t.cls) {
            case TowerClass::Guard:
            case TowerClass::Defender:
            case TowerClass::Medic:
                return { "Skill_Start", t.animTimeSec, false };
            case TowerClass::Specialist:
                return { (t.activeSkillMode == TowerMode::Specialist_Pull) ? "Skill_Pull" : "Skill_Push",
                         t.animTimeSec, false };
            default:
                return { "Skill", t.animTimeSec, false };
        }
    }

    // 2. 近卫收刀
    if (t.state == TowerState::SkillEnd) {
        return { "Skill_End", t.animTimeSec, false };
    }

    // 3. 普攻 / 治疗
    if (t.state == TowerState::Attacking) {
        if (t.cls == TowerClass::Sniper) {
            if (t.skillActive) return { "Skill", t.animTimeSec, false };
            if (t.mode == TowerMode::Sniper_Fan)    return { "Attack_Triple",  t.animTimeSec, false };
            if (t.mode == TowerMode::Sniper_Pierce) return { "Attack_Charged", t.animTimeSec, false };
            return { "Attack_Single", t.animTimeSec, false };
        }
        if (t.cls == TowerClass::Specialist) {
            return { (t.mode == TowerMode::Specialist_Pull) ? "Attack_Pull" : "Attack_Push",
                     t.animTimeSec, false };
        }
        return { "Attack", t.animTimeSec, false };
    }

    // 4. 近卫特例：技能激活期遇攻击空窗时，定格在 Combat 架势（Skill_Start 末帧），严禁回退播 Idle
    if (t.cls == TowerClass::Guard && t.skillActive) {
        return { "Skill_Start", FrameToSec(15), false };
    }

    // 5. 默认 Idle 循环
    return { "Idle", t.animTimeSec, true };
}

// UI 与部署栏只读快照
struct ClassRedeploySnapshot {
    TowerClass cls          = TowerClass::Sniper;
    int        deployCost   = 0;
    float      remainingSec = 0.0f; // 0.0 表示就绪可部署
    float      reducedSec   = 0.0f; // 本轮已被先锋悬赏缩减的秒数 (0..4)
};

// ---------------------------------------------------------------------------
// 阶段 2A：渲染层姿态缓存契约（无 GL 依赖，由渲染器持有并按 EntityId 维护）
// ---------------------------------------------------------------------------
// 单座 M1 塔的姿态缓存：animator 只读求值 + 上一帧节点世界矩阵（TAA 速度缓冲）。
struct TowerVisualCache {
    std::vector<glm::mat4> prevNodeWorlds;
    float curYawRad      = 0.0f;
    float curBowRollRad  = 0.0f;
    float curShieldScale = 1.0f;
    bool  initialized    = false;
};

// 敌人渲染实例的历史：teleportGeneration 变化时截断速度缓冲，消除回弹/传送拉丝。
struct EnemyVisualHistory {
    std::uint32_t lastTeleportGen = 0;
    glm::mat4     prevWorld{ 1.0f };
};

// 返回 true 表示本帧检测到瞬移（渲染层应把 prevWorld 直接对齐到 currWorld）。
inline bool SyncEnemyVisualHistory(EnemyVisualHistory& history,
                                   std::uint32_t teleportGeneration,
                                   const glm::mat4& currWorld) {
    if (history.lastTeleportGen == teleportGeneration) {
        return false;
    }
    history.prevWorld = currWorld;
    history.lastTeleportGen = teleportGeneration;
    return true;
}

// 角度逼近（渲染层平滑转向用；与逻辑层的时间资源无关）
inline float MoveTowardsAngle(float current, float target, float maxDelta) {
    constexpr float kTwoPi = 6.28318530717958647692F;
    float delta = std::fmod(target - current + kTwoPi * 1.5F, kTwoPi) - kTwoPi * 0.5F;
    if (delta > maxDelta) delta = maxDelta;
    if (delta < -maxDelta) delta = -maxDelta;
    return current + delta;
}

inline float MoveTowardsScalar(float current, float target, float maxDelta) {
    if (target > current) return current + std::min(target - current, maxDelta);
    return current - std::min(current - target, maxDelta);
}

} // namespace td
