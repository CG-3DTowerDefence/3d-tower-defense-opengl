#include "Game.h"
#include "DeathGhost.h"

#include <iostream>
#include <iterator>

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void RunWave(Game& game) {
    game.StartWave();
    for (int frame = 0; frame < 1500; ++frame) {
        game.Update(1.0F / 60.0F);
    }
    Expect(game.IsPlaying() && game.BaseHealth() < Game::kInitialBaseHealth,
           "the undefended test wave remains playable at 25 seconds even after breaches");
    for (int frame = 1500; frame < 6000 && game.IsPlaying(); ++frame) {
        game.Update(1.0F / 60.0F);
    }
}

void TestBaseHealthCheat() {
    Game game;
    game.CheatRestoreBaseHealth();
    game.StartWave();
    for (int frame = 0; frame < 1500 && game.BaseHealth() == 99; ++frame) {
        game.Update(1.0F / 60.0F);
    }
    Expect(game.BaseHealth() < 99 && game.MaxBaseHealth() == 99,
           "breaches still damage the boosted base");
    game.CheatRestoreBaseHealth();
    Expect(game.BaseHealth() == 99 && game.MaxBaseHealth() == 99,
           "boosting again refills health without stacking");
    game.Reset();
    Expect(game.BaseHealth() == Game::kInitialBaseHealth && game.MaxBaseHealth() == Game::kInitialBaseHealth,
           "reset restores the level's original health and cap");
}

void TestIntermissionAndSpawns() {
    Game game(Game::kMaxCost);
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    for (int frame = 0; frame < 3600 && game.GetPhase() == Game::Phase::Wave; ++frame) {
        game.Update(1.0F / 60.0F);
    }
    Expect(game.GetPhase() == Game::Phase::Intermission && game.WaveNumber() == 2 &&
           game.Enemies().empty() && game.Remaining() == 18, "wave one advances to the next construction break");
    const double time = game.BuildSeconds();
    game.TogglePause();
    game.Update(10.0F);
    Expect(game.BuildSeconds() == time && game.GetPhase() == Game::Phase::Intermission,
           "global pause freezes the build countdown");
    game.TogglePause();
    game.Update(8.01F);
    Expect(game.GetPhase() == Game::Phase::Wave, "wave two starts automatically after the break");
    game.Update(0.01F);
    const auto* swift = game.FindEnemy(13);
    Expect(swift && swift->archetype == EnemyArchetype::Swift && swift->health == 15,
           "the wave spawns a distinct swift enemy and keeps enemy IDs unique");
    for (int i = 0; i < 190; ++i) {
        game.Update(1.0F / 60.0F);
    }
    const auto* armored = game.FindEnemy(15);
    Expect(armored && armored->archetype == EnemyArchetype::Armored && armored->health == 26 &&
           EnemyStatsOf(armored->archetype).armor == 1, "second wave also spawns a distinct armored enemy");
    game.Reset();
    Expect(game.WaveNumber() == 1 && game.BuildSeconds() == 0.0 && game.Remaining() == 30,
           "restart clears the wave cursor and intermission timer");
}

void TestFrostSlowAndRefund() {
    Game game(30);
    constexpr TileCoord cell{1, 4};
    Expect(game.PlaceTower({cell, TowerPreset::Slow, Facing::South}) == Game::Placement::Allowed,
           "the frost tower can deploy on low ground");
    const auto* tower = game.FindTower(cell);
    Expect(tower && game.TowerAttack(*tower) == 1 && game.Cost() == 21,
           "the frost tower has its fixed attack and deployment price");
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    bool sawSlow = false;
    for (int i = 0; i < 130; ++i) {
        game.Update(0.01F);
        const auto* target = game.FindEnemy(1);
        sawSlow |= target && target->slowedRemaining > 0.0F;
    }
    Expect(sawSlow, "a frost hit applies the slow timer");
    const int before = game.Cost();
    Expect(game.RetreatTower(cell) && game.Cost() == before + 4,
           "retreat still returns half of the base deployment cost");
}

