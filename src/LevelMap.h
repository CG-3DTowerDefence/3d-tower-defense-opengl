#pragma once

#include "Environment.h"
#include "MapGrid.h"
#include "TowerPattern.h"

#include <glm/glm.hpp>

#include <array>
#include <string>
#include <vector>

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
};

struct PortalPair {
    int id = 0;
    TileCoord entryCell{0, 0};
    TileCoord exitCell{0, 0};
    Facing entryFacing = Facing::South;
    Facing exitFacing = Facing::East;
    glm::vec3 color{0.18F, 0.88F, 1.00F};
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
    std::string customId;
    TileCoord entryCell = kEntryCell;
    TileCoord goalCell = kGoalCell;
    std::vector<TileCoord> pillarCells;
    std::vector<TileCoord> resonanceSeeds;
    std::array<TileCoord, 2> springCells{{{-1, -1}, {-1, -1}}};
    std::vector<FungiPropSpec> fungiProps;
    std::vector<PortalPair> portals;
    LevelAtmosphere defaultAtmosphere;
};

struct LevelData {
    LevelConfig config;
    MapGrid grid;
};

LevelConfig GetLevelConfig(LevelId id);
MapGrid CreateLevelMap();
MapGrid CreateLevelMap(LevelId id);
