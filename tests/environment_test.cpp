#include "Deployment.h"
#include "LevelMap.h"

#include <cmath>
#include <iostream>

namespace {

using State = EnvironmentState;
using Placement = Game::Placement;
constexpr TowerPreset kLine = TowerPreset::Line;
constexpr TowerPreset kFan = TowerPreset::Fan;
constexpr float kStep = 0.01F;
int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void TestSchedule() {
    const MapGrid grid(16, 8, 1.0F);
    Environment environment(grid, {0, 5});
    environment.Update(20.0F, false);
    Expect(environment.State() == State::Normal, "the schedule waits for the wave");
    environment.Update(5.0F, true);
    Expect(environment.State() == State::Tide && environment.Tide() == TideDirection::Rising,
           "the wave schedule raises the tide");
    environment.Update(6.0F, true);
    Expect(environment.Tide() == TideDirection::Ebbing, "the wave schedule triggers ebb");
    environment.Force(State::Freeze);
    environment.Update(5.0F, true);
    Expect(!environment.IsAutomatic() && environment.State() == State::Freeze,
           "manual overrides hold even after the schedule advances");
    environment.ResumeAutomatic();
    Expect(environment.State() == State::Darkness && environment.IsAutomatic(),
           "automatic mode resumes at the current wave time");
    environment.Reset();
    Expect(environment.State() == State::Normal && environment.IsAutomatic(),
           "reset restores the normal automatic start");
}

void TestTide() {
    Game game(Game::kMaxCost);
    game.ForceEnvironment(State::Tide);
    const auto& environment = game.GetEnvironment();
    const float start = environment.WaterHeight();
    game.Update(0.50F);
    Expect(start < environment.WaterHeight() && environment.WaterHeight() < 0.0F,
           "rising water starts below ground and moves smoothly");
    game.Update(2.0F);
    Expect(game.IsFlooded({1, 4}) && !game.IsFlooded({0, 6}) &&
           environment.WaterHeight() + Environment::kMaxWaveHeight < 1.0F,
           "high tide floods low ground and all crests clear the platforms");

    Expect(game.PlaceTower({{1, 4}, kLine, Facing::South}) == Placement::Allowed,
           "low ground remains buildable at high tide");
    game.StartWave();
    for (int i = 0; i < 80; ++i) {
        game.Update(kStep);
    }
    Expect(game.FindEnemy(1) && game.FindEnemy(1)->health < Game::kEnemyHealth,
           "a flooded tower can shoot and damage a passing enemy");
    if (!game.Enemies().empty()) {
        const float travelled = game.Enemies().front().position.x - game.Grid().CellCenter({0, 5}).x;
        Expect(std::abs(travelled - 0.80F) < 0.001F, "low ground halves enemy speed");
    } else {
        Expect(false, "low ground has a live enemy to measure");
    }

    game.ForceEnvironment(State::Tide, TideDirection::Ebbing);
    const float high = environment.WaterHeight();
    game.Update(0.1F);
    Expect(environment.WaterHeight() < high && game.IsFlooded({1, 4}),
           "ebb begins smoothly without instantly drying the tile");
    game.Update(2.4F);
    Expect(!game.IsFlooded({1, 4}) && environment.WaterHeight() < 0.0F,
           "ebb lowers the water below ground");
    for (int i = 0; i < 400 && game.Projectiles().empty(); ++i) {
        game.Update(kStep);
    }
    Expect(!game.Projectiles().empty(), "the ground tower keeps firing after ebb");

    game.Reset();
    game.ForceEnvironment(State::Tide);
    game.Update(2.5F);
    game.PlaceTower({{0, 6}, kFan, Facing::North});
    game.StartWave();
    game.Update(kStep);
    Expect(!game.Projectiles().empty(), "high-platform towers still fire during high tide");
}

void TestTideFireRate() {
    const auto measureShotInterval = [](State state, bool onPad) {
        Game game(Game::kMaxCost);
        game.ForceEnvironment(state);
        game.Update(2.5F);
        if (onPad) {
            Expect(game.PlacePad(kPillarAttackCell) == Placement::Allowed, "the firing tile accepts a pad");
        }
        Expect(game.PlaceTower({kPillarAttackCell, kLine, Facing::North}) == Placement::Allowed,
               "a tower can aim at the same stationary pillar in all conditions");
        game.StartWave();
        game.Update(kStep);
        Expect(!game.Projectiles().empty(), "a ready tower fires its first shot immediately");
        for (int frame = 1; frame <= 160; ++frame) {
            const auto* tower = game.FindTower(kPillarAttackCell);
            if (!tower) {
                break;
            }
            const float previousCooldown = tower->cooldown;
            game.Update(kStep);
            tower = game.FindTower(kPillarAttackCell);
            if (tower && tower->cooldown > previousCooldown) {
                return frame * kStep;
            }
        }
        return 0.0F;
    };

    const float dry = measureShotInterval(State::Normal, false);
    const float submerged = measureShotInterval(State::Tide, false);
    const float afloat = measureShotInterval(State::Tide, true);
    Expect(dry > 0.0F && submerged > 0.0F && std::abs(submerged - 2.0F * dry) <= 2.0F * kStep,
           "submerged shots take twice as long to recharge");
    Expect(dry > 0.0F && std::abs(afloat - dry) < kStep, "pads preserve the dry firing rate");
}

void TestDarkness() {
    Game game(Game::kMaxCost);
    Deployment deployment;
    deployment.Select(game, kLine);
    Expect(deployment.Lock(game, {6, 1}) == Placement::Allowed, "a distant tile locks in daylight");
    game.ForceEnvironment(State::Darkness);
    Expect(deployment.Confirm(game) == Placement::Dark && game.Towers().empty(),
           "placement is checked again if the chosen tile becomes dark");
    Expect(game.CheckPlacement({1, 4}, kLine) == Placement::Allowed,
           "the entrance beacon enables the first deployment");
    Expect(game.PlaceTower({{1, 4}, kLine, Facing::East}) == Placement::Allowed,
           "a tower can be placed in the beacon light");
    const auto& environment = game.GetEnvironment();
    Expect(!environment.IsDark({6, 4}) && !environment.IsDark({5, 5}) &&
           !environment.IsDark({1, 3}) && environment.IsDark({1, 2}),
           "the tower illuminates its neighbors and a longer widening region ahead");

    game.Reset();
    Expect(game.PlaceTower({{6, 1}, kLine, Facing::South}) == Placement::Allowed,
           "a daylight tower can light a later section of the route");
    game.ForceEnvironment(State::Darkness);
    game.StartWave();
    game.Update(kStep);
    bool accelerated = false;
    bool recovered = false;
    for (int i = 0; i < 260; ++i) {
        if (game.Enemies().empty() || game.Enemies().front().id != 1) {
            break;
        }
        const auto& enemy = game.Enemies().front();
        const bool dark = game.IsEmpowered(enemy);
        const float x = enemy.position.x;
        game.Update(kStep);
        if (game.Enemies().empty() || game.Enemies().front().id != 1) {
            break;
        }
        const auto& moved = game.Enemies().front();
        if (dark && game.IsEmpowered(moved)) {
            accelerated |= moved.position.x - x > 0.028F;
        }
        if (dark && !game.IsEmpowered(moved)) {
            const float litX = moved.position.x;
            game.Update(kStep);
            if (!game.Enemies().empty() && game.Enemies().front().id == 1) {
                recovered = std::abs(game.Enemies().front().position.x - litX - 0.02F) < 0.001F;
            }
            break;
        }
    }
    Expect(accelerated && recovered, "dark enemies speed up and immediately recover on entering light");
}

void TestFreeze() {
    Game game(Game::kMaxCost);
    game.PlaceTower({{0, 6}, kFan, Facing::South});
    game.ForceEnvironment(State::Freeze);
    game.PlaceTower({{1, 4}, kLine, Facing::South});
    Expect(game.Towers().size() == 2, "both ground and high-platform deployments succeed");
    if (game.Towers().size() != 2) {
        return;
    }
    Expect(!game.Towers()[0].IsFrozen() && game.Towers()[1].IsFrozen() &&
           game.Towers()[1].effects.frozenRemaining == Game::kDeploymentFreezeSeconds,
           "only new deployments freeze for ten seconds");
    game.Update(9.0F);
    game.StartWave();
    game.Update(0.75F);
    Expect(!game.Enemies().empty() && game.Projectiles().empty(),
           "a frozen tower does not attack the enemy standing in its range");
    if (!game.Enemies().empty()) {
        const float startX = game.Grid().CellCenter({0, 5}).x;
        Expect(std::abs(game.Enemies().front().position.x - startX - 0.90F) < 0.001F,
               "enemies move at 60 percent speed in freeze");
    }
    game.ForceEnvironment(State::Normal);
    game.Update(0.125F);
    Expect(game.Towers()[1].IsFrozen() && game.Projectiles().empty(),
           "leaving freeze keeps the remaining deployment timer");
    game.Update(0.125F);
    Expect(!game.Towers()[1].IsFrozen() && !game.Projectiles().empty(),
           "the tower attacks again when its own timer expires");
}

void TestStorm() {
    Game game(Game::kMaxCost);
    game.PlaceTower({{0, 6}, kFan, Facing::South});
    game.ForceEnvironment(State::OriginiumStorm);
    game.Update(0.75F);
    game.PlaceTower({{1, 4}, kLine, Facing::South});
    if (game.Towers().size() != 2) {
        Expect(false, "storm allows deployment");
        return;
    }
    game.Update(0.25F);
    Expect(game.Towers()[0].health == 9 && game.Towers()[1].health == 10,
           "storm damage ticks independently for each tower, even during build");
    game.Update(0.5F);
    game.ForceEnvironment(State::Freeze);
    game.ForceEnvironment(State::OriginiumStorm);
    game.Update(0.5F);
    Expect(game.Towers()[0].health == 9 && game.Towers()[1].health == 10,
           "switching away clears partial storm damage immediately");
    game.Update(0.5F);
    Expect(game.Towers()[0].health == 8 && game.Towers()[1].health == 9,
           "re-entering the storm starts fresh damage intervals");
    game.Update(30.0F);
    Expect(game.Towers()[0].health == 1 && game.Towers()[1].health == 1,
           "large storm steps preserve the 1 HP floor");
    game.ResumeEnvironmentSchedule();
    game.PlaceTower({{2, 4}, kFan, Facing::South});
    game.Update(2.0F);
    Expect(game.Towers().size() == 3 && game.Towers().back().health == Game::kTowerHealth &&
           game.Towers()[0].health == 1, "outside the storm towers neither lose nor regain health");
    game.Reset();
    Expect(game.Towers().empty() && game.GetEnvironment().State() == State::Normal,
           "reset clears storm and tower state");
}

} // namespace

int main() {
    TestSchedule();
    TestTide();
    TestTideFireRate();
    TestDarkness();
    TestFreeze();
    TestStorm();
    return failures == 0 ? 0 : 1;
}
