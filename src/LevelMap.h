#pragma once

#include "Environment.h"
#include "MapGrid.h"
#include "TowerPattern.h"

#include <glm/glm.hpp>

#include <array>
#include <string>
#include <vector>

inline constexpr TileCoord kInvalidCell{-1, -1};
inline constexpr TileCoord kEntryCell{0, 5};
inline constexpr TileCoord kGoalCell{15, 5};
inline constexpr TileCoord kPillarCell{7, 4};
inline constexpr TileCoord kPillarAttackCell{7, 5};
inline constexpr TileCoord kPitCell{8, 6};
inline constexpr TileCoord kDisplacementPitCell{1, 6};
inline constexpr TileCoord kPullDemoCell{1, 7};
inline constexpr TileCoord kLandingCell{8, 4};
inline constexpr TileCoord kOriginiumTowerCell{3, 4};
inline constexpr TileCoord kHealTowerCell{5, 5};
inline constexpr TileCoord kHasteTowerCell{1, 4};
inline constexpr TileCoord kPushDemoCell = kHasteTowerCell;
inline constexpr std::array<TileCoord, 1> kResonanceSeeds{{{4, 5}}};

// Paired-portal budget: every level may author up to 8 colored pairs (16 doors).
// DefaultPortalColor() is the single source of truth for new pairs; a level may
// still store an explicit per-pair color in JSON (built-in levels keep theirs).
inline constexpr int kMaxPortalPairs = 8;
inline constexpr int kMaxPortalDoors = kMaxPortalPairs * 2;

glm::vec3 DefaultPortalColor(int pairId);

enum class LevelId : int {
    Classic = 0,
    FungiOldDam = 1,
    Custom = 2,
};

enum class FungiKind : int {
    Jelly = 0,
    StainedGlass = 1,
    Cluster = 2,
};

struct FungiPropSpec {
    FungiKind kind = FungiKind::Cluster;
    TileCoord cell{0, 0};
    glm::vec2 offsetXZ{0.0F, 0.0F};
    float scale = 1.0F;
    float yawRad = 0.0F;
    glm::vec3 color{0.30F, 0.92F, 0.88F};
    bool emitPointLight = false;

    float YawDegrees() const;
    void SetYawDegrees(float degrees);
};

struct PortalPair {
    int id = 0; // 0..kMaxPortalPairs-1 (pair letter A..H), unique per level
    TileCoord entryCell{0, 0};
    TileCoord exitCell{0, 0};
    Facing entryFacing = Facing::South;
    Facing exitFacing = Facing::East;
    glm::vec3 color{0.18F, 0.88F, 1.00F};
};

enum class EnemyVisualVariant : int {
    RedMonster = 0,
    FurMonster = 1,
    PinkSheep = 2,
    Lamb = 3,
};

struct EnemyTemplate {
    std::string name = "普通红怪";
    EnemyVisualVariant visualVariant = EnemyVisualVariant::RedMonster;
    glm::vec3 colorTint{1.0F, 1.0F, 1.0F};
    float scale = 1.0F;
    int maxHp = 4;
    float moveSpeed = 1.65F;
    int attackDamage = 1;
    int baseWeight = 1;
    bool pitImmune = false;
    bool isFlying = false;
    int goalDamage = 1;
};

enum class SpawnSourceType : int {
    Ground = 0,
    Air = 1,
    Airdrop = 2,
};

enum class SpawnPathMode : int {
    FlowField = 0,
    Waypoints = 1,
};

struct PathWaypoint {
    TileCoord cell{0, 0};
    float waitSeconds = 0.0F;
};

struct SpawnEvent {
    float spawnTime = 0.5F;
    int count = 1;
    float interval = 1.2F;
    SpawnSourceType spawnType = SpawnSourceType::Ground;
    int spawnIndex = 0;
    TileCoord dropCell{0, 0};
    int templateIndex = 0;
    SpawnPathMode pathMode = SpawnPathMode::FlowField;
    int targetGoalIndex = -1; // -1 = nearest goal
    std::vector<PathWaypoint> waypoints;
};

struct LevelAtmosphere {
    float sunElevation = 42.0F;
    float sunAzimuth = 32.0F;
    EnvironmentState environment = EnvironmentState::Normal;
    bool springsEnabled = false;
    bool overrideFogDensity = false;
    float fogDensity = 0.12F;
};

struct LevelConfig {
    LevelId id = LevelId::Classic;
    std::string name = "Classic";
    std::string displayName;
    std::string customId;
    int initialCost = 10;
    int initialBaseHp = 30;
    TileCoord entryCell = kEntryCell;
    TileCoord goalCell = kGoalCell;
    std::vector<TileCoord> groundSpawns;
    std::vector<TileCoord> airSpawns;
    std::vector<TileCoord> goals;
    std::vector<EnemyTemplate> enemyTemplates;
    std::vector<SpawnEvent> spawnEvents;
    std::vector<TileCoord> pillarCells;
    std::vector<float> pillarYawDegrees;
    std::vector<TileCoord> resonanceSeeds;
    std::array<TileCoord, 2> springCells{{{-1, -1}, {-1, -1}}};
    std::vector<FungiPropSpec> fungiProps;
    std::vector<PortalPair> portals;
    LevelAtmosphere defaultAtmosphere;

    const std::string& EffectiveDisplayName() const { return displayName.empty() ? name : displayName; }
    int TotalEnemyCount() const;
    float PillarYawAt(std::size_t index) const;
    float PillarYawFor(TileCoord cell) const;
    void SyncPillarYaws();
    bool AddPillar(TileCoord cell, float yawDegrees = 0.0F);
    bool RemovePillar(TileCoord cell);
    bool RotatePillar(TileCoord cell, float deltaDegrees);
    bool HasPlayableSpawn() const;
    std::vector<TileCoord> EffectiveGroundSpawns() const;
    std::vector<TileCoord> EffectiveGoals() const;
};

struct LevelData {
    LevelConfig config;
    MapGrid grid;
};

struct SmartDeleteResult {
    bool clearedObjects = false;
    bool deletedTerrain = false;
    bool Changed() const { return clearedObjects || deletedTerrain; }
};

void SyncLevelSpawnsAndGoals(LevelData& level);
bool RemoveEditorPillar(LevelData& level, TileCoord cell);
SmartDeleteResult SmartDeleteCells(LevelData& level, const std::vector<TileCoord>& cells);

std::vector<EnemyTemplate> DefaultEnemyTemplates();
LevelConfig GetLevelConfig(LevelId id);
MapGrid CreateLevelMap();
MapGrid CreateLevelMap(LevelId id);
