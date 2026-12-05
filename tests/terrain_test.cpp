#include "Deployment.h"
#include "LevelMap.h"
#include "Picking.h"

#include <algorithm>
#include <iostream>

namespace {

using Mode = EnvironmentState;
using Placement = Game::Placement;
constexpr auto kLine = TowerPreset::Line;
constexpr auto kFan = TowerPreset::Fan;
constexpr float kStep = 0.01F;
constexpr TileCoord kImpact{7, 2};
int failures = 0;

void Expect(bool value, const char* issue) {
    if (!value) {
        std::cerr << "FAIL: " << issue << '\n';
        ++failures;
    }
}

void TestFloors() {
    Game game(Game::kMaxCost);
    game.PlaceTower({kOriginiumTowerCell, kLine, Facing::South});
    game.PlaceTower({kHealTowerCell, kLine, Facing::West});
    const auto* originium = game.FindTower(kOriginiumTowerCell);
    const auto* heal = game.FindTower(kHealTowerCell);
    Expect(originium && heal, "both floor towers deploy");
    if (!originium || !heal) {
        return;
    }
    game.Update(3.0F);
    Expect(originium->health == 7 && game.TowerAttack(*originium) == 2,
           "originium trades one health per second for one attack");
    game.Update(30.0F);
    Expect(originium->health == 1 && heal->health == Game::kTowerHealth,
           "tower floor damage and healing respect health bounds");
    game.ForceEnvironment(Mode::OriginiumStorm);
    game.Update(1.0F);
    Expect(heal->health == 9, "healing floor can take storm damage");
    game.Update(20.0F);
    Expect(heal->health == 9, "a large update still interleaves equal-rate healing and storm damage");
    game.ForceEnvironment(Mode::Normal);
    game.Update(1.0F);
    Expect(heal->health == 10, "healing floor restores a wounded tower");

    Game cadence(Game::kMaxCost);
    cadence.PlaceTower({kHasteTowerCell, kLine, Facing::South});
    cadence.PlaceTower({{0, 6}, kFan, Facing::North});
    cadence.ForceEnvironment(Mode::Normal);
    cadence.StartWave();
    float hasteInterval = 0.0F;
    float normalInterval = 0.0F;
    for (int i = 0; i < 50; ++i) {
        cadence.Update(kStep);
        hasteInterval = std::max(hasteInterval, cadence.FindTower(kHasteTowerCell)->cooldown);
        normalInterval = std::max(normalInterval, cadence.FindTower({0, 6})->cooldown);
    }
    Expect(hasteInterval > 0.4F && normalInterval > 0.7F && hasteInterval < normalInterval,
           "haste tower has a shorter positive firing interval");

    Game march;
    march.ForceEnvironment(Mode::Normal);
    march.StartWave();
    bool hurt = false;
    bool faster = false;
    bool empowered = false;
    for (int i = 0; i < 1400 && march.BaseHealth() == Game::kInitialBaseHealth; ++i) {
        march.Update(kStep);
        if (march.Enemies().empty()) {
            continue;
        }
        const auto& front = march.Enemies().front();
        const auto position = front.position;
        hurt |= front.health == Game::kEnemyHealth - 1;
        empowered |= march.EnemyFloor(front) == TileEffect::Originium && march.EnemyAttack(front) == 2;
        if (march.EnemyFloor(front) == TileEffect::Haste) {
            const auto id = front.id;
            march.Update(kStep);
            if (!march.Enemies().empty() && march.Enemies().front().id == id) {
                faster |= glm::length(march.Enemies().front().position - position) > 0.026F;
            }
        }
    }
    Expect(hurt && faster && empowered && march.BaseHealth() == Game::kInitialBaseHealth - 2,
           "enemy loses HP on originium, accelerates on haste, and breaches with boosted damage");
}

void TestDarkFloors() {
    Game game(Game::kMaxCost);
    game.ForceEnvironment(Mode::Darkness);
    Expect(game.CheckPlacement(kOriginiumTowerCell, kLine) == Placement::Dark,
           "a floor mark does not light the tile for deployment");
    Expect(game.PlaceTower({kHasteTowerCell, kLine, Facing::East}) == Placement::Allowed &&
           game.PlaceTower({kOriginiumTowerCell, kLine, Facing::South}) == Placement::Allowed &&
           game.PlaceTower({kHealTowerCell, kLine, Facing::West}) == Placement::Allowed,
           "the first tower can light the other floor tiles in darkness");
    const auto* originium = game.FindTower(kOriginiumTowerCell);
    const auto* heal = game.FindTower(kHealTowerCell);
    if (originium && heal) {
        game.Update(0.75F);
        Expect(originium->health == 10, "originium does not damage a tower immediately");
        game.Update(0.25F);
        Expect(originium->health == 9 && game.TowerAttack(*originium) == 2,
               "the first tower tick deals exactly one damage in darkness");
        game.Update(1.0F);
        Expect(originium->health == 8, "a second elapsed second deals exactly one more damage");
        game.ForceEnvironment(Mode::OriginiumStorm);
        game.Update(1.0F);
        Expect(heal->health == 9, "storm wounds a tower on a healing floor");
        game.ForceEnvironment(Mode::Darkness);
        game.Update(1.0F);
        Expect(heal->health == 10, "healing works after switching to darkness");
    }

    Game cadence;
    cadence.ForceEnvironment(Mode::Darkness);
    cadence.PlaceTower({kHasteTowerCell, kLine, Facing::South});
    cadence.StartWave();
    cadence.Update(0.35F);
    const auto* haste = cadence.FindTower(kHasteTowerCell);
    Expect(haste && haste->cooldown > 0.4F && haste->cooldown < 0.5F,
           "haste shortens the firing interval in darkness");

    Game march;
    march.ForceEnvironment(Mode::Darkness);
    march.StartWave();
    bool enteredUnhurt = false;
    bool tookOneDamageInDarkness = false;
    bool hasteInDarkness = false;
    for (int i = 0; i < 1000 && march.BaseHealth() == Game::kInitialBaseHealth; ++i) {
        march.Update(kStep);
        if (march.Enemies().empty()) {
            continue;
        }
        const auto enemy = march.Enemies().front();
        if (march.EnemyFloor(enemy) == TileEffect::Originium && march.IsEmpowered(enemy)) {
            enteredUnhurt |= enemy.health == Game::kEnemyHealth;
            tookOneDamageInDarkness |= enemy.health == Game::kEnemyHealth - 1;
        }
        if (march.EnemyFloor(enemy) == TileEffect::Haste && march.IsEmpowered(enemy)) {
            march.Update(kStep);
            if (!march.Enemies().empty() && march.Enemies().front().id == enemy.id) {
                hasteInDarkness |= glm::length(march.Enemies().front().position - enemy.position) > 0.037F;
            }
        }
    }
    Expect(enteredUnhurt && tookOneDamageInDarkness,
           "a dark-boosted enemy crosses the originium floor after one delayed HP tick");
    Expect(hasteInDarkness, "haste floor multiplies dark enemy movement speed");
}

void TestPillar(bool obstructDetour) {
    Game game;
    if (obstructDetour) {
        Expect(game.PlaceBox({5, 1}) == Placement::Allowed, "box can close the unused alternate lane");
    }
    game.ForceEnvironment(Mode::Normal);
    Expect(game.PlaceTower({kPillarAttackCell, kLine, Facing::North}) == Placement::Allowed,
           "a south-side tower has the pillar in its facing range");
    game.StartWave();
    bool unstable = false;
    bool fallingNorth = false;
    int killsBeforeImpact = 0;
    for (int i = 0; i < 700; ++i) {
        game.Update(kStep);
        const auto* pillar = game.FindPillar(kPillarCell);
        if (!pillar) {
            break;
        }
        unstable |= pillar->health == 0 && !pillar->fallStep;
        if (pillar->fallStep) {
            fallingNorth = *pillar->fallStep == TileCoord{0, -1};
            killsBeforeImpact = game.Kills();
        }
    }
    Expect(unstable && fallingNorth && !game.FindPillar(kPillarCell),
           "zero HP arms the pillar and a separate hit tips it away from the tower");
    Expect(game.Kills() > killsBeforeImpact, "impact kills an enemy occupying a swept tile");
    if (obstructDetour) {
        Expect(!game.HasRock(kImpact) && game.Routes().ReachesGoal(kEntryCell),
               "debris cannot block the last route when the alternate lane is already closed");
    } else {
        Expect(game.HasRock(kImpact) && !game.Routes().ReachesGoal(kImpact) &&
               game.Routes().ReachesGoal(kEntryCell), "the fallen rock closes only the impact tile");
        const auto origin = game.Grid().CellCenter(kImpact) + glm::vec3{0.0F, 3.0F, 0.0F};
        Deployment deployment;
        deployment.Inspect(game, PickStructure({origin, {0.0F, -1.0F, 0.0F}}, game));
        Expect(deployment.Stage() == DeploymentStage::InspectingRock && deployment.Retreat(game) &&
               !game.HasRock(kImpact) && game.Routes().ReachesGoal(kImpact) &&
               game.AvailableBoxes() == Game::kMaxBoxes && !game.TerrainNotice(),
               "the rock is selectable and removal restores flow without using box quota");
    }
}

void TestPadsAndPit() {
    Game game(Game::kMaxCost);
    Expect(game.CheckPlacement(kPitCell, kLine) == Placement::Blocked &&
           game.CheckBoxPlacement(kPitCell) == Placement::BoxSiteRequired &&
           game.PlacePad(kPitCell) == Placement::WaterRequired, "dry pits reject ordinary placement");
    game.ForceEnvironment(Mode::Tide);
    game.Update(2.5F);
    const TileCoord bareGround{8, 7};
    Expect(game.PlacePad(kLandingCell) == Placement::Allowed &&
           game.PlacePad(kPitCell) == Placement::Allowed && game.PlacePad(bareGround) == Placement::Allowed,
           "high tide supports pads above low ground and a pit");
    Expect(game.PlaceTower({kLandingCell, kFan, Facing::North}) == Placement::Allowed &&
           game.PlaceTower({kPitCell, kLine, Facing::North}) == Placement::Allowed &&
           game.PlaceTower({bareGround, kLine, Facing::North}) == Placement::Allowed,
           "either tower type can deploy on a pad");
    const auto* afloat = game.FindTower(kLandingCell);
    Expect(afloat && afloat->onPad && game.CanTowerAct(*afloat) &&
           game.TowerBase(kLandingCell).y > game.GetEnvironment().WaterHeight(),
           "pad holds a working tower above floodwater");
    const int cost = game.Cost();
    game.ForceEnvironment(Mode::Tide, TideDirection::Ebbing);
    game.Update(0.1F);
    Expect(game.HasPad(kPitCell), "a pad survives while water is still above the pit rim");
    game.Update(2.5F);
    const auto* landed = game.FindTower(kLandingCell);
    Expect(game.Pads().empty() && landed && !landed->onPad && landed->landedFromPad &&
           landed->placement.preset == kFan && game.CanTowerAct(*landed),
           "a fan tower lands on ordinary build ground and stays operational");
    Expect(!game.FindTower(kPitCell) && !game.FindTower(bareGround) && game.Cost() == cost,
           "pit and bare ground drops remove towers without refunds");
    Expect(game.ResolvePitFall(kLandingCell, kPitCell) && !game.FindTower(kLandingCell),
           "future displacement can reuse the pit fatality rule");
    game.Reset();
    Expect(game.Pads().empty() && game.Rocks().empty() && game.FindPillar(kPillarCell) &&
           game.FindPillar(kPillarCell)->health == Game::kPillarHealth, "reset restores the stage fixtures");
}

} // namespace

int main() {
    TestFloors();
    TestDarkFloors();
    TestPillar(false);
    TestPillar(true);
    TestPadsAndPit();
    return failures == 0 ? 0 : 1;
}
