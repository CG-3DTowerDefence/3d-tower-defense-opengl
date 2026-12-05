#pragma once

#include "MapGrid.h"

#include <array>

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

MapGrid CreateLevelMap();
