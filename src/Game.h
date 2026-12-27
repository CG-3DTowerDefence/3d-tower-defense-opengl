#pragma once

#include "Environment.h"
#include "BossChallenge.h"
#include "LevelMap.h"
#include "CombatCapacity.h"
#include <string_view>
#include "RouteField.h"
#include "ResonanceField.h"
#include "TowerCombatTypes.h"
#include "OperatorBalance.h"
#include "TowerRenderSnapshot.h"
#include "WaveManager.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// Simulation and level data, independent of GLFW and OpenGL.
class Game {
public:
    static constexpr float kEnemyCenterHeight = 0.30F;
    static constexpr float kEnemyHalfWidth = 0.23F;
    static constexpr int kEnemyHealth = 20;
    static constexpr float kEnemyOriginiumFirstTick = 0.30F;
    static constexpr int kTowerHealth = 10;
    static constexpr float kDeploymentFreezeSeconds = 10.0F;
    static constexpr int kInitialBaseHealth = 50;
    static constexpr int kCheatBaseHealth = 99;
    static constexpr int kInitialCost = 10;
    static constexpr int kMaxCost = 99;
    static constexpr double kLogicStepSeconds = 1.0 / 60.0;
    static constexpr float kRedeploySeconds = 10.0F;
    static constexpr int kMaxBoxes = 3;
    static constexpr float kBoxHalfWidth = 0.36F;
    static constexpr float kBoxHeight = 0.54F;
    static constexpr float kPadHalfWidth = 0.38F;
    static constexpr float kPillarRadius = 0.23F;
    static constexpr float kPillarHeight = 1.84F;
    static constexpr float kRockHalfWidth = 0.38F;
    static constexpr float kRockHeight = 0.50F;
    static constexpr float kPillarFallSeconds = 0.42F;
    static constexpr int kPillarHealth = 6;
    static constexpr float kDisplacementSeconds = 0.24F;
    static constexpr float kPitFallSeconds = 0.40F;
    static constexpr float kDisplacementCooldown = 1.40F;
    static constexpr float kEnemyMeleeInterval = 1.0F;
    static constexpr float kHitFlashSeconds = 0.19F;
    static constexpr float kEnemySpawnBurstSeconds = 0.55F;
    static constexpr float kAirdropSeconds = 0.55F;
    static constexpr float kAirdropDropHeight = 5.5F;
    static constexpr int kLambBurstCount = 3;
    static constexpr double kResonanceSpreadSeconds = ResonanceField::kSpreadSeconds;
    static constexpr double kResonanceFillSeconds = 3.0;
    static constexpr double kResonanceRecoverySeconds = 2.0;
    static constexpr float kResonanceWashSeconds = ResonanceField::kWashSeconds;

    enum class Phase { Build, Wave, Intermission, Victory, Defeat };
    enum class Placement { Allowed, OutsideMap, Blocked, Occupied, WrongHeight, Dark,
                           GameOver, NoSelection, InsufficientCost, Redeploying,
                           BoxSiteRequired, NoBoxes, EnemyOccupied, RouteBlocked,
                           WaterRequired, PadSiteRequired };
    enum class Displacement { Moved, Blocked, TooHeavy, PitImmune, Unavailable };

    // Batch 1 combat skeleton: every damage instance travels as a DamageEvent so
    // the owner of the damage and the origin of the hit are decoupled, and the
    // settlement cause (direct hit / DoT / self bleed / void) stays observable.
    enum class DamageCause { DirectAttack, DotTick, FallDamage, VoidKill, SelfBleed };

    struct DamageEvent {
        td::TowerInstanceId damageOwnerId = 0;
        glm::vec3 damageOriginPos{0.0F};
        float rawAmount = 0.0F;
        DamageType type = DamageType::Physical;
        DamageCause cause = DamageCause::DirectAttack;
        bool countsAsHit = true;
        // M3: 0..1 物理护甲穿透（狙击精准/贯穿超载）
        float armorIgnoreRatio = 0.0F;
    };

    struct Tower {
        TowerPlacement placement;
        float cooldown = 0.0F;
        int health = kTowerHealth;
        int maxHealth = kTowerHealth;
        EnvironmentEffects effects{};
        bool onPad = false;
        bool landedFromPad = false;
        double tileTick = 0.0;
        float skillCooldown = 0.0F;
        float hitFlashRemaining = 0.0F;
        double resonanceCycle = 0.0;
        // Batch 1 combat skeleton.
        std::uint64_t deployOrder = 0; // Monotonic deploy stamp for ranged aggro.
        bool taunting = false;         // Effective taunt flag for ranged aggro.
        float burnRemaining = 0.0F;    // E1-B burn time left in seconds.
        float burnDps = 0.0F;          // E1-B burn arts damage per second.
        float burnDamageAccum = 0.0F;  // Fractional burn carry for integer health.
        // M1 8-class combat. The legacy 5 presets keep m1Combat = false and are
        // driven by the original FireTowers path, so old behaviour is untouched.
        td::TowerClass cls = td::TowerClass::Sniper;
        td::TowerCombatState combat{};
        bool m1Combat = false;
        int paidCost = 0;              // Refund base (legacy == StatsOf(preset).cost).
        float bountyCooldown = 0.0F;   // #05 Vanguard phantom-horse recharge.
        // M2 state: caster focus stacks, golden-tile aura bookkeeping.
        int focusStacks = 0;
        float focusDecayRemaining = 0.0F;
        float goldenSpreadTimer = 0.0F;
        int goldenAttackCounter = 0;
        float goldenHealProgress = 0.0F;
        // Read-only render trace for attacks that settle immediately in combat.
        struct AttackVisual {
            glm::vec3 from{0.0F};
            glm::vec3 to{0.0F};
            float startTime = -1.0F;
        } attackVisual{};
        void CleanseBurn() {
            burnRemaining = 0.0F;
            burnDps = 0.0F;
            burnDamageAccum = 0.0F;
        }
        bool IsBurning() const { return burnRemaining > 0.0F && burnDps > 0.0F; }
        bool IsFrozen() const { return effects.frozenRemaining > 0.0F; }
        bool IsStunned() const { return resonanceCycle >= kResonanceFillSeconds; }
        float ResonanceMeter() const {
            return static_cast<float>(IsStunned()
                ? 1.0 - (resonanceCycle - kResonanceFillSeconds) / kResonanceRecoverySeconds
                : resonanceCycle / kResonanceFillSeconds);
        }
    };

