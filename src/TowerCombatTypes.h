#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace td {

using EntityId = std::uint64_t;
using TowerInstanceId = EntityId;
// Enemy IDs are local 32-bit ordinals. Towers always have a nonzero high word.
constexpr TowerInstanceId TowerHandle(std::uint32_t generation, std::uint32_t slot) {
    return (static_cast<TowerInstanceId>(generation) << 32) | slot;
}
using TileId   = int32_t;

constexpr EntityId kInvalidEntity = 0;
constexpr TileId   kInvalidTile   = -1;
constexpr float    kAnimFps       = 30.0f;

constexpr float FrameToSec(int frameIndex) {
    return static_cast<float>(frameIndex) / kAnimFps;
}

// 帧边界比较容差：状态机用 float 累加推进，dt 累加会有 ~1e-7 级漂移，
// 这里给 0.1ms 的容差，远小于一帧 33.3ms，不会改变"第 N 帧触发"的契约。
constexpr float kTimeEpsilon = 1.0e-4f;

// ============================================================================
// 基础枚举：8 职业、9 模式、地块与状态机
// ============================================================================
enum class TowerClass : uint8_t {
    Sniper = 0,     // #01 狙击 · 萨米复合光灵巨弓
    Caster,         // #02 术士 · 浮游星盘 + 幽灵猫
    Guard,          // #03 近卫 · 须佐浮游臂太刀
    Defender,       // #04 重装 · 大号黍龙泡泡
    Vanguard,       // #05 先锋 · 钻石切面棱晶骑士
    Medic,          // #06 医疗 · 球弧约束仪晶星
    Supporter,      // #07 辅助 · 镂空祈愿摇铃浮灯
    Specialist,     // #08 特种 · 九骨机关折扇
    Count
};

enum class TowerMode : uint8_t {
    Default = 0,
    // 狙击 (3)
    Sniper_Precision,
    Sniper_Fan,
    Sniper_Pierce,
    // 术士 (2)
    Caster_Focus,
    Caster_Disperse,
    // 辅助 (2)
    Supporter_Silence,
    Supporter_Weightless,
    // 特种 (2)
    Specialist_Push,
    Specialist_Pull
};

constexpr TowerMode EffectiveTowerMode(TowerClass cls, TowerMode mode) {
    if (mode != TowerMode::Default) return mode;
    switch (cls) {
        case TowerClass::Sniper: return TowerMode::Sniper_Precision;
        case TowerClass::Caster: return TowerMode::Caster_Disperse;
        case TowerClass::Supporter: return TowerMode::Supporter_Silence;
        case TowerClass::Specialist: return TowerMode::Specialist_Push;
        default: return TowerMode::Default;
    }
}

constexpr TowerMode NextTowerMode(TowerClass cls, TowerMode mode) {
    switch (EffectiveTowerMode(cls, mode)) {
        case TowerMode::Sniper_Precision: return TowerMode::Sniper_Fan;
        case TowerMode::Sniper_Fan: return TowerMode::Sniper_Pierce;
        case TowerMode::Sniper_Pierce: return TowerMode::Sniper_Precision;
        case TowerMode::Caster_Focus: return TowerMode::Caster_Disperse;
        case TowerMode::Caster_Disperse: return TowerMode::Caster_Focus;
        case TowerMode::Supporter_Silence: return TowerMode::Supporter_Weightless;
        case TowerMode::Supporter_Weightless: return TowerMode::Supporter_Silence;
        case TowerMode::Specialist_Push: return TowerMode::Specialist_Pull;
        case TowerMode::Specialist_Pull: return TowerMode::Specialist_Push;
        default: return TowerMode::Default;
    }
}

enum class TileKind : uint8_t {
    Ground = 0,
    Fence,
    HighGround,
    Void,
    Wall
};

enum class TowerState : uint8_t {
    Idle = 0,
    Morphing,      // 模式切换硬直（不受严寒攻速惩罚）
    Attacking,     // 常态普攻/治疗（受 attackProgress 攻速缩放）
    SkillStart,    // 技能起势（不受严寒攻速惩罚）
    SkillActive,   // 技能持续态（近卫/重装/医疗/辅助/狙击/术士）
    SkillEnd       // 技能收势（近卫收刀）
};

