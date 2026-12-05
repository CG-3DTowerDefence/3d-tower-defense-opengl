#include "Deployment.h"
#include "LevelMap.h"
#include "Picking.h"

#include <iostream>
#include <vector>

namespace {

using Placement = Game::Placement;
constexpr TileCoord kPrimary{6, 2};
constexpr TileCoord kNorthEntrance{5, 1};
constexpr TileCoord kNorthExit{9, 1};
constexpr TileCoord kChoke{4, 4};
constexpr float kStep = 0.01F;
int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void TestPlacement() {
    Game game;
    Deployment deployment;
    Expect(game.AvailableBoxes() == 3 && game.Routes().Next({5, 2}) == kPrimary,
           "start with three box slots and take the direct road");
    Expect(game.CheckBoxPlacement(kEntryCell) == Placement::BoxSiteRequired &&
           game.CheckBoxPlacement(kGoalCell) == Placement::BoxSiteRequired &&
           game.CheckBoxPlacement({2, 1}) == Placement::BoxSiteRequired &&
           game.CheckBoxPlacement({1, 5}) == Placement::BoxSiteRequired,
           "entry, goal, obstacles and unmarked roads reject boxes");
    const TileCoord towerCell{1, 4};
    game.PlaceTower({towerCell, TowerPreset::Line, Facing::South});
    Expect(game.CheckBoxPlacement(towerCell) == Placement::Occupied,
           "existing towers reject box placement");
    Expect(game.PlaceBox(kChoke) == Placement::RouteBlocked && game.AvailableBoxes() == 3,
           "reject closing the only route without using a slot");
    Expect(deployment.SelectBox(game) == Placement::Allowed &&
           deployment.ConfirmBox(game, kPrimary) == Placement::Allowed &&
           deployment.Stage() == DeploymentStage::Idle && game.AvailableBoxes() == 2 &&
           game.Cost() == 2 && game.Routes().Next({5, 2}) == kNorthEntrance,
           "one-click deployment consumes a slot, preserves cost, and updates the route");
    Expect(game.CheckBoxPlacement(kNorthEntrance) == Placement::RouteBlocked &&
           game.CheckBoxPlacement(kPrimary) == Placement::Occupied,
           "a second box cannot close a detour or occupy an existing box");
    Expect(game.PlaceBox({8, 2}) == Placement::Allowed &&
           game.PlaceBox({11, 5}) == Placement::Allowed && game.AvailableBoxes() == 0 &&
           deployment.SelectBox(game) == Placement::NoBoxes &&
           game.PlaceBox({12, 5}) == Placement::NoBoxes, "three boxes disable the card and fourth placement");

    const auto center = game.Grid().CellCenter(kPrimary);
    const Ray down{center + glm::vec3{0.0F, 2.0F, 0.0F}, {0.0F, -1.0F, 0.0F}};
    deployment.Inspect(game, PickStructure(down, game));
    Expect(deployment.Stage() == DeploymentStage::InspectingBox &&
           deployment.Retreat(game) && game.AvailableBoxes() == 1 &&
           !PickStructure(down, game), "select and retreat the crate to recover one slot");
    Expect(game.RetreatBox({8, 2}) && game.Routes().Next({5, 2}) == kPrimary &&
           game.PlaceBox(kPrimary) == Placement::Allowed, "removing barriers restores the short road and permits reuse");
    game.Reset();
    Expect(game.Boxes().empty() && game.AvailableBoxes() == 3 &&
           game.Routes().Next({5, 2}) == kPrimary, "reset clears boxes and restores the flow field");
}

void TestLiveDetour() {
    Game game;
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    bool placed = false;
    bool detectedEnemy = false;
    bool turnedNorth = false;
    bool restored = false;
    bool checkedStranding = false;
    bool continuous = true;
    for (int frame = 0; frame < 1500; ++frame) {
        game.Update(kStep);
        if (game.Enemies().empty() || game.Enemies().front().id != 1) {
            break;
        }
        const auto& enemy = game.Enemies().front();
        const auto cell = game.Grid().WorldToCell(enemy.position);
        const auto before = enemy.position;
        if (cell == kChoke) {
            detectedEnemy |= game.CheckBoxPlacement(kChoke) == Placement::EnemyOccupied;
        }
        if (!placed && cell == TileCoord{5, 2}) {
            placed = game.PlaceBox(kPrimary) == Placement::Allowed;
            continuous &= game.Enemies().front().position == before;
        }
        if (placed && cell == TileCoord{7, 0}) {
            turnedNorth = true;
            // Reopen the primary lane while the leading enemy is in the detour.
            if (!restored) {
                restored = game.RetreatBox(kPrimary);
                continuous &= game.Enemies().front().position == before;
            }
        }
        if (restored && cell == TileCoord{8, 0}) {
            checkedStranding = true;
            Expect(game.PlaceBox(kNorthEntrance) == Placement::Allowed &&
                   game.Routes().ReachesGoal(kEntryCell), "the main lane can stay open while the detour closes behind an enemy");
            Expect(game.CheckBoxPlacement(kNorthExit) == Placement::RouteBlocked &&
                   game.Routes().ReachesGoal(*cell), "reject trapping a live enemy even if the entry still reaches the goal");
            break;
        }
        game.Update(kStep);
        if (!game.Enemies().empty() && game.Enemies().front().id == 1) {
            continuous &= glm::length(game.Enemies().front().position - before) <= 2.0F * kStep + 0.001F;
        }
    }
    Expect(placed && detectedEnemy && turnedNorth && restored && continuous,
           "live enemies turn at tile centers without teleporting or crossing the blocked tile");
    Expect(checkedStranding, "the first enemy reached the segment used for the stranding test");
    const int startingHealth = game.BaseHealth();
    for (int frame = 0; frame < 1800 && game.BaseHealth() == startingHealth; ++frame) {
        game.Update(kStep);
    }
    Expect(game.BaseHealth() < startingHealth, "rerouted enemies eventually reach the base");
}

} // namespace

int main() {
    TestPlacement();
    TestLiveDetour();
    return failures == 0 ? 0 : 1;
}