    struct ForcedMotion {
        TileCoord source;
        TileCoord destination;
        glm::vec3 start;
        glm::vec3 end;
        float entryTime;
        float elapsed = 0.0F;
        bool intoPit = false;
        td::TowerInstanceId ownerId = 0;
    };

    struct Enemy {
        std::uint32_t id;
        glm::vec3 position;
        std::optional<TileCoord> movementTarget;
        int health = kEnemyHealth;
        EnemyArchetype archetype = EnemyArchetype::Regular;
        int customMaxHp = 0;
        float customSpeed = 0.0F;
        int customAttack = 0;
        int customGoalDamage = 0;
        float visualScale = 1.0F;
        glm::vec3 colorTint{1.0F, 1.0F, 1.0F};
        std::optional<EnemyVisualVariant> customVisual;
        int templateIndex = -1;
        bool isFlying = false;
        float airdropRemaining = 0.0F;
        float airdropGroundY = 0.0F;
        TileCoord airdropCell{0, 0};
        bool IsAirdropping() const { return airdropRemaining > 0.0F; }
        SpawnPathMode pathMode = SpawnPathMode::FlowField;
        int targetGoalIndex = -1;
        int groupIndex = -1;
        std::size_t nextWaypointIndex = 0;
        float waypointWaitRemaining = 0.0F;
        std::optional<TileCoord> activeGoalCell;
        int MaxHealth() const { return customMaxHp > 0 ? customMaxHp : EnemyStatsOf(archetype).health; }
        EnvironmentEffects effects{};
        float originiumTickRemaining = -1.0F;
        int baseWeight = 1;
        int weightReduction = 0;
        bool pitImmune = false;
        std::optional<ForcedMotion> forced;
        float blockedFeedback = 0.0F;
        std::optional<TileCoord> blockedBy;
        double meleeProgress = 0.0;
        float blockOffset = 0.0F;
        float hitFlashRemaining = 0.0F;
        float slowedRemaining = 0.0F;
        std::uint32_t teleportGeneration = 0;
        // Wave ownership for structured triggers (PreviousWaveCleared / TargetDefeated).
        int waveIndex = -1;
        bool isKeyTarget = false;
        // Death-burst lambs spend this long popping out before they move or block.
        float spawnBurstElapsed = kEnemySpawnBurstSeconds;
        glm::vec3 spawnOrigin{0.0F};
        // Batch 1 combat skeleton.
        int defense = 0;
        int artsResist = 0;
        int hitCountHp = 0;
        int remainingHits = 0;
        float attackRange = 0.0F;
        float attackInterval = 1.5F;
        float rangedCooldown = 0.0F;
        float flightHeight = 0.0F;
        DeathrattleKind deathrattle = DeathrattleKind::None;
        int splitCount = 0;
        int splitTemplateIndex = -1;
        float explodeRadius = 1.5F;
        int explodeDamage = 0;
        float burnDps = 0.0F;
        float burnDuration = 0.0F;
        float selfBleedPctPerSec = 0.0F;
        float selfBleedAccum = 0.0F;
        float moveActivationTime = -1.0F;
        float attackActivationTime = -1.0F;
        float abilityActivationTime = -1.0F;
        bool silenced = false;
        bool deathrattleFired = false;
        td::TowerInstanceId blockedById = 0;
        td::TowerInstanceId lastDamageOwnerId = 0;
        td::TowerInstanceId killingOwnerId = 0;
        DamageCause lastDeathCause = DamageCause::DirectAttack;
        bool HasHitCountHp() const { return hitCountHp > 0; }

        // Batch 2: stealth (E4), charged execution (E5), refraction (E6),
        // overload (E8) and tactical totem auras (E11).
        bool intrinsicStealth = false;
        bool auraStealth = false;
        float openingStrikeMultiplier = 1.0F;
        bool openingStrikeAvailable = false;
        bool CanAffectEnemy() const { return health > 0 && !inStasis; }
        bool CanAcquireEnemy() const { return CanAffectEnemy() && !IsStealthed(); }
        bool IsStealthed() const {
            return !blockedBy.has_value() && (intrinsicStealth || auraStealth);
        }

        float executeChargeSeconds = 0.0F;
        int executeDamage = 0;
        float executeCooldown = 6.0F;
        float executeCooldownRemaining = 0.0F;
        float executeChargeElapsed = 0.0F;
        std::optional<TileCoord> executeTargetCell;
        td::TowerInstanceId executeTargetId = 0;

        int refractionResistBonus = 0;
        bool refractionBroken = false;
        int EffectiveArtsResist() const {
            return std::clamp(artsResist + (refractionBroken ? 0 : refractionResistBonus), 0, 95);
        }