// ============================================================================
// 八职业静态冻结契约表（30 FPS，0 起始帧）
// ============================================================================
struct TowerStaticSpec {
    bool  allowGround;
    bool  allowFence;
    bool  allowHighGround;
    int   groundBlock;        // 普通地面格常态阻挡（围栏/高台固定为 0）
    int   skillGroundBlock;   // 技能期地面阻挡（近卫 0 -> 2）
    float morphDurationSec;   // 狙击 0.60s，其余可切职业 0.50s，不可切 0.0s
    float attackIntervalSec;  // 逻辑攻击间隔（与动画时长解耦）
    int   attackAnimFrames;   // M1 默认普攻轨道总帧数 N (FrameRange: 0-N)
    int   attackEventFrame;   // M1 默认普攻 0 起始触发帧
    int   skillAnimFrames;    // 技能/起势总帧数
    int   skillEventFrame;    // 技能主触发帧
    float skillDurationSec;   // 技能持续时长（0 表示瞬发/短前摇爆发）
    int   deployCost;         // 部署费用（静态参数的单一真相源）
    int   skillSecondEventFrame = -1; // 次级事件帧：术士 30 / 辅助 38 / 其余 -1
};

constexpr std::array<TowerStaticSpec, static_cast<size_t>(TowerClass::Count)> kTowerSpecs = {{
    // #01 狙击: 高台, 0阻挡, 0.60s切换, Attack_Single 0-30 (12f), Skill 0-30 (12f), 6s, 12 费
    { false, false, true,  0, 0, 0.60f, 1.00f, 30, 12, 30, 12,  6.0f, 12 , -1 },
    // #02 术士: 高台, 0阻挡, 0.50s切换, 母塔 Attack 0-48 (16f), Skill 0-48 (15f/30f), 6s, 14 费
    { false, false, true,  0, 0, 0.50f, 1.60f, 48, 16, 48, 15,  6.0f, 14 , 30 },
    // #03 近卫: 地面/围栏, 0->2阻挡, Attack 0-38 (14f), Skill_Start 0-15 (10f), 10s, 10 费
    { true,  true,  false, 0, 2, 0.00f, 1.27f, 38, 14, 15, 10, 10.0f, 10 , -1 },
    // #04 重装: 地面/围栏, 3阻挡, Attack 0-42 (18f), Skill_Start 0-24 (16f), 10s, 12 费
    { true,  true,  false, 3, 3, 0.00f, 1.40f, 42, 18, 24, 16, 10.0f, 12 , -1 },
    // #05 先锋: 地面/围栏, 2阻挡, Attack 0-42 (18f), Skill 0-48 (24f), 瞬发, 9 费
    { true,  true,  false, 2, 2, 0.00f, 1.40f, 42, 18, 48, 24,  0.0f,  9 , -1 },
    // #06 医疗: 高台, 0阻挡, Attack 0-42 (17f), Skill_Start 0-30 (12f), 6s, 10 费
    { false, false, true,  0, 0, 0.00f, 1.40f, 42, 17, 30, 12,  6.0f, 10 , -1 },
    // #07 辅助: 高台, 0阻挡, 0.50s切换, Attack 0-48 (14f), Skill 0-60 (16f/38f), 6s, 11 费
    { false, false, true,  0, 0, 0.50f, 1.60f, 48, 14, 60, 16,  6.0f, 11 , 38 },
    // #08 特种: 全地形, 地面2阻挡, 0.50s切换, Attack_Push 0-30 (8f), Skill 0-36 (10f), 瞬发, 11 费
    { true,  true,  true,  2, 2, 0.50f, 2.00f, 30,  8, 36, 10,  0.0f, 11 , -1 },
}};

// M2：普攻轨道总帧数与主触发帧随模式变化（狙击三模式 / 特种推拉各一套）。
struct AttackTiming {
    int totalFrames;
    int eventFrame;
};

// M3：狙击技能期改用 Skill 轨道（贯穿蓄力 33f -> 12f）
constexpr AttackTiming GetAttackTiming(
    TowerClass cls,
    TowerMode  mode,
    bool       skillActive = false)
{
    if (cls == TowerClass::Sniper) {
        if (skillActive) {
            return { 30, 12 };
        }
        if (mode == TowerMode::Sniper_Fan)    return { 36, 14 };
        if (mode == TowerMode::Sniper_Pierce) return { 54, 33 };
        return { 30, 12 };
    }
    if (cls == TowerClass::Specialist) {
        return { 30, 8 };
    }
    const auto& spec = kTowerSpecs[static_cast<size_t>(cls)];
    return { spec.attackAnimFrames, spec.attackEventFrame };
}

