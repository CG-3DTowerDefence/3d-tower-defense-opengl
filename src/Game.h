#pragma once

#include "Environment.h"
#include "LevelMap.h"
#include "RouteField.h"
#include "ResonanceField.h"
#include "WaveManager.h"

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
    static constexpr int kInitialCost = 10;
    static constexpr int kMaxCost = 99;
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

    struct Tower {
        TowerPlacement placement;
        float cooldown = 0.0F;
        int health = kTowerHealth;
        EnvironmentEffects effects{};
        bool onPad = false;
        bool landedFromPad = false;
        float tileTick = 0.0F;
        float skillCooldown = 0.0F;
        float hitFlashRemaining = 0.0F;
        double resonanceCycle = 0.0;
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
    };

    struct Enemy {
        std::uint32_t id;
        glm::vec3 position;
        std::optional<TileCoord> movementTarget;
        int health = kEnemyHealth;
        EnemyArchetype archetype = EnemyArchetype::Regular;
        int MaxHealth() const { return EnemyStatsOf(archetype).health; }
        EnvironmentEffects effects{};
        float originiumTickRemaining = kEnemyOriginiumFirstTick;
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
        // Death-burst lambs spend this long popping out before they move or block.
        float spawnBurstElapsed = kEnemySpawnBurstSeconds;
        glm::vec3 spawnOrigin{0.0F};
    };

    struct FallingEnemy {
        glm::vec3 start;
        glm::vec3 bottom;
        float elapsed = 0.0F;
    };

    struct Projectile {
        glm::vec3 position;
        std::uint32_t targetId;
        TowerPlacement source;
        int damage = 1;
        std::optional<TileCoord> pillar;
    };

    struct Pillar {
        TileCoord cell;
        int health = kPillarHealth;
        std::optional<TileCoord> fallStep;
        float fallElapsed = 0.0F;
        bool collapsed = false;
        float hitFlashRemaining = 0.0F;
    };

    explicit Game(int initialCost = kInitialCost, LevelId level = LevelId::Classic);

    LevelId CurrentLevel() const { return m_levelConfig.id; }
    const LevelConfig& Level() const { return m_levelConfig; }
    TileCoord EntryCell() const { return m_levelConfig.entryCell; }
    TileCoord GoalCell() const { return m_levelConfig.goalCell; }
    const std::vector<PortalPair>& Portals() const { return m_levelConfig.portals; }
    bool IsPortalCell(TileCoord cell) const;
    const PortalPair* FindPortalEntry(TileCoord cell) const;
    void SetLevel(LevelId id);
    void SetLevel(LevelData level);

    const MapGrid& Grid() const { return m_grid; }
    const std::vector<Tower>& Towers() const { return m_towers; }
    const std::vector<Enemy>& Enemies() const { return m_enemies; }
    const std::vector<FallingEnemy>& FallingEnemies() const { return m_fallingEnemies; }
    const std::vector<Projectile>& Projectiles() const { return m_projectiles; }
    const std::vector<TileCoord>& Boxes() const { return m_boxes; }
    const std::vector<TileCoord>& Pads() const { return m_pads; }
    const std::vector<TileCoord>& Rocks() const { return m_rocks; }
    const std::vector<Pillar>& Pillars() const { return m_pillars; }
    const char* TerrainNotice() const { return m_terrainNoticeTime > 0.0F ? m_terrainNotice : nullptr; }
    const RouteField& Routes() const { return m_routes; }
    Phase GetPhase() const { return m_phase; }
    int BaseHealth() const { return m_baseHealth; }
    int Kills() const { return m_kills; }
    int Cost() const { return m_cost; }
    int AvailableBoxes() const { return kMaxBoxes - static_cast<int>(m_boxes.size()); }
    float RedeployRemaining(TowerPreset preset) const { return m_redeploy[PresetIndex(preset)]; }
    bool IsPaused() const { return m_paused; }
    int Speed() const { return m_speed; }
    int Remaining() const { return m_wave.UnspawnedTotal() + static_cast<int>(m_enemies.size()); }
    int WaveNumber() const { return m_wave.Number(); }
    int WaveRemaining() const { return m_wave.Pending() + static_cast<int>(m_enemies.size()); }
    double BuildSeconds() const { return m_wave.BuildSeconds(); }
    bool IsPlaying() const { return m_phase != Phase::Victory && m_phase != Phase::Defeat; }
    const Environment& GetEnvironment() const { return m_environment; }

    void ForceEnvironment(EnvironmentState state, TideDirection tide = TideDirection::Rising);
    void ResumeEnvironmentSchedule();
    bool IsFlooded(TileCoord cell) const;
    bool IsTowerSubmerged(const Tower& tower) const;
    bool IsEmpowered(const Enemy& enemy) const;
    int EffectiveWeight(const Enemy& enemy) const;
    bool DemoLightening() const { return m_demoLightening; }
    void ToggleDemoLightening() { m_demoLightening = !m_demoLightening; }
    bool SetEnemyWeightReduction(std::uint32_t id, int reduction);
    // Apply direct damage after armor; used by projectiles and deterministic gameplay tests.
    bool ApplyDamage(std::uint32_t id, int damage);
    Displacement TryDisplaceEnemy(std::uint32_t id, TileCoord direction);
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
    struct StructureOccupancy {
        bool blocksTower;
        bool pad;
        bool Any() const { return blocksTower || pad; }
    };
    StructureOccupancy StructuresAt(TileCoord cell) const;
    void SpawnEnemies(float deltaSeconds);
    void MoveEnemies(float deltaSeconds);
    static void DamageEnemy(Enemy& enemy, int damage);
    void QueueDeathBurst(const Enemy& enemy);
    void SpawnDeathBursts();
    bool TryAssignBlock(Enemy& enemy, const Tower& tower);
    bool AdvanceBlocking(Enemy& enemy, TileCoord cell, float seconds);
    void ReleaseBlocks(TileCoord tower);
    void RefreshBlocks();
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
    RouteField BuildRoutes(const std::vector<TileCoord>& boxes, const std::vector<TileCoord>& rocks,
                           std::optional<TileCoord> candidate = std::nullopt) const;
    bool RoutesAreSafe(const RouteField& routes, std::optional<TileCoord> blocked = std::nullopt) const;
    bool WalkableForRecovery(TileCoord cell, std::optional<TileCoord> blocked) const;
    std::optional<TileCoord> NextEnemyCell(TileCoord cell, const RouteField& routes,
                                          std::optional<TileCoord> blocked = std::nullopt) const;
    bool CanRejoinRoute(TileCoord cell, const RouteField& routes,
                        std::optional<TileCoord> blocked = std::nullopt) const;
    bool EnemyOverlaps(TileCoord cell, float halfWidth) const;
    void Advance(float deltaSeconds);
    void UpdateEconomy(float deltaSeconds);
    Placement EvaluateBoxPlacement(TileCoord cell, std::optional<RouteField>& candidate) const;
    void ApplyRoutes(RouteField routes);
    bool CoversEnemy(const TowerPlacement& tower, const Enemy& enemy) const;

    LevelConfig m_levelConfig;
    MapGrid m_grid;
    Environment m_environment;
    std::vector<TileCoord> m_boxes;
    std::vector<TileCoord> m_pads;
    std::vector<TileCoord> m_rocks;
    std::vector<Pillar> m_pillars;
    RouteField m_routes;
    ResonanceField m_resonance;
    std::vector<Tower> m_towers;
    std::vector<Enemy> m_enemies;
    std::vector<glm::vec3> m_pendingBursts;
    std::vector<FallingEnemy> m_fallingEnemies;
    std::vector<Projectile> m_projectiles;
    Phase m_phase = Phase::Build;
    WaveManager m_wave;
    std::uint32_t m_nextEnemyId = 1;
    int m_baseHealth = kInitialBaseHealth;
    int m_kills = 0;
    int m_initialCost;
    int m_cost;
    double m_costProgress = 0.0;
    std::array<float, kTowerPresets.size()> m_redeploy{};
    bool m_paused = false;
    bool m_demoLightening = false;
    int m_speed = 1;
    const char* m_terrainNotice = nullptr;
    float m_terrainNoticeTime = 0.0F;
};