        enum class OverloadState { Dormant, WarmingUp, Active };
        float overloadWarmupSeconds = 0.0F;
        float overloadSpeedMult = 2.5F;
        float overloadAttackSpeedMult = 2.0F;
        OverloadState overloadState = OverloadState::Dormant;
        float overloadWarmupRemaining = 0.0F;
        bool IsOverloaded() const { return overloadState == OverloadState::Active; }

        TotemAuraKind totemAura = TotemAuraKind::None;
        float auraRadius = 0.0F;
        float auraHasteBonus = 0.50F;
        float deflectDistance = 3.0F;
        float deflectReduction = 0.75F;
        // Per-frame aggregate produced by Game::RefreshEnemyAuras().
        float auraHasteApplied = 0.0F;
        bool auraDeflectActive = false;
        float auraDeflectDistance = 3.0F;
        float auraDeflectReduction = 0.75F;

        // Batch 3: spatial linkage. Everything below is fixed-size POD so the
        // Transported / Stasis lifecycle never allocates on the combat path.
        static constexpr int kMaxCarrierPassengers = 4;
        bool canBreachObstacles = false;
        bool meleeSplashOrthogonal = false;
        float meleeSplashMaxDeltaY = 0.75F;
        float breachProgress = 0.0F;
        bool unblockable = false;
        bool transportable = false;
        bool everTransported = false;
        bool inStasis = false;
        std::uint64_t accumulatedStasisTicks = 0;
        // Entry while aboard, release after exit. Boarding is single-use.
        std::uint64_t stasisTransitionTick = 0;
        bool SkipTimers(std::uint64_t tick) const {
            return inStasis || (everTransported && stasisTransitionTick == tick);
        }
        std::uint64_t ActiveTick(std::uint64_t tick) const {
            return (inStasis ? stasisTransitionTick : tick) - accumulatedStasisTicks;
        }
        double ActiveWaveTime(double time) const {
            return time - static_cast<double>(accumulatedStasisTicks) * static_cast<float>(kLogicStepSeconds);
        }
        std::uint32_t carriedById = 0;
        int carrierCapacity = 0;
        float carrierPickupRadius = 0.85F;
        TileCoord unloadCell = kInvalidCell;
        bool unloaded = false;
        std::array<std::uint32_t, kMaxCarrierPassengers> passengers{};
        int passengerCount = 0;
        // Per-enemy age in seconds; ability ticks get one frame of spawn grace.
        float ageSeconds = 0.0F;
        // M1 #05 Vanguard phantom-horse bounty mark.
        td::TowerInstanceId bountyOwnerId = 0;
        float bountyRemaining = 0.0F;
        bool HasBounty() const { return bountyOwnerId != 0 && bountyRemaining > 0.0F; }
        // M2: supporter prayers, sniper resonance mark, specialist wall-slam stun.
        td::PrayerStatus prayer{};
        bool resonantMarked = false;
        float stunnedRemaining = 0.0F;
        td::WallSlamLimiter wallSlam{};
        bool IsStunnedBySlam() const { return stunnedRemaining > 0.0F; }
        // M3: defender recall anchor, anti-perma-freeze, stampede dedupe, boss immunity.
        struct GoldenAnchor {
            td::TowerInstanceId ownerId = 0;
            TileCoord entryTile{};
            bool valid = false;
            void Clear() { ownerId = 0; entryTile = TileCoord{}; valid = false; }
        };
        GoldenAnchor goldenAnchor{};
        td::RecallLimiter recallLimiter{};
        td::FreezeLimiter freezeLimiter{};
        float freezeRemaining = 0.0F;
        std::uint32_t anchorTeleportGen = 0;
        std::uint32_t lastStampedeId = 0;
        int stampedeHits = 0; // M3: 观测用，去重后应恒为 1/次技能
        bool isBossOrUnstoppable = false;
        bool IsFrozen() const { return freezeRemaining > 0.0F; }
        bool CanMoveAutonomously() const {
            return health > 0 && !inStasis && !IsFrozen() && !IsStunnedBySlam() && !forced;
        }
        bool AttackReady(double clock) const {
            return CanPerformAttack() && ActiveWaveTime(clock) >= attackActivationTime;
        }
        bool AbilityReady(double clock) const {
            return CanActivateAbility() && ActiveWaveTime(clock) >= abilityActivationTime;
        }
        bool CanPerformAttack() const { return health > 0 && !inStasis && !IsFrozen(); }
        bool CanActivateAbility() const { return health > 0 && !inStasis && !IsFrozen(); }
        int FreePassengerSlots() const {
            return carrierCapacity > passengerCount ? carrierCapacity - passengerCount : 0;
        }
    };

    struct FallingEnemy {
        glm::vec3 start;
        glm::vec3 bottom;
        float elapsed = 0.0F;
    };

    struct DeathRecord {
        std::uint32_t enemyId, generation;
        td::TowerInstanceId killerId, bountyOwnerId;
        DamageCause cause;
    };
    enum class TowerRuleset : std::uint8_t { Legacy5 = 0, Classes8 = 1 };
    struct Projectile {
        glm::vec3 position;
        std::uint32_t targetId;
        TowerPlacement source;
        int damage = 1;
        std::optional<TileCoord> pillar;
        // Batch 2: muzzle snapshot so E11 deflect can resolve a true 3D distance.
        glm::vec3 originPos{0.0F};
        // M1: arts / physical / true settlement for the 8-class attacks.
        DamageType damageType = DamageType::Physical;
        // M3: 狙击三模式弹道分化（护甲穿透 / 命中顿挫 / 箭矢种类）
        float armorIgnoreRatio = 0.0F;
        float onHitStunSec = 0.0F;
        td::SniperArrowKind arrowKind = td::SniperArrowKind::Single;
        unsigned lifetimeTicks = 0;
        std::uint32_t targetGeneration = 0;
        td::TowerInstanceId damageOwnerId = 0;
        TowerRuleset ruleset = TowerRuleset::Legacy5;
        td::TowerMode attackMode = td::TowerMode::Default;
        bool skillShot = false;
        float splashRadius = 0.0F;
        float slowSeconds = 0.0F;
        std::uint64_t arrowVisualId = 0; // Zero keeps the existing projectile renderer.
    };

