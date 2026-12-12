#pragma once
// 把战斗的水平射程投影到格心。地形可见性由绘制方处理。
#include "MapGrid.h"
#include "TowerCombatTypes.h"
#include "TowerPattern.h"

#include <vector>

// primary：主作用区（特种 = 中轴触发区；其余职业 = 完整射程）
// secondary：宽幅辅区（仅特种推/拉使用；其余职业留空）
void CollectTowerRangeCells(td::TowerClass cls,
                            td::TowerMode mode,
                            TileCoord origin,
                            Facing facing,
                            std::vector<TileCoord>& primary,
                            std::vector<TileCoord>& secondary,
                            bool skillActive = false);