// 狙击箭矢种类（供阶段二按种类选 .glb）
enum class SniperArrowKind : uint8_t { Single = 0, Triple, Charged };

inline bool CanDeployOn(TowerClass cls, TileKind tile) {
    const auto& s = kTowerSpecs[static_cast<size_t>(cls)];
    if (tile == TileKind::Ground)     return s.allowGround;
    if (tile == TileKind::Fence)      return s.allowFence;
    if (tile == TileKind::HighGround) return s.allowHighGround;
    return false;
}

inline int GetEffectiveBlock(TowerClass cls, TileKind deployedTile, bool isSkillActive) {
    if (deployedTile != TileKind::Ground) return 0; // 围栏与高台一律 0 阻挡
    const auto& s = kTowerSpecs[static_cast<size_t>(cls)];
    return isSkillActive ? s.skillGroundBlock : s.groundBlock;
}

// ============================================================================
// 敌人侧：三大零动态分配防永控限制器 + 禾田锚点 + 双刃祈愿
// ============================================================================
struct GoldenTileAnchor {
    EntityId ownerId   = kInvalidEntity;
    TileId   entryTile = kInvalidTile;
    bool     valid     = false;

    void Clear() { ownerId = kInvalidEntity; entryTile = kInvalidTile; valid = false; }
};

struct RecallLimiter {
    float lastRecallTime     = -100.0f;
    float previousRecallTime = -100.0f;

    // 任意连续 10.0s 最多回弹 2 次，两次间隔 >= 3.0s
    bool CanRecall(float nowSec) const {
        if (nowSec - lastRecallTime < 3.0f) return false;
        if (nowSec - previousRecallTime < 10.0f) return false;
        return true;
    }

    void RecordRecall(float nowSec) {
        previousRecallTime = lastRecallTime;
        lastRecallTime     = nowSec;
    }
};

struct FreezeLimiter {
    double windowStart = -100.0;
    float frozenAccum = 0.0f;

    // 6.0s 固定窗口累计冻结上限 1.2s；已冻结时不刷新延长
    float RequestFreezeDuration(double nowSec, float requestedSec, bool alreadyFrozen) {
        if (alreadyFrozen || requestedSec <= 0.0f) return 0.0f;
        if (nowSec - windowStart >= 6.0 - 1.0e-9) {
            windowStart = nowSec;
            frozenAccum = 0.0f;
        }
        const float remaining = 1.2f - frozenAccum;
        if (remaining <= 0.001f) return 0.0f;
        const float granted = std::min(requestedSec, remaining);
        frozenAccum += granted;
        return granted;
    }
};

struct WallSlamLimiter {
    float lastSlamStunTime = -100.0f;

    // 撞墙眩晕全局冷却 2.5s
    bool TryTriggerSlamStun(float nowSec) {
        if (nowSec - lastSlamStunTime < 2.5f) return false;
        lastSlamStunTime = nowSec;
        return true;
    }
};

enum class PrayerMode : uint8_t { None = 0, Silence, Weightless };

struct PrayerStatus {
    PrayerMode mode          = PrayerMode::None;
    float      remainingTime = 0.0f;
    EntityId   sourceId      = kInvalidEntity;
};

// 自主移速乘法叠加 + 20% 保底（与外力位移解耦）
inline float ComputeAutonomousMoveSpeed(
    float baseMoveSpeed,
    bool  winterActive,
    const PrayerStatus& prayer,
    bool  isMovementLocked /* 冻结/眩晕/被阻挡 */)
{
    if (isMovementLocked) return 0.0f;
    float mult = 1.0f;
    if (winterActive) mult *= 0.65f; // 全图凛冬 -35%
    if (prayer.remainingTime > 0.0f) {
        if (prayer.mode == PrayerMode::Silence)    mult *= 0.60f; // 禁律 -40%
        if (prayer.mode == PrayerMode::Weightless) mult *= 1.25f; // 浮律 +25%
    }
    return baseMoveSpeed * std::max(0.20f, mult);
}

// ============================================================================
// 防御塔运行时状态机（无头逻辑驱动，渲染层只读）
// ============================================================================
struct TowerCombatState {
    EntityId   id           = kInvalidEntity;
    TowerClass cls          = TowerClass::Sniper;
    TileKind   deployedTile = TileKind::Ground;
    TowerMode  mode         = TowerMode::Default;
    TowerMode  activeSkillMode = TowerMode::Default;
    TowerState state        = TowerState::Idle;