    struct BreachableRock {
        TileCoord cell;
        int health;
        int maxHealth;
    };

    struct Pillar {
        TileCoord cell;
        int health = kPillarHealth;
        std::optional<TileCoord> fallStep;
        float fallElapsed = 0.0F;
        bool collapsed = false;
        float hitFlashRemaining = 0.0F;
        float yawDegrees = 0.0F;
    };

    explicit Game(int initialCost = kInitialCost, LevelId level = LevelId::Classic);

    // Copying vectors drops spare capacity and invalidates the load-time proof.
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    Game(Game&&) = default;
    Game& operator=(Game&&) = default;

    LevelId CurrentLevel() const { return m_levelConfig.id; }
    const LevelConfig& Level() const { return m_levelConfig; }
    TileCoord EntryCell() const { return m_levelConfig.entryCell; }
    TileCoord GoalCell() const { return m_levelConfig.goalCell; }
    const std::vector<TileCoord>& GroundSpawns() const { return m_levelConfig.groundSpawns; }
    const std::vector<TileCoord>& AirSpawns() const { return m_levelConfig.airSpawns; }
    const std::vector<TileCoord>& Goals() const { return m_levelConfig.goals; }
    bool IsGoalCell(TileCoord cell) const;
    float FlyingCruiseHeight(float worldX, float worldZ, float lift = 0.95F) const;
    // Batch 1: per-enemy cruise height (B5 flightHeight overrides the default lift).
    float EnemyCruiseHeight(const Enemy& enemy, float worldX, float worldZ) const;
    const std::vector<PortalPair>& Portals() const { return m_levelConfig.portals; }
    bool IsPortalCell(TileCoord cell) const;
    const PortalPair* FindPortalEntry(TileCoord cell) const;
    void SetLevel(LevelId id);
    void SetLevel(LevelData level);
    // Shared by built-in battles, custom maps and F3 playtests. SetLevel keeps
    // authored parameters for raw data loading and simulations.
    void ApplyBattleSettings(LevelConfig& config) const {
        if (m_ruleset != TowerRuleset::Classes8) return;
        config.initialCost = kInitialCost;
        config.initialBaseHp = 1;
    }
    void SetPlayableLevel(LevelData level);
    td::OperatorStats OperatorStatsFor(td::TowerClass cls) const {
        return td::StatsFor(cls, m_operatorProfile);
    }
    bool TrySetLevel(const LevelData& level, std::string* errorOut = nullptr);
    const CombatCapacityPlan& CombatCapacity() const { return m_capacity; }
    // Borrowed until the next successful level change.
    std::string_view EnemyName(const Enemy& enemy) const;
    std::uint64_t ProjectileTimeouts() const { return m_projectileTimeouts; }
    std::uint64_t VisualEventOverwrites() const { return m_visualEventOverwrites; }
    static constexpr unsigned kMaxProjectileLifetimeTicks = 600;

    const MapGrid& Grid() const { return m_grid; }
    const std::vector<Tower>& Towers() const { return m_towers; }
    const std::vector<Enemy>& Enemies() const { return m_enemies; }
    const std::vector<FallingEnemy>& FallingEnemies() const { return m_fallingEnemies; }
    std::uint32_t LevelGeneration() const { return m_levelGeneration; }
    const std::vector<DeathRecord>& Deaths() const { return m_deaths; }
    const std::vector<Projectile>& Projectiles() const { return m_projectiles; }
    const std::vector<TileCoord>& Boxes() const { return m_boxes; }
    const std::vector<TileCoord>& Pads() const { return m_pads; }
    const std::vector<TileCoord>& Rocks() const { return m_rocks; }
    const std::vector<BreachableRock>& BreachableRocks() const { return m_breachableRocks; }
    const std::vector<Pillar>& Pillars() const { return m_pillars; }
    const char* TerrainNotice() const { return m_terrainNoticeTime > 0.0F ? m_terrainNotice : nullptr; }
    const RouteField& Routes() const { return m_routes; }
    Phase GetPhase() const { return m_phase; }
    const BossState& Boss() const { return m_boss; }
    bool IsBoss(const Enemy& enemy) const { return m_bossTemplate >= 0 && enemy.templateIndex == m_bossTemplate; }
    int BaseHealth() const { return m_baseHealth; }
    int MaxBaseHealth() const { return m_maxBaseHealth; }
    int Kills() const { return m_kills; }
    int Cost() const { return m_cost; }
    void CheatAddCost();
    void CheatFillSp();
    void CheatRestoreBaseHealth();
    int AvailableBoxes() const { return kMaxBoxes - static_cast<int>(m_boxes.size()); }
    float RedeployRemaining(TowerPreset preset) const { return m_redeploy[PresetIndex(preset)]; }
    bool IsPaused() const { return m_paused; }
    int Speed() const { return m_speed; }
    int Remaining() const {
        return PendingSpawns() + static_cast<int>(m_enemies.size()) +
               (UsesLegacyWavePlan() ? m_wave.UnspawnedTotal() - m_wave.Pending() : 0);
    }
    int WaveNumber() const {
        if (!UsesLegacyWavePlan()) {
            if (m_phase == Phase::Build || m_waveRuntimes.empty()) return 0;
            return std::max(1, static_cast<int>(m_startedWaves));
        }
        return m_wave.Number();
    }
    int TotalWaves() const { return UsesLegacyWavePlan() ? WaveManager::TotalWaves()
                                                        : static_cast<int>(m_waveRuntimes.size()); }
    int WaveRemaining() const { return PendingSpawns() + static_cast<int>(m_enemies.size()); }
    double BuildSeconds() const { return m_wave.BuildSeconds(); }
    bool IsPlaying() const { return m_phase != Phase::Victory && m_phase != Phase::Defeat; }
    const Environment& GetEnvironment() const { return m_environment; }

