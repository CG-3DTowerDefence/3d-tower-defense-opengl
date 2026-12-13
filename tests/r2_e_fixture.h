#pragma once
#include "Game.h"
#include "LevelJson.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "%s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

namespace {
constexpr float dt = 1.0F / 60;
using T = EnemyTemplateId;

inline LevelData Level(T type = T::B1) {
    LevelData level{LevelConfig{}, MapGrid{12, 6, 1.0F}};
    auto& cfg = level.config;
    cfg.id = LevelId::Custom;
    cfg.customId = cfg.name = cfg.displayName = "test";
    cfg.initialCost = 99;
    cfg.groundSpawns = {{0, 2}};
    cfg.goals = {{11, 2}};
    cfg.enemyTemplates = {MakeEnemyTemplate(type)};
    cfg.waves.resize(1);
    cfg.waves.front().groups.resize(1);
    for (int z = 0; z < 6; ++z)
        for (int x = 0; x < 12; ++x)
            level.grid.SetTile({x,z}, {TileKind::Path, 0, true});
    level.grid.SetTile({0,2}, {TileKind::Start, 0});
    level.grid.SetTile({11,2}, {TileKind::Goal, 0});
    return level;
}
} // namespace
