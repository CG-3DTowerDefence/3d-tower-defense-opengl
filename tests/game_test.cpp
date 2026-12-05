#include "Game.h"

#include <iostream>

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
    Expect(game.GetPhase() == Game::Phase::Wave && game.BaseHealth() < Game::kInitialBaseHealth,
           "the undefended test wave remains playable at 25 seconds even after breaches");
    for (int frame = 1500; frame < 3600 && game.GetPhase() == Game::Phase::Wave; ++frame) {
        game.Update(1.0F / 60.0F);
    }
}

} // namespace

int main() {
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

    Expect(game.Remaining() == 30 && game.BaseHealth() == 30, "the longer test wave starts with extra headroom");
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
    game.Update(0.01F);
    Expect(game.Projectiles().size() == 1, "tower fires just before an enemy leaves its tile");
    for (int frame = 0; frame < 10; ++frame) {
        game.Update(0.01F);
    }
    Expect(game.Projectiles().empty() && game.Enemies().front().health == Game::kEnemyHealth,
           "a projectile loses lock when the target leaves the shared footprint");
    return failures == 0 ? 0 : 1;
}