    // Structured timeline introspection (also used by the headless wave-trigger tests).
    bool UsesStructuredWaves() const { return !m_waveRuntimes.empty(); }
    int StructuredWaveCount() const { return static_cast<int>(m_waveRuntimes.size()); }
    int PendingSpawns() const;
    bool WaveStarted(int index) const;
    int WaveSpawnedCount(int index) const;
    int WaveTotalCount(int index) const;
    int WaveLiveCount(int index) const;
    int WaveKeyAlive(int index) const;
    double WaveClock() const { return m_waveClock; }
    float SimTime() const { return m_environment.AnimationTime(); }
    std::uint64_t LogicTick() const { return m_logicTick; }
    static constexpr std::size_t kCombatVisualEventCapacity = 256;
    const auto& GetCombatVisualEvents() const { return m_combatVisualEvents; }
    // #05 先锋 24f 技能 +3 费只读广播（供 BattleHud 费用条脉冲消费，严禁猜 Cost 差值）
    std::uint32_t VanguardCostPulseSeq() const { return m_vanguardCostPulseSeq; }
    float VanguardCostPulseSimTime() const { return m_vanguardCostPulseSimTime; }

    void ForceEnvironment(EnvironmentState state, TideDirection tide = TideDirection::Rising);
    bool IsFlooded(TileCoord cell) const;
    bool IsTowerSubmerged(const Tower& tower) const;
    bool IsEmpowered(const Enemy& enemy) const;
    int EffectiveWeight(const Enemy& enemy) const;
    bool DemoLightening() const { return m_demoLightening; }
    void ToggleDemoLightening() { m_demoLightening = !m_demoLightening; }
    bool SetEnemyWeightReduction(std::uint32_t id, int reduction);
    // Apply direct damage after armor; used by projectiles and deterministic gameplay tests.
    bool ApplyDamage(std::uint32_t id, int damage);
    // Batch 1 combat skeleton entry points.
    bool ApplyDamage(std::uint32_t id, const DamageEvent& event);
    bool SetEnemySilenced(std::uint32_t id, bool silenced);
    bool SetEnemyFrozen(std::uint32_t id, float seconds);
    bool IsEnemyStealthed(std::uint32_t id) const;
    bool CleanseTowerBurn(TileCoord cell);
    bool SetTowerTaunt(TileCoord cell, bool taunting);
    // M1 8-class combat layer (parallel to the legacy 5-preset path).
    Placement PlaceTowerM1(TileCoord cell, td::TowerClass cls, Facing facing);
    Placement CheckPlacementM1(TileCoord cell, td::TowerClass cls) const;
    bool ActivateTowerSkillM1(TileCoord cell);
    bool SetTowerSp(TileCoord cell, float sp);
    bool SetTowerHealth(TileCoord cell, int health);
    bool SetTowerBurn(TileCoord cell, float dps, float seconds);
    int TowerBlockCapacity(const Tower& tower) const;
    static bool IsTowerM1(const Tower& tower) { return tower.m1Combat; }
    // M2 mechanics: mode switching, golden tiles, per-class redeploy slots.
    bool SwitchTowerModeM1(TileCoord cell, td::TowerMode mode);
    float M1RedeployRemaining(td::TowerClass cls) const;
    float M1RedeployReduced(td::TowerClass cls) const;
    bool HasGoldenTile(TileCoord cell) const;
    std::size_t GoldenTileCount() const { return m_goldenTiles.size(); }
    // M3: winter aggregation is render-read-only; the snow weight is smoothed here.
    bool HasActiveWinterSource() const;
    float GetSnowSkillWeight() const { return m_snowSkillWeight; }
    td::TowerInstanceId FindGoldenTileOwner(TileCoord cell) const;
    bool IsGoldenTileActive(TileCoord cell, td::TowerInstanceId ownerId) const;
    void SetEnemyBossTag(std::uint32_t id, bool boss);
    // 阶段一：渲染层只读快照（内部 out.clear() 后复用调用方缓冲区，零每帧分配）
    void CollectCasterDroneSnapshots(std::vector<td::CasterDroneSnapshot>& out) const;
    void CollectPhantomSteedSnapshots(std::vector<td::PhantomSteedSnapshot>& out) const;
    void CollectGoldenTileSnapshots(std::vector<td::GoldenTileSnapshot>& out) const;
    td::ClassRedeploySnapshot GetRedeploySnapshotM1(td::TowerClass cls) const;
    // 阶段一：规则集开关（新局可切 8 职业，旧回归保持 Legacy5）
    void SetTowerRuleset(TowerRuleset ruleset) { m_ruleset = ruleset; }
    TowerRuleset GetTowerRuleset() const { return m_ruleset; }
    bool TrySwitchTowerModeM1(TileCoord cell, td::TowerMode mode) { return SwitchTowerModeM1(cell, mode); }
    bool TryActivateSkillM1(TileCoord cell) { return ActivateTowerSkillM1(cell); }
    Displacement TryDisplaceEnemy(std::uint32_t id, TileCoord direction, td::TowerInstanceId owner = 0);
    TileEffect EnemyFloor(const Enemy& enemy) const;
    int EnemyAttack(const Enemy& enemy) const;
    TileEffect TowerFloor(const Tower& tower) const;
    int TowerAttack(const Tower& tower) const;
    bool CanTowerAct(const Tower& tower) const;
    const ResonanceTile& ResonanceAt(TileCoord cell) const;
    bool HasResonance(TileCoord cell) const;
    bool IsResonanceSuppressed(TileCoord cell) const;
    float ResonanceSpreadProgress(TileCoord cell) const;
    glm::vec3 TowerBase(TileCoord cell) const;
    float PadHeight() const;
    const Tower* FindTower(TileCoord cell) const;
    const Enemy* FindEnemy(std::uint32_t id) const;
    int BlockedCount(TileCoord tower) const;
    glm::vec3 EnemyDisplayPosition(const Enemy& enemy) const;
    Placement CardAvailability(TowerPreset preset) const;
    Placement CheckPlacement(TileCoord cell, TowerPreset preset) const;
    Placement PlaceTower(const TowerPlacement& placement);
    bool RetreatTower(TileCoord cell);
    bool HasBox(TileCoord cell) const;
    Placement BoxAvailability() const;
    Placement CheckBoxPlacement(TileCoord cell) const;
    Placement PlaceBox(TileCoord cell);
    bool RetreatBox(TileCoord cell);
    bool HasPad(TileCoord cell) const;
    bool HasRock(TileCoord cell) const;
    const BreachableRock* FindBreachableRock(TileCoord cell) const;
    bool HasBreachableRock(TileCoord cell) const { return FindBreachableRock(cell) != nullptr; }
    const Pillar* FindPillar(TileCoord cell) const;
    Placement PadAvailability() const;
    Placement CheckPadPlacement(TileCoord cell) const;
    Placement PlacePad(TileCoord cell);
    bool RemoveRock(TileCoord cell);
    bool ResolvePitFall(TileCoord towerCell, TileCoord destination);
    static TileCoord PillarSweepCell(const Pillar& pillar, int distance);
    void TogglePause() { m_paused = !m_paused; }
    void ToggleSpeed() { m_speed = m_speed == 1 ? 2 : 1; }
    void StartWave();
    void Update(float deltaSeconds);
    void Reset();

private:
    friend struct CombatStorageTest;
    friend struct FreezeControlTest;
    friend struct EnemyMechanicsTest;
    friend struct DamageOwnershipTest;
    struct StructureOccupancy {
        bool blocksTower;
        bool pad;
        bool Any() const { return blocksTower || pad; }
    };
    StructureOccupancy StructuresAt(TileCoord cell) const;
    void SpawnEnemies(float deltaSeconds);
    void MoveEnemies(float deltaSeconds);
    bool ApplyDamage(Enemy& enemy, const DamageEvent& event);
    void QueueDeathBurst(Enemy& enemy);
    void SpawnDeathBursts();
    // M1 8-class combat layer (single source of truth: td::StepTower).
    void UpdateTowersM1(float deltaSeconds);
    void UpdateBoss(float deltaSeconds);
    const Pillar* PrecisionPillar(const Tower& tower) const;
    bool HasValidTargetM1(const Tower& tower) const;
    void ResolveTowerAttackM1(Tower& tower, bool specialistSkill = false);
    void ResolveTowerSkillM1(Tower& tower);
    void AwardTowerBounty(Enemy& enemy);
    // M2 mechanics.
    void UpdateGoldenTiles(float deltaSeconds);
    void SpreadGoldenTile(const Tower& owner);
    void HealTowerFromGoldenTiles(float deltaSeconds);
    void ApplyPrayer(Enemy& enemy, td::PrayerMode mode, float seconds, td::TowerInstanceId sourceId);
    void ReduceM1RedeployOnBounty();
    void TickGoldenSpread(float deltaSeconds);
    void TickM1Redeploy(float deltaSeconds);
    // M3 modules.
    void UpdateGoldenAnchors();
    void UpdateDefenderRecalls(float nowSec);
    void PushCombatVisualEvent(td::CombatVisualEvent event, float delay = 0.0F);
    void RecordMedicBeam(const Tower& medic, const Tower& patient, std::uint8_t slot, std::uint8_t flags);
    std::optional<TileCoord> ResolveValidRecallTile(TileCoord entryTile, td::TowerInstanceId ownerId) const;
    float DistanceToGoldenFieldBoundary(const glm::vec3& position, td::TowerInstanceId ownerId) const;
    void EnsureGoldenTile(TileCoord cell, td::TowerInstanceId ownerId);
    void TickStampedes(float deltaSeconds);
    void ApplySupporterPulse(Tower& tower, bool second);
    // Batch 2: aura aggregation, charged execution / overload ticking, interrupts.
    void RefreshEnemyAuras();
    void UpdateEnemyAbilities(Enemy& enemy, float deltaSeconds);
    void ApplyEnemyFreeze(Enemy& enemy, float seconds);
    void InterruptExecute(Enemy& enemy);
    // Batch 3: breach routing, obstacle smashing and the carrier lifecycle.
    void RebuildBreachRoutes();
    void RefreshRouteFields();
    bool TryBreachObstacle(Enemy& enemy, float deltaSeconds);
    std::size_t CellIndex(TileCoord c) const {
        return static_cast<std::size_t>(c.z) * m_grid.CellsX() + c.x;
    }
    void MeleeSplashTowers(const Enemy& enemy, TileCoord centerCell, int damage);
    void UpdateCarrierBoarding(Enemy& carrier);
    void UnloadCarrierPassengers(Enemy& carrier);
    void KillCarrierPassengers(Enemy& carrier, DamageCause cause);
    std::optional<TileCoord> FindCarrierDropCell(const Enemy& carrier) const;
    bool TryAssignBlock(Enemy& enemy, const Tower& tower);
    bool AdvanceBlocking(Enemy& enemy, TileCoord cell, float seconds);
    void ReleaseBlocks(TileCoord tower);
    void RefreshBlocks();
    std::uint32_t NextGeneration();
    td::TowerInstanceId NewTowerId(TileCoord cell);
    void RecordDeath(const Enemy& enemy);
    void Launch(const Tower& tower, Projectile shot, bool skillShot = false);
    void MoveProjectiles(float deltaSeconds);
    void FireTowers(float deltaSeconds);
    void TryTowerDisplacement(Tower& tower, float deltaSeconds);
    float AdvanceForcedMotion(Enemy& enemy, float remaining);
    void UpdateTowerEffects(float deltaSeconds);
    void ResetResonance();
    void UpdateResonance(float deltaSeconds);
    void UpdatePillars(float deltaSeconds);
    void AdvanceEnemyFloor(Enemy& enemy, TileEffect effect, float seconds);
    void AdvanceTowerFloor(Tower& tower, float seconds);
    void AdvanceHealingInStorm(Tower& tower, float seconds);
    void ResolvePads();
    void HitPillar(TileCoord cell, const Projectile& shot);
    void FinishCollapse(Pillar& pillar);
    void SetTerrainNotice(const char* notice);
    bool RemoveTowerAt(TileCoord cell);
    bool PadStillAfloat(TileCoord cell) const;
    struct ScheduledSpawn {
        float time = 0.0F;
        SpawnSourceType spawnType = SpawnSourceType::Ground;
        int spawnIndex = 0;
        TileCoord dropCell{0, 0};
        int templateIndex = 0;
        SpawnPathMode pathMode = SpawnPathMode::FlowField;
        int targetGoalIndex = -1;
        int groupIndex = -1;
        bool isKeyTarget = false;
        float moveActivationTime = -1.0F;
        float attackActivationTime = -1.0F;
        float abilityActivationTime = -1.0F;
        TileCoord unloadCell = kInvalidCell;
    };
    struct WaveRuntime {
        bool started = false;
        double startedAt = 0.0;
        std::vector<ScheduledSpawn> schedule;
        std::size_t cursor = 0;
        int total = 0;
        int live = 0;
        int keyTotal = 0;
        int keySpawned = 0;
        int keyAlive = 0;
        double clearedAt = -1.0;    // First frame where spawns finished and live == 0.
        double conditionAt = -1.0;  // First frame where the next-wave trigger condition held.
    };
    Game(LevelData level, bool legacy, int cost, bool overrideCost);
    void LoadLevel(LevelData level, bool useLegacyWavePlan,
                   td::OperatorProfile profile = td::OperatorProfile::Original);
    void PrepareCombatStorage();
    const std::vector<EnemyTemplate>& Templates() const {
        return m_levelConfig.enemyTemplates.empty() ? m_defaults : m_levelConfig.enemyTemplates;
    }
    const std::vector<PathWaypoint>& EnemyWaypoints(const Enemy& enemy) const;
    bool UsesLegacyWavePlan() const { return m_usesLegacyWavePlan && m_waveRuntimes.empty(); }
    void RebuildCustomSchedule();
    void SpawnDueStructuredWaves();
    void RefreshWaveLiveCounts();
    void StartStructuredWave(std::size_t index);
    void UpdateStructuredWaves(float deltaSeconds);
    static void ApplyEnemyTemplate(Enemy& enemy, const EnemyTemplate& tpl);
    void SpawnScheduledEnemy(const ScheduledSpawn& item, int waveIndex);
    bool PreviousWaveSatisfiesTrigger(std::size_t waveIndex, WaveTriggerType type) const;
    std::optional<TileCoord> ResolveFlyingGoalCell(const Enemy& enemy, TileCoord fromCell) const;
    std::optional<TileCoord> NextEnemyStep(Enemy& enemy, TileCoord fromCell, bool allowWaitStart);
    bool CarrierRoutesSafe(std::optional<TileCoord> blocked) const;
    std::optional<TileCoord> QueryStep(const Enemy& enemy, TileCoord cell, std::size_t& cursor,
                                       float* wait) const;
    std::optional<TileCoord> LandingCell(TileCoord origin, const RouteField& routes,
                                         std::optional<TileCoord> blocked) const;
    bool SweepsCell(const Enemy& enemy, TileCoord cell) const;
    bool RoutesAreSafe(const RouteField& routes, std::optional<TileCoord> blocked = std::nullopt) const;
    bool WalkableForRecovery(TileCoord cell, std::optional<TileCoord> blocked) const;
    std::optional<TileCoord> NextEnemyCell(TileCoord cell, const RouteField& routes,
                                          std::optional<TileCoord> blocked = std::nullopt) const;
    bool CanRejoinRoute(TileCoord cell, const RouteField& routes,
                        std::optional<TileCoord> blocked = std::nullopt) const;
    bool EnemyOverlaps(TileCoord cell, float halfWidth) const;
    void Advance(float deltaSeconds);
    void UpdateEconomy(float deltaSeconds);