    float attackCooldown    = 0.0f; // 逻辑攻击间隔倒计时
    float animTimeSec       = 0.0f; // 当前轨道逻辑采样时间（供渲染层只读）
    float stateTimerSec     = 0.0f; // Morphing / SkillActive 倒计时
    float modeSwitchCdSec   = 0.0f; // 1.50s 模式切换冷却
    bool  eventFired        = false; // 当前动作主事件帧是否已结算
    bool  skillActive       = false;
    float sp                = 0.0f; // 技力（近卫为剑意 0~100）
    float maxSp             = 100.0f;
    // M3: 次级事件帧（术士 30f / 辅助 38f）、剑意快照、医疗翡翠晶幕
    bool  secondEventFired  = false;
    float activeChargeRatio = 1.0f;
    float emeraldVeilSec    = 0.0f;
};

struct StepEvents {
    bool attackTriggered = false;
    bool skillTriggered  = false;
    bool skillSecondTriggered = false; // M3 次级技能事件帧
};

// 技能期攻速联动：狙击「精准超载」把逻辑攻击间隔压到一半。
inline float GetEffectiveAttackInterval(const TowerCombatState& t) {
    const auto& spec = kTowerSpecs[static_cast<size_t>(t.cls)];
    if (t.cls == TowerClass::Sniper && t.skillActive &&
        t.activeSkillMode == TowerMode::Sniper_Precision) {
        return spec.attackIntervalSec * 0.5f;
    }
    return spec.attackIntervalSec;
}

// 统一推进单座防御塔状态机（纯无头，零渲染依赖）
inline StepEvents StepTower(
    TowerCombatState& t,
    float dt,
    bool  hasValidTarget,
    bool  winterActive,
    bool  preparing = false)
{
    StepEvents ev{};
    const auto& spec = kTowerSpecs[static_cast<size_t>(t.cls)];

    // 严寒仅影响常态攻速（-20%），不影响技能、切换与时间资源
    const float effectiveAttackSpeed = winterActive ? 0.80f : 1.0f;

    if (t.modeSwitchCdSec > 0.0f) {
        t.modeSwitchCdSec = std::max(0.0f, t.modeSwitchCdSec - dt);
    }
    if (preparing && t.state != TowerState::Morphing) return ev;

    // 技能起势与激活期间暂停技力/剑意自然积累
    const bool pauseSp = (t.state == TowerState::SkillStart || t.skillActive);
    if (!preparing && !pauseSp && t.sp < t.maxSp) {
        t.sp = std::min(t.maxSp, t.sp + dt * 5.0f); // M1 占位充能速率
    }

    // 持续技能倒计时（不受严寒影响）
    if (t.skillActive && spec.skillDurationSec > 0.0f) {
        t.stateTimerSec -= dt;
        if (t.stateTimerSec <= 0.0f) {
            t.skillActive = false;
            if (t.cls == TowerClass::Guard) {
                t.state       = TowerState::SkillEnd;
                t.animTimeSec = 0.0f;
                t.sp          = 0.0f; // 近卫收刀清零剑意
            }
        }
    }

    switch (t.state) {
        case TowerState::Morphing: {
            t.stateTimerSec -= dt;
            if (t.stateTimerSec <= 0.0f) {
                t.state       = TowerState::Idle;
                t.animTimeSec = 0.0f;
            }
            break;
        }
        case TowerState::SkillStart: {
            t.animTimeSec += dt; // 不受严寒缩放
            const float triggerSec = FrameToSec(spec.skillEventFrame);
            if (!t.eventFired && t.animTimeSec + kTimeEpsilon >= triggerSec) {
                t.eventFired      = true;
                ev.skillTriggered = true;
                if (spec.skillDurationSec > 0.0f) {
                    t.skillActive   = true;
                    t.stateTimerSec = spec.skillDurationSec;
                }
            }
            const float totalSec = FrameToSec(spec.skillAnimFrames);
            if (t.animTimeSec + kTimeEpsilon >= totalSec) {
                t.state          = TowerState::Idle;
                t.animTimeSec    = 0.0f;
                t.attackCooldown = 0.0f; // 复位后可立刻进入后续循环
            }
            // M3 次级事件帧（术士 30f / 辅助 38f）：双响脉冲
            if (spec.skillSecondEventFrame >= 0 && !t.secondEventFired &&
                t.animTimeSec + kTimeEpsilon >= FrameToSec(spec.skillSecondEventFrame)) {
                t.secondEventFired      = true;
                ev.skillSecondTriggered = true;
            }
            break;
        }
        case TowerState::SkillEnd: {
            t.animTimeSec += dt;
            if (t.animTimeSec + kTimeEpsilon >= FrameToSec(15)) { // 近卫 Skill_End 0-15
                t.state       = TowerState::Idle;
                t.animTimeSec = 0.0f;
            }
            break;
        }
        case TowerState::Attacking: {
            t.animTimeSec += dt * effectiveAttackSpeed; // 统一攻速缩放
            const AttackTiming timing =
                GetAttackTiming(t.cls, t.skillActive ? t.activeSkillMode : t.mode, t.skillActive);
            const float triggerSec = FrameToSec(timing.eventFrame);
            if (!t.eventFired && t.animTimeSec + kTimeEpsilon >= triggerSec) {
                t.eventFired       = true;
                ev.attackTriggered = true;
            }
            const float totalSec = FrameToSec(timing.totalFrames);
            if (t.animTimeSec + kTimeEpsilon >= totalSec) {
                t.state       = TowerState::Idle;
                t.animTimeSec = 0.0f;
            }
            break;
        }
        case TowerState::Idle:
        case TowerState::SkillActive: {
            if (t.attackCooldown > 0.0f) {
                t.attackCooldown = std::max(0.0f, t.attackCooldown - dt * effectiveAttackSpeed);
            }
            // 近卫常态纯蛰伏不攻击
            const bool canAttack = (t.cls != TowerClass::Guard) || t.skillActive;
            if (canAttack && hasValidTarget && t.attackCooldown <= 0.0f) {
                t.state          = TowerState::Attacking;
                t.animTimeSec    = 0.0f;
                t.eventFired     = false;
                t.attackCooldown = GetEffectiveAttackInterval(t);
            } else {
                t.animTimeSec += dt;
            }
            break;
        }
    }
    return ev;
}

