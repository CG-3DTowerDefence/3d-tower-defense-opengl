#include "BossChallenge.h"
#include "Game.h"
#include "LevelJson.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "boss:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

namespace {
constexpr float tick = 1.0F/60.0F;

void AdvanceWithoutEscorts(Game& game) {
    game.Update(tick);
    for (const auto& enemy : game.Enemies())
        if (!game.IsBoss(enemy) && enemy.health > 0) CHECK(game.ApplyDamage(enemy.id, 1000));
}

std::uint32_t Start(Game& game) {
    game.Reset();
    CHECK(game.Boss().phase == 0 && game.Boss().target == kInvalidCell);
    game.StartWave();
    for (int i = 0; i < 3600; ++i) {
        AdvanceWithoutEscorts(game);
        for (const auto& e : game.Enemies()) {
            if (!game.IsBoss(e)) continue;
            CHECK(game.Boss().phase == 1 && e.isBossOrUnstoppable && e.isKeyTarget);
            CHECK(game.WaveNumber() == 3);
            CHECK(game.Grid().WorldToCell(e.position) == TileCoord{0,1});
            return e.id;
        }
    }
    CHECK(false);
    return 0;
}
}

int main() {
    const auto path = std::filesystem::path(TD_BUILTIN_LEVEL_DIR) / "custom_stage_5.json";
    const auto json = ReadLevelJson(path);
    CHECK(json);
    auto level = ParseLevelJson(*json, LevelId::Builtin);
    const int original = level.config.TotalEnemyCount();
    AddBossToFinalStage(level);
    AddBossToFinalStage(level);
    CHECK(level.config.TotalEnemyCount() == original + 1);
    for (const auto& wave : level.config.waves) {
        for (const auto& group : wave.groups) {
            if (group.spawnType != SpawnSourceType::Ground) continue;
            const auto spawn = level.config.groundSpawns.at(group.spawnIndex);
            const auto tier = level.config.enemyTemplates.at(group.enemyTemplateId).tier;
            CHECK((spawn == TileCoord{0,1}) == (tier == EnemyTier::Boss));
        }
    }
    Game game;
    game.SetTowerRuleset(Game::TowerRuleset::Classes8);
    game.SetLevel(level);

    const auto id = Start(game);
    const TileCoord bait{12,4};
    CHECK(game.PlaceTowerM1(bait,td::TowerClass::Sniper,Facing::East) == Game::Placement::Allowed);
    for (int i = 0; i < 270; ++i) AdvanceWithoutEscorts(game);
    CHECK(game.Boss().target == bait && game.Boss().warning > 0);
    CHECK(game.Boss().Threatens(bait) && !game.Boss().Threatens({11,4}));
    game.TogglePause();
    const auto before = game.Boss();
    game.Update(20);
    CHECK(game.Boss().warning == before.warning && game.Boss().phase == before.phase);
    game.TogglePause();
    for (int i = 0; i < 150; ++i) AdvanceWithoutEscorts(game);
    CHECK(game.FindTower(bait) && game.FindTower(bait)->health == Game::kTowerHealth - 2);
    CHECK(game.FindEnemy(id) && game.FindEnemy(id)->waypointWaitRemaining > 0.0F);
    CHECK(game.ApplyDamage(id,28));
    for (int i = 0; i < 60; ++i) AdvanceWithoutEscorts(game);
    CHECK(game.Boss().phase == 2 && game.Boss().Threatens({11,4}) && !game.Boss().Threatens({11,3}));
    CHECK(game.FindEnemy(id) && game.FindEnemy(id)->waypointWaitRemaining > 0.0F);
    CHECK(game.ApplyDamage(id,28));
    for (int i = 0; i < 60; ++i) AdvanceWithoutEscorts(game);
    CHECK(game.Boss().phase == 3 && game.Boss().Threatens({11,3}));
    for (int i = 0; i < 150; ++i) AdvanceWithoutEscorts(game);
    CHECK(game.FindTower(bait) && game.FindTower(bait)->IsBurning());
    CHECK(game.ApplyDamage(id,1000));
    for (int i = 0; i < 120; ++i) AdvanceWithoutEscorts(game);
    CHECK(game.GetPhase() == Game::Phase::Victory && game.Boss().phase == 0);

    CHECK(game.ApplyDamage(Start(game),60));
    AdvanceWithoutEscorts(game);
    CHECK(game.Boss().phase == 3);

    Start(game);
    bool second = false, third = false;
    constexpr std::array<int,5> order{4,0,2,3,1};
    std::size_t crossed = 0;
    int waitingTicks = 0;
    TileCoord last = kInvalidCell;
    for (int i = 0; i < 7200 && game.IsPlaying(); ++i) {
        AdvanceWithoutEscorts(game);
        second |= game.Boss().phase == 2;
        third |= game.Boss().phase == 3;
        for (const auto& e : game.Enemies()) {
            if (!game.IsBoss(e)) continue;
            const auto cell = game.Grid().WorldToCell(e.position);
            CHECK(cell);
            if (e.waypointWaitRemaining > 0.0F) {
                CHECK(crossed < order.size());
                const auto* door = game.FindPortalEntry(*cell);
                CHECK(door && door->id == order[crossed]);
                CHECK(e.position == game.Grid().CellCenter(*cell));
                if (++waitingTicks == 60) {
                    const float remaining = e.waypointWaitRemaining;
                    game.TogglePause();
                    game.Update(5.0F);
                    CHECK(e.waypointWaitRemaining == remaining);
                    game.TogglePause();
                }
            }
            if (e.teleportGeneration > crossed) {
                CHECK(waitingTicks == 180);
                waitingTicks = 0;
                CHECK(crossed < order.size() && e.teleportGeneration == crossed+1);
                bool matched = false;
                for (const auto& door : level.config.portals)
                    if (door.id == order[crossed] && last == door.entryCell && *cell == door.exitCell)
                        matched = true;
                CHECK(matched);
                ++crossed;
            }
            last = *cell;
        }
    }
    CHECK(crossed == order.size() && last == TileCoord{8,3});
    CHECK(second && third && game.GetPhase() == Game::Phase::Defeat && game.Boss().phase == 0);
    level.config.id = LevelId::Custom;
    game.SetLevel(level);
    game.StartWave();
    for (int i = 0; i < 2400; ++i) {
        AdvanceWithoutEscorts(game);
        CHECK(game.Boss().phase == 0);
    }
    CHECK(game.GetPhase() == Game::Phase::Victory);
    return 0;
}