    bool CoversEnemy(const TowerPlacement& tower, const Enemy& enemy) const;

    CombatCapacityPlan m_capacity;
    std::vector<EnemyTemplate> m_defaults;
    std::vector<PathWaypoint> m_emptyPath;
    std::uint64_t m_projectileTimeouts = 0;
    std::uint64_t m_visualEventOverwrites = 0;
    LevelConfig m_levelConfig;
    MapGrid m_grid;
    Environment m_environment;
    std::vector<TileCoord> m_boxes;
    std::vector<TileCoord> m_pads;
    std::vector<TileCoord> m_rocks;
    std::vector<Pillar> m_pillars;
    std::vector<BreachableRock> m_breachableRocks;
    std::vector<std::int16_t> m_stoneIndex;
    std::vector<std::uint8_t> m_obstacleDestroyed;
    mutable RouteField m_candidateRoutes;
    mutable RouteField m_targetRoutes;
    RouteField m_routes;
    RouteField m_breachRoutes; // Batch 3: E7-only field, breakable obstacles are passable.
    ResonanceField m_resonance;
    std::vector<Tower> m_towers;
    std::vector<Enemy> m_enemies;
    struct PendingBurst { glm::vec3 origin; int waveIndex; };
    std::vector<PendingBurst> m_pendingBursts;
    std::vector<std::size_t> m_crushed;
    std::vector<TileCoord> m_burntOut, m_destroyed, m_splashDestroyed;
    // E1-A split rattle: origin, owning wave and the child template to spawn.
    struct PendingSplit {
        glm::vec3 origin{0.0F};
        int waveIndex = -1;
        int count = 0;
        int templateIndex = -1;
    };
    std::vector<PendingSplit> m_pendingSplits;
    std::vector<FallingEnemy> m_fallingEnemies;
    std::vector<Projectile> m_projectiles;
    std::vector<DeathRecord> m_deaths;
    std::uint32_t m_generation = 0;
    std::uint32_t m_levelGeneration = 0;
    std::uint64_t m_nextArrowVisualId = 0;
    Phase m_phase = Phase::Build;
    int m_bossTemplate = -1;
    BossState m_boss{};
    bool m_usesLegacyWavePlan = true;
    WaveManager m_wave;
    std::vector<WaveRuntime> m_waveRuntimes;
    std::vector<Wave> m_effectiveWaves;
    double m_waveClock = 0.0;
    std::size_t m_startedWaves = 0;
    std::size_t m_nextWave = 0;
    std::size_t m_defaultSpawnRoundRobin = 0;
    std::uint32_t m_nextEnemyId = 1;
    std::uint64_t m_nextDeployOrder = 0;
    // M2: 8-class redeploy slots (independent from the legacy 5-preset array).
    struct GoldenTile {
        TileCoord cell{};
        td::TowerInstanceId ownerId = 0;
        float lingerRemaining = 0.0F;
        bool decaying = false;
    };
    std::array<float, static_cast<std::size_t>(td::TowerClass::Count)> m_redeployM1{};
    std::array<float, static_cast<std::size_t>(td::TowerClass::Count)> m_redeployReducedM1{};
    std::vector<GoldenTile> m_goldenTiles;
    // M3: vanguard stampede horses + supporter winter visual weight.
    struct StampedeHorse {
        static constexpr float kCellTravelSeconds = 0.08F;
        static constexpr std::size_t kMaxPathCells = 8;
        TileCoord cell{};
        TileCoord axis{0, 0};
        float delay = 0.0F;
        int step = 0;
        std::uint32_t sid = 0;
        bool alive = false;
        std::uint16_t group = 0;
        td::TowerInstanceId ownerId = 0;
        TileCoord prevCell{};
        std::array<TileCoord, kMaxPathCells> path{};
        std::uint8_t pathLen = 0;
        std::uint8_t horseIndex = 0;
    };
    struct StampedeGroup {
        std::uint32_t sid = 0;
        std::uint32_t remaining = 0;
    };
    std::vector<StampedeGroup> m_steedGroups;
    std::vector<std::uint64_t> m_steedHits;
    std::vector<StampedeHorse> m_stampedes;
    std::array<td::CombatVisualEvent, kCombatVisualEventCapacity> m_combatVisualEvents{};
    std::size_t m_nextCombatVisualEvent = 0;
    std::uint32_t m_vanguardCostPulseSeq = 0;
    float m_vanguardCostPulseSimTime = -10.0F;
    std::uint32_t m_nextStampedeId = 1;
    float m_snowSkillWeight = 0.0F;
    TowerRuleset m_ruleset = TowerRuleset::Legacy5;
    td::OperatorProfile m_operatorProfile = td::OperatorProfile::Original;
    int m_baseHealth = kInitialBaseHealth;
    int m_maxBaseHealth = kInitialBaseHealth;
    int m_kills = 0;
    int m_initialCost;
    bool m_ctorCostOverride = false;
    int m_cost;
    double m_costProgress = 0.0;
    std::array<float, kTowerPresets.size()> m_redeploy{};
    bool m_paused = false;
    bool m_demoLightening = false;
    int m_speed = 1;
    double m_timeAccumulator = 0.0;
    std::uint64_t m_logicTick = 0;
    const char* m_terrainNotice = nullptr;
    float m_terrainNoticeTime = 0.0F;
};
