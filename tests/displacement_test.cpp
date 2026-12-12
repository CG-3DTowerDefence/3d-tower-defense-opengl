#include "Game.h"
#include "LevelMap.h"

#include <algorithm>
#include <iostream>

namespace {

using Result = Game::Displacement;
constexpr TileCoord kRoadByPit{1, 5};
constexpr TileCoord kSouth{0, 1};
constexpr TileCoord kWest{-1, 0};
constexpr float kStep = 0.01F;
int failures = 0;

void Expect(bool value, const char* issue) {
    if (!value) {
        std::cerr << "FAIL: " << issue << '\n';
        ++failures;
    }
}

const Game::Enemy* Find(const Game& game, std::uint32_t id) {
    const auto found = std::find_if(game.Enemies().begin(), game.Enemies().end(),
        [id](const Game::Enemy& enemy) { return enemy.id == id; });
    return found == game.Enemies().end() ? nullptr : &*found;
}

bool WaitFor(Game& game, std::uint32_t id, TileCoord cell) {
    for (int frame = 0; frame < 1200 && game.GetPhase() == Game::Phase::Wave; ++frame) {
        if (const auto* enemy = Find(game, id)) {
            if (game.Grid().WorldToCell(enemy->position) == cell) {
                return true;
            }
        }
        game.Update(kStep);
    }
    return false;
}

void Start(Game& game) {
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    game.Update(static_cast<float>(Game::kLogicStepSeconds));
}

void TestWeightAndPit() {
    Game game;
    Start(game);
    Expect(game.TryDisplaceEnemy(1, kWest) == Result::Blocked, "map edge blocks a one-tile push");
    Expect(game.TryDisplaceEnemy(1, {1, 1}) == Result::Unavailable, "diagonal displacement is rejected");
    Expect(WaitFor(game, 2, kRoadByPit), "weight 2 enemy reaches the pit lane");
    if (const auto* enemy = Find(game, 2)) {
        const auto start = enemy->position;
        Expect(game.EffectiveWeight(*enemy) == 2 && game.TryDisplaceEnemy(2, kSouth) == Result::TooHeavy &&
               enemy->position == start && !enemy->forced, "weight 2 cannot move before lightening");
        Expect(game.SetEnemyWeightReduction(2, 1) && game.EffectiveWeight(*enemy) == 1 &&
               game.TryDisplaceEnemy(2, kSouth) == Result::Moved && enemy->position == start,
               "one point of reduction permits a gradual push into the pit");
        game.Update(0.05F);
        Expect(Find(game, 2) && Find(game, 2)->position.z > start.z &&
               Find(game, 2)->position.z < start.z + 1.0F && game.Kills() == 0,
               "position interpolates before the enemy crosses the pit rim");
        game.TogglePause();
        game.Update(1.0F);
        Expect(Find(game, 2) && game.FallingEnemies().empty(), "pause stops an in-flight shove");
        game.TogglePause();
        game.Update(0.18F);
        Expect(!Find(game, 2) && game.Kills() == 1 && game.FallingEnemies().size() == 1,
               "pit entry counts exactly one kill and starts a falling animation");
        game.Update(Game::kPitFallSeconds);
        Expect(game.FallingEnemies().empty() && game.Kills() == 1, "falling visual expires without a second kill");
    }
    Expect(WaitFor(game, 3, kRoadByPit), "weight 3 enemy reaches the pit lane");
    if (const auto* enemy = Find(game, 3)) {
        game.SetEnemyWeightReduction(3, 99);
        game.ToggleDemoLightening();
        Expect(game.EffectiveWeight(*enemy) == 3 && game.TryDisplaceEnemy(3, kSouth) == Result::TooHeavy,
               "weight 3 remains immovable under both kinds of reduction");
    }
    Expect(WaitFor(game, 4, kRoadByPit) && game.TryDisplaceEnemy(4, kSouth) == Result::PitImmune &&
           Find(game, 4) && !Find(game, 4)->forced, "pit resistance stops an otherwise light enemy at the rim");
    game.Reset();
    Expect(game.FallingEnemies().empty() && !game.DemoLightening(), "reset clears demo and fall state");
}

void TestRecoveryAndBlockers() {
    Game game;
    Start(game);
    constexpr TileCoord ground{1, 4};
    Expect(WaitFor(game, 1, {1, 5}), "first enemy reaches the side lane");
    Expect(game.TryDisplaceEnemy(1, {0, -1}) == Result::Moved, "open same-height terrain accepts displacement");
    Expect(game.PlaceTower({ground, TowerPreset::Line, Facing::North}) == Game::Placement::Allowed,
           "a pending displacement does not reserve the target against tower placement");
    game.Update(0.19F);
    Expect(Find(game, 1) && game.Grid().WorldToCell(Find(game, 1)->position) == ground,
           "enemy enters the off-road haste tile");
    game.Update(0.08F);
    Expect(Find(game, 1) && !Find(game, 1)->forced && Find(game, 1)->blockedBy == ground,
           "the tower blocks the enemy after its existing shove finishes");
    Expect(game.RetreatTower(ground), "off-road tower can be retreated");
    Expect(WaitFor(game, 1, {2, 5}), "off-road enemy rejoins the route and keeps moving");

    Game boxes;
    boxes.PlaceBox({6, 2});
    Start(boxes);
    Expect(WaitFor(boxes, 1, {5, 2}) && boxes.TryDisplaceEnemy(1, {1, 0}) == Result::Blocked,
           "a route box prevents shoving across its tile");
    Game ledge;
    Start(ledge);
    Expect(WaitFor(ledge, 1, {4, 4}) && ledge.TryDisplaceEnemy(1, {1, 0}) == Result::Blocked,
           "a raised ledge blocks a horizontal shove");
}

void TestTowerSkills(TowerPreset preset, TileCoord cell, Facing facing) {
    Game game;
    Expect(game.PlaceTower({cell, preset, facing}) == Game::Placement::Allowed && game.Cost() == 0,
           "displacement operator deploys with normal payment");
    Start(game);
    for (int i = 0; i < 300 && game.Kills() == 0; ++i) {
        game.Update(kStep);
    }
    Expect(game.Kills() == 1 && !game.FallingEnemies().empty() &&
           game.Grid().WorldToCell(game.FallingEnemies().front().bottom) == kDisplacementPitCell,
           "the facing-based automatic skill sends the light enemy into the dedicated pit");
}

} // namespace

int main() {
    TestWeightAndPit();
    TestRecoveryAndBlockers();
    TestTowerSkills(TowerPreset::Push, kPushDemoCell, Facing::South);
    TestTowerSkills(TowerPreset::Pull, kPullDemoCell, Facing::North);
    return failures == 0 ? 0 : 1;
}