void TestFanSplash() {
    Game game(30);
    game.ForceEnvironment(EnvironmentState::Normal);
    Expect(game.PlaceTower({{2, 5}, TowerPreset::Line, Facing::East}) == Game::Placement::Allowed &&
           game.PlaceTower({{2, 4}, TowerPreset::Fan, Facing::South}) == Game::Placement::Allowed,
           "a line tower can group enemies in the fan tower footprint");
    game.StartWave();
    bool sawSplash = false;
    for (int frame = 0; frame < 410 && !sawSplash; ++frame) {
        game.Update(0.01F);
        const auto* first = game.FindEnemy(1);
        const auto* second = game.FindEnemy(2);
        sawSplash = first && second && first->hitFlashRemaining == Game::kHitFlashSeconds &&
                    second->hitFlashRemaining == Game::kHitFlashSeconds;
    }
    Expect(sawSplash, "the fan tower can damage multiple nearby enemies in a single impact");
}

void TestPlayableVictory() {
    Game game;
    game.ForceEnvironment(EnvironmentState::Normal);
    constexpr TowerPlacement reinforcements[]{
        {{1, 7}, TowerPreset::Pull, Facing::North},
        {{2, 4}, TowerPreset::Fan, Facing::South},
        {{3, 4}, TowerPreset::Line, Facing::South},
        {{5, 5}, TowerPreset::Line, Facing::West},
        {{12, 5}, TowerPreset::Line, Facing::West},
    };
    Expect(game.PlaceTower({{1, 4}, TowerPreset::Push, Facing::South}) == Game::Placement::Allowed,
           "standard starting funds can deploy a pusher beside the pit lane");
    game.StartWave();
    std::size_t nextTower = 0;
    for (int frame = 0; frame < 9000 && game.IsPlaying(); ++frame) {
        game.Update(1.0F / 60.0F);
        if (nextTower < std::size(reinforcements) &&
            game.PlaceTower(reinforcements[nextTower]) == Game::Placement::Allowed) {
            ++nextTower;
        }
    }
    if (game.GetPhase() != Game::Phase::Victory) {
        std::cerr << "Defended run finished with " << game.BaseHealth() << " base health, "
                  << game.Kills() << " kills and " << game.Remaining() << " enemies left.\n";
    }
    Expect(game.GetPhase() == Game::Phase::Victory && game.BaseHealth() > 0 && game.Remaining() == 0,
           "a defended base can win both waves");
}

void TestPinkSheepBurst() {
    Game game(Game::kMaxCost);
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();

    std::uint32_t armoredId = 0;
    for (int frame = 0; frame < 20000 && armoredId == 0; ++frame) {
        game.Update(1.0F / 60.0F);
        for (const auto& enemy : game.Enemies()) {
            if (enemy.archetype == EnemyArchetype::Armored) {
                armoredId = enemy.id;
                break;
            }
        }
    }
    Expect(armoredId != 0, "wave two contains a pink sheep");
    const auto* armored = game.FindEnemy(armoredId);
    if (armored == nullptr) {
        return;
    }
    const glm::vec3 burstOrigin = armored->position;
    Expect(game.ApplyDamage(armoredId, 999), "the pink sheep can be defeated");
    game.Update(1.0F / 60.0F);

    int lambs = 0;
    bool animated = false;
    bool fromOrigin = true;
    for (const auto& enemy : game.Enemies()) {
        if (enemy.archetype != EnemyArchetype::Lamb) {
            continue;
        }
        ++lambs;
        animated |= enemy.spawnBurstElapsed < Game::kEnemySpawnBurstSeconds;
        fromOrigin &= glm::distance(enemy.spawnOrigin, burstOrigin) < 1.0e-5F;
    }
    Expect(lambs == Game::kLambBurstCount, "a pink sheep death bursts exactly three lambs");
    Expect(animated, "burst lambs play their spawn animation");
    Expect(fromOrigin, "burst lambs share the pink sheep death origin");

    const auto lamb = std::find_if(game.Enemies().begin(), game.Enemies().end(),
        [](const Game::Enemy& enemy) { return enemy.archetype == EnemyArchetype::Lamb; });
    if (lamb != game.Enemies().end()) {
        const std::uint32_t lambId = lamb->id;
        const glm::vec3 before = lamb->position;
        for (int frame = 0; frame < 60; ++frame) {
            game.Update(1.0F / 60.0F);
        }
        const auto* after = game.FindEnemy(lambId);
        Expect(after != nullptr && glm::distance(after->position, before) > 0.01F,
               "burst lambs join the route after their pop animation");
    }
}

} // namespace

