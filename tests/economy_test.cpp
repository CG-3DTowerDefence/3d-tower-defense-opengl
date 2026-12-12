#include "Deployment.h"
#include "Picking.h"

#include <iostream>

namespace {

using Result = Game::Placement;
using Stage = DeploymentStage;
constexpr TowerPreset kLine = TowerPreset::Line;
constexpr TowerPreset kFan = TowerPreset::Fan;
constexpr TileCoord kFirst{1, 4};
constexpr TileCoord kSecond{6, 1};
constexpr TileCoord kHigh{2, 4};
int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void TestCostAndTime() {
    Game game;
    Deployment deployment;
    game.Update(2.0F);
    Expect(game.Cost() == 10 && deployment.Select(game, kFan) == Result::InsufficientCost &&
           deployment.Stage() == Stage::Idle, "build phase does not generate cost and locks the 12-cost card");
    Expect(deployment.Select(game, kLine) == Result::Allowed &&
           deployment.Lock(game, kFirst) == Result::Allowed && game.Cost() == 10,
           "selecting and aiming reserve no cost");
    Expect(deployment.Confirm(game) == Result::Allowed && game.Cost() == 2 &&
           game.PlaceTower({kSecond, kLine, Facing::South}) == Result::InsufficientCost,
           "successful confirmation alone pays exactly eight");

    game.StartWave();
    game.Update(0.5F);
    game.TogglePause();
    game.Update(5.0F);
    Expect(game.Cost() == 2, "pause freezes income");
    game.ToggleSpeed();
    game.TogglePause();
    game.Update(0.75F);
    Expect(game.Cost() == 4, "double speed advances accumulated cost and wave time twice as fast");

    Game recheck(12);
    deployment.Select(recheck, kLine);
    deployment.Lock(recheck, kFirst);
    Expect(recheck.PlaceTower({kHigh, kFan, Facing::West}) == Result::Allowed &&
           deployment.Confirm(recheck) == Result::InsufficientCost &&
           recheck.Cost() == 0 && !recheck.FindTower(kFirst) &&
           deployment.Stage() == Stage::HoverGhost, "confirmation rechecks cost after another placement");
}

void TestRetreatAndLighting() {
    Game game(Game::kMaxCost);
    Deployment deployment;
    game.PlaceTower({kFirst, kLine, Facing::East});
    game.PlaceTower({kSecond, kLine, Facing::South});
    game.ForceEnvironment(EnvironmentState::Darkness);
    const auto& grid = game.Grid();
    const glm::vec3 center = grid.CellCenter(kFirst);
    const Ray fromAbove{center + glm::vec3{0.0F, 2.0F, 0.0F}, {0.0F, -1.0F, 0.0F}};
    Expect(PickStructure(fromAbove, game) == kFirst, "the tower body wins over terrain behind it");
    deployment.Inspect(game, PickStructure(fromAbove, game));
    Expect(deployment.Stage() == Stage::InspectingTower && !deployment.Preset() &&
           !game.GetEnvironment().IsDark({3, 4}), "inspection has its own mode and tower light is active");
    deployment.Select(game, kFan);
    deployment.Inspect(game, kFirst);
    Expect(deployment.Stage() == Stage::HoverGhost && !deployment.InspectedCell(),
           "card selection closes inspection and deployment prevents inspecting");
    deployment.Cancel();
    deployment.Inspect(game, kFirst);
    Expect(deployment.Retreat(game) && deployment.Stage() == Stage::Idle &&
           !PickStructure(fromAbove, game) && game.Cost() == 87, "retreat clears the body and returns four cost");
    Expect(game.GetEnvironment().IsDark({3, 4}) && !game.GetEnvironment().IsDark({5, 4}) &&
           !game.GetEnvironment().IsDark({0, 5}), "retreat removes only that tower's light");
    Expect(!game.RetreatTower(kFirst) && game.Cost() == 87 &&
           game.CheckPlacement(kFirst, kLine) == Result::Redeploying,
           "no double refund and cooldown prevents immediate redeployment");
    game.TogglePause();
    game.Update(20.0F);
    Expect(game.RedeployRemaining(kLine) == 10.0F, "pause also freezes redeploy cooldown");
    game.TogglePause();
    game.ToggleSpeed();
    game.Update(5.0F);
    Expect(game.CardAvailability(kLine) == Result::Allowed && game.Cost() == 87,
           "cooldown clears in ten game seconds without build-phase income");
}

void TestEnvironmentalRetreat() {
    Game capped(98);
    capped.PlaceTower({kFirst, kLine, Facing::North});
    capped.ForceEnvironment(EnvironmentState::OriginiumStorm);
    capped.StartWave();
    capped.Update(7.0F);
    Expect(capped.FindTower(kFirst) && capped.FindTower(kFirst)->health < Game::kTowerHealth,
           "storm damages the tower before retreat");
    const auto inFlight = capped.Projectiles().size();
    Expect(capped.Cost() == 97 && capped.RetreatTower(kFirst) && capped.Cost() == Game::kMaxCost,
           "retreat of a damaged tower caps the refund at 99");
    Expect(capped.Projectiles().size() == inFlight && !capped.FindTower(kFirst) &&
           capped.RedeployRemaining(kLine) > 0, "retreat preserves the flight queue and starts cooldown");

    Game firing(99);
    firing.PlaceTower({kFirst, kLine, Facing::South});
    firing.StartWave();
    for (int i = 0; i < 60 && firing.Projectiles().empty(); ++i) firing.Update(1.0F / 60);
    const auto owner = firing.Towers().front().combat.id;
    Expect(firing.Projectiles().size() == 1, "first line shot is airborne before retreat");
    Expect(firing.RetreatTower(kFirst) && !firing.FindTower(kFirst), "retire the shooter before impact");
    Expect(firing.Projectiles().size() == 1 && firing.Projectiles().front().damageOwnerId == owner,
           "a live projectile retains the retired tower identity");
    firing.Update(0.5F);
    Expect(firing.Projectiles().empty() && firing.FindEnemy(1) &&
           firing.FindEnemy(1)->lastDamageOwnerId == owner, "the retired tower's shot lands exactly once");

    Game game;
    game.PlaceTower({kFirst, kLine, Facing::South});
    game.ForceEnvironment(EnvironmentState::Tide);
    game.Update(2.5F);
    Expect(game.IsFlooded(kFirst) && game.RetreatTower(kFirst) && !game.FindTower(kFirst),
           "flooded towers can retreat without leaving an occupied cell");
    game.Reset();
    Expect(game.Cost() == Game::kInitialCost && game.RedeployRemaining(kLine) == 0.0F &&
           game.GetEnvironment().State() == EnvironmentState::Normal && !game.IsPaused() &&
           game.Speed() == 1, "reset restores economy, environment and time controls");
}

} // namespace

int main() {
    TestCostAndTime();
    TestRetreatAndLighting();
    TestEnvironmentalRetreat();
    return failures == 0 ? 0 : 1;
}