inline bool CanActivateSkill(const TowerCombatState& t) {
    if (t.state == TowerState::Morphing || t.state == TowerState::SkillStart || t.skillActive) {
        return false;
    }
    const float minSp = (t.cls == TowerClass::Guard) ? (t.maxSp * 0.40f) : t.maxSp;
    return t.sp >= minSp;
}

// 手动释放技能：立即打断当前普攻（未达触发帧则取消本次结算）
inline bool TryActivateSkill(TowerCombatState& t) {
    if (!CanActivateSkill(t)) return false;
    if (t.cls != TowerClass::Guard) t.sp = 0.0f;
    if (t.cls == TowerClass::Guard) {
        // 近卫开大瞬间快照剑意比例（0.4~1.0），技能伤害按此线性缩放
        t.activeChargeRatio = std::clamp(t.sp / t.maxSp, 0.4f, 1.0f);
    }
    t.activeSkillMode = t.mode;
    t.state           = TowerState::SkillStart;
    t.animTimeSec     = 0.0f;
    t.eventFired      = false;
    t.secondEventFired = false;
    return true;
}

inline bool CanSwitchTowerMode(const TowerCombatState& t, TowerMode newMode) {
    const auto& spec = kTowerSpecs[static_cast<size_t>(t.cls)];
    if (spec.morphDurationSec <= 0.0f) return false;           // 不可切换职业
    if (t.mode == newMode)             return false;           // 同模式不触发
    if (t.modeSwitchCdSec > 0.0f)      return false;           // 1.50s 冷却中
    if (t.state == TowerState::Morphing ||
        t.state == TowerState::SkillStart ||
        t.state == TowerState::SkillEnd ||
        t.skillActive)                 return false;           // 技能期锁定

    return true;
}

// 模式切换：可切职业进入 Morphing 硬直（不受严寒攻速惩罚）+ 1.50s 切换冷却。
inline bool TrySwitchTowerMode(TowerCombatState& t, TowerMode newMode) {
    if (!CanSwitchTowerMode(t, newMode)) return false;
    t.mode            = newMode;
    t.modeSwitchCdSec = 1.50f;
    t.state           = TowerState::Morphing;
    t.stateTimerSec   = kTowerSpecs[static_cast<size_t>(t.cls)].morphDurationSec;
    t.animTimeSec     = 0.0f;
    t.eventFired      = false;                 // 取消未结算普攻前摇
    return true;
}

} // namespace td
