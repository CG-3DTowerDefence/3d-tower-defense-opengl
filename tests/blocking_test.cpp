#include "Deployment.h"
#include "LevelMap.h"
#include "Picking.h"

#include <iostream>

namespace {

constexpr TileCoord kTower{1, 5};
int failures = 0;

void Expect(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void Step(Game& game, int frames) {
    for (int i = 0; i < frames; ++i) {
        game.Update(0.01F);
    }
}

void Start(Game& game) {
    game.ForceEnvironment(EnvironmentState::Normal);
    Expect(game.PlaceTower({kTower, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
           "ground tower can deploy on the main route");
    game.StartWave();
}

Ray Down(glm::vec3 p) {
    return {p + glm::vec3{0.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}};
}

void TestCapacityAndRetreat() {
    Game game;
    Start(game);
    Expect(game.Routes().Next(kEntryCell) == kTower && game.Routes().Next(kTower) == TileCoord{2, 5},
           "placing a tower leaves the road through its tile open");
    Step(game, 15);
    Expect(game.FindEnemy(1) && !game.FindEnemy(1)->blockedBy,
           "enemy is not blocked while still in the adjacent entrance tile");
    Step(game, 355);
    const auto* first = game.FindEnemy(1);
    const auto* second = game.FindEnemy(2);
    const auto* third = game.FindEnemy(3);
    Expect(first && second && third && first->blockedBy == kTower && second->blockedBy == kTower &&
           game.Grid().WorldToCell(first->position) == kTower &&
           !third->blockedBy && third->position.x > first->position.x &&
           third->position.x > game.Grid().CellCenter(kTower).x + 0.5F &&
           game.BlockedCount(kTower) == 2, "two same-tile slots fill and the third enemy leaves the tower tile");
    Expect(first && second && game.Grid().WorldToCell(game.EnemyDisplayPosition(*first)) == kTower &&
           game.Grid().WorldToCell(game.EnemyDisplayPosition(*second)) == kTower &&
           game.EnemyDisplayPosition(*first) != game.EnemyDisplayPosition(*second),
           "both blocked enemies have distinct display positions on the tower tile");
    Expect(game.FindTower(kTower) && game.FindTower(kTower)->health < Game::kTowerHealth,
           "blocked enemies counterattack");
    if (!first) {
        return;
    }
    const auto before = first->position;
    Expect(game.RetreatTower(kTower) && !first->blockedBy && game.BlockedCount(kTower) == 0,
           "retreat releases slots immediately");
    Step(game, 12);
    first = game.FindEnemy(1);
    Expect(first && first->position.x > before.x, "released enemy resumes the route");
}

void TestCombatReleaseAndRecon() {
    Game game;
    Start(game);
    Step(game, 50);
    const auto* first = game.FindEnemy(1);
    Expect(first && first->blockedBy == kTower, "first enemy is blocked");
    if (!first) {
        return;
    }
    Deployment selection;
    const auto hit = PickInspection(Down(game.EnemyDisplayPosition(*first)), game);
    Expect(hit.enemy == 1 && !hit.cell, "ray selects the enemy model");
    selection.InspectEnemy(game, 1);
    Expect(selection.Stage() == DeploymentStage::InspectingEnemy && selection.InspectedEnemy() == 1,
           "recon stores the enemy id");
    Expect(game.TryDisplaceEnemy(1, {0, 1}) == Game::Displacement::Moved &&
           game.BlockedCount(kTower) == 0, "displacement frees the slot immediately");
    Step(game, 26);
    selection.ValidateInspection(game);
    Expect(!game.FindEnemy(1) && game.Kills() == 1 && selection.Stage() == DeploymentStage::Idle,
           "pit death clears the selected id and counts one kill");
    Step(game, 150);
    Expect(game.FindEnemy(2) && game.FindEnemy(2)->blockedBy == kTower, "freed slot is reused");
    game.ForceEnvironment(EnvironmentState::Tide);
    Step(game, 95);
    Expect(game.IsFlooded(kTower) && game.BlockedCount(kTower) == 0, "flooding disables blocking");

    game.Reset();
    Start(game);
    Step(game, 850);
    Expect(!game.FindTower(kTower) && game.BlockedCount(kTower) == 0, "melee defeat releases the blocker");
}

void TestNeighborTowerAndRoadOccupancy() {
    Game game(Game::kMaxCost);
    game.ForceEnvironment(EnvironmentState::Normal);
    Expect(game.PlaceTower({kHasteTowerCell, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
           "ground tower can still deploy next to the road");
    constexpr TileCoord boxSite{6, 2};
    Expect(game.PlaceTower({boxSite, TowerPreset::Push, Facing::North}) == Game::Placement::Allowed &&
           game.CheckBoxPlacement(boxSite) == Game::Placement::Occupied,
           "tower occupies a road construction site without acting as a route box");
    game.StartWave();
    Step(game, 95);
    Expect(game.FindEnemy(1) && !game.FindEnemy(1)->blockedBy &&
           game.BlockedCount(kHasteTowerCell) == 0, "a tower cannot block the tile it faces");
}

void TestDeployOnEnemyWhilePaused() {
    Game game;
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    Step(game, 55);
    const auto* enemy = game.FindEnemy(1);
    Expect(enemy && game.Grid().WorldToCell(enemy->position) == kTower, "enemy enters the road tile");
    if (!enemy) {
        return;
    }
    const auto position = enemy->position;
    game.TogglePause();
    Deployment deployment;
    Expect(deployment.Select(game, TowerPreset::Line) == Game::Placement::Allowed &&
           deployment.Lock(game, kTower) == Game::Placement::Allowed &&
           deployment.Confirm(game) == Game::Placement::Allowed, "deployment accepts an occupied road tile");
    Expect(enemy->blockedBy == kTower && game.BlockedCount(kTower) == 1 &&
           enemy->position == position && game.FindTower(kTower)->health == Game::kTowerHealth,
           "confirmation blocks immediately without moving the enemy or advancing combat");
    game.TogglePause();
    Step(game, 20);
    enemy = game.FindEnemy(1);
    Expect(enemy && enemy->blockedBy == kTower && enemy->position == position,
           "enemy stays in place after resuming the wave");
}

void TestTerrainSelection() {
    Game game;
    Deployment selection;
    for (const auto cell : {kOriginiumTowerCell, kHealTowerCell, kHasteTowerCell, kDisplacementPitCell}) {
        const auto hit = PickInspection(Down(game.Grid().CellCenter(cell)), game);
        selection.Inspect(game, hit.cell);
        Expect(selection.Stage() == DeploymentStage::InspectingFloor && selection.InspectedCell() == cell,
               "each special floor and pit can be inspected");
    }
    game.PlaceTower({kHasteTowerCell, TowerPreset::Line, Facing::South});
    selection.Inspect(game, PickInspection(Down(game.Grid().CellCenter(kHasteTowerCell)), game).cell);
    Expect(selection.Stage() == DeploymentStage::InspectingTower, "tower takes priority over haste floor");
    selection.Inspect(game, TileCoord{0, 0});
    Expect(selection.Stage() == DeploymentStage::Idle, "ordinary ground closes recon");
}

} // namespace

int main() {
    TestCapacityAndRetreat();
    TestCombatReleaseAndRecon();
    TestNeighborTowerAndRoadOccupancy();
    TestDeployOnEnemyWhilePaused();
    TestTerrainSelection();
    return failures == 0 ? 0 : 1;
}