int main() {
    TestBaseHealthCheat();
    Expect(std::abs(td::DeathGhostDuration(0.55F, td::DeathGhostTier::Normal) - 0.55F) < 1.0e-5F &&
           std::abs(td::DeathGhostDuration(0.55F, td::DeathGhostTier::Elite) - 0.85F) < 1.0e-5F &&
           std::abs(td::DeathGhostDuration(0.55F, td::DeathGhostTier::Boss) - 1.45F) < 1.0e-5F,
           "death ghost tiers extend presentation without changing the normal event envelope");
    const auto impact = td::EvaluateDeathGhostFrame(0.0F, 0.55F, 0);
    Expect(impact.hitFlash > 0.9F && impact.tiltRadians == 0.0F && impact.dissolve == 0.0F &&
           impact.scale.y < 1.0F, "death ghost starts with a frozen-pose impact squash and flash");
    const auto collapse = td::EvaluateDeathGhostFrame(0.16F, 0.55F, 0);
    Expect(collapse.tiltRadians > 0.0F && collapse.dissolve == 0.0F,
           "death ghost collapse precedes dissolution");
    const auto dissolve = td::EvaluateDeathGhostFrame(0.40F, 0.55F, 0);
    Expect(dissolve.dissolve > 0.0F && dissolve.dissolve < 1.0F && dissolve.scale.x < collapse.scale.x,
           "death ghost dissolve shrinks the final-pose actor");
    const auto ended = td::EvaluateDeathGhostFrame(0.55F, 0.55F, 0);
    Expect(ended.dissolve == 1.0F && ended.hitFlash == 0.0F,
           "death ghost reaches a fully dissolved recyclable end state");
    const auto pausedA = td::EvaluateDeathGhostFrame(0.31F, 0.85F, 1);
    const auto pausedB = td::EvaluateDeathGhostFrame(0.31F, 0.85F, 1);
    Expect(pausedA.dissolve == pausedB.dissolve && pausedA.tiltRadians == pausedB.tiltRadians,
           "death ghost sampling is deterministic while animation time is paused");

    TestIntermissionAndSpawns();
    TestFrostSlowAndRefund();
    TestFanSplash();
    TestPlayableVictory();
    TestPinkSheepBurst();
    using Placement = Game::Placement;
    constexpr TowerPreset line = TowerPreset::Line;
    constexpr TowerPreset fan = TowerPreset::Fan;
    Game game(Game::kMaxCost);
    Expect(game.CheckPlacement({0, 5}, line) == Placement::Blocked, "start rejects towers");
    Expect(game.CheckPlacement({15, 5}, line) == Placement::Blocked, "goal rejects towers");
    Expect(game.CheckPlacement({2, 1}, line) == Placement::Blocked, "obstacle rejects towers");
    Expect(game.CheckPlacement({1, 5}, line) == Placement::Allowed &&
           game.CheckPlacement({1, 5}, fan) == Placement::WrongHeight,
           "road accepts ground towers and rejects high-ground towers");
    Expect(game.CheckPlacement({-1, 5}, line) == Placement::OutsideMap, "off-map is rejected");
    Expect(game.CheckPlacement({1, 4}, fan) == Placement::WrongHeight &&
           game.CheckPlacement({2, 4}, line) == Placement::WrongHeight,
           "each card rejects the wrong height");

    Expect(game.Remaining() == 30 && game.BaseHealth() == Game::kInitialBaseHealth,
           "the two-wave test starts with its full enemy and base budgets");
    RunWave(game);
    Expect(game.GetPhase() == Game::Phase::Defeat && game.BaseHealth() == 0 &&
           game.Towers().empty(), "undefended base still reaches defeat with hazardous ground");
    Expect(game.CheckPlacement({1, 4}, line) == Placement::GameOver, "defeat disables placement");

    game.Reset();
    Expect(game.BaseHealth() == Game::kInitialBaseHealth &&
           game.GetPhase() == Game::Phase::Build && game.Enemies().empty() &&
           game.Projectiles().empty(), "reset restores build phase and clears combat state");
    Expect(game.PlaceTower({{0, 6}, fan, Facing::South}) == Placement::Allowed,
           "valid placement can face away from entrance");
    game.StartWave();
    game.Update(1.0F / 60.0F);
    Expect(game.Enemies().size() == 1 && game.Projectiles().empty(),
           "tower cannot fire at a nearby enemy behind it");

    game.Reset();
    Expect(game.PlaceTower({{1, 4}, line, Facing::South}) == Placement::Allowed,
           "ground tower placement succeeds");
    Expect(game.CheckPlacement({1, 4}, line) == Placement::Occupied, "repeat placement is rejected");
    Expect(game.PlaceTower({{0, 6}, fan, Facing::North}) == Placement::Allowed &&
           game.PlaceTower({{2, 4}, fan, Facing::South}) == Placement::Allowed,
           "high-ground tower placement succeeds");

    game.StartWave();
    game.Update(1.0F / 60.0F);
    Expect(game.Enemies().size() == 1 && game.Enemies().front().health == 20 &&
           !game.Projectiles().empty(), "a tower facing the entrance fires before dealing damage");

    bool sawHitFlash = false;
    for (int frame = 0; frame < 50; ++frame) {
        game.Update(0.01F);
        const auto* enemy = game.FindEnemy(1);
        if (enemy && enemy->hitFlashRemaining > 0.0F) {
            sawHitFlash = true;
        }
    }
    Expect(!game.Enemies().empty() && game.Enemies().front().health < Game::kEnemyHealth &&
           game.Enemies().front().health > 0 && game.BaseHealth() == Game::kInitialBaseHealth,
           "directional projectiles deal damage without instantly killing a healthy enemy");
    Expect(sawHitFlash, "projectile impact starts a visible pulse");
    for (int frame = 0; frame < 70; ++frame) {
        const auto* enemy = game.FindEnemy(1);
        if (!enemy || enemy->hitFlashRemaining == 0.0F) {
            break;
        }
        game.Update(0.01F);
    }
    Expect(game.FindEnemy(1) && game.FindEnemy(1)->hitFlashRemaining == 0.0F,
           "the pulse fully fades while the enemy is still alive");

    const TowerPlacement north{{6, 6}, line, Facing::North};
    Expect(CoversCell(north, {6, 2}) && !CoversCell(north, {6, 1}) &&
           !CoversCell(north, {7, 5}) && !CoversCell(north, {6, 7}),
           "line footprint is forward-only, straight and exactly four tiles");
    const TowerPlacement west{{6, 6}, fan, Facing::West};
    Expect(CoversCell(west, {3, 5}) && !CoversCell(west, {5, 5}) &&
           !CoversCell(west, {2, 6}) && !CoversCell(west, {7, 6}),
           "fan footprint rotates, widens after the first row and excludes the rear");

    game.Reset();
    game.StartWave();
    for (int frame = 0; frame < 122; ++frame) {
        game.Update(0.01F);
    }
    game.PlaceTower({{2, 4}, fan, Facing::South});
    game.Update(static_cast<float>(Game::kLogicStepSeconds));
    Expect(game.Projectiles().size() == 1, "tower fires just before an enemy leaves its tile");
    for (int frame = 0; frame < 10; ++frame) {
        game.Update(0.01F);
    }
    Expect(game.Projectiles().empty() && game.Enemies().front().health == Game::kEnemyHealth,
           "a projectile loses lock when the target leaves the shared footprint");
    return failures == 0 ? 0 : 1;
}
