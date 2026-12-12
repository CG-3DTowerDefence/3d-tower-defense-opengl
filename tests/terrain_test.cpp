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
    // Sample the assigned cooldown on the firing tick, before subsequent ticks drain it.
    for (int tick = 0; tick < 21 && cadence.Projectiles().empty(); ++tick) {
        cadence.Update(static_cast<float>(Game::kLogicStepSeconds));
    }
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
    bool hitFlash = false;
    bool toppleFlash = false;
    int killsBeforeImpact = 0;
    for (int i = 0; i < 700; ++i) {
        game.Update(kStep);
        const auto* pillar = game.FindPillar(kPillarCell);
        if (!pillar) {
            break;
        }
        unstable |= pillar->health == 0 && !pillar->fallStep;
        hitFlash |= pillar->health < Game::kPillarHealth && pillar->hitFlashRemaining > 0.0F;
        if (pillar->fallStep) {
            fallingNorth = *pillar->fallStep == TileCoord{0, -1};
            toppleFlash |= pillar->hitFlashRemaining > 0.0F;
            killsBeforeImpact = game.Kills();
        }
    }
    Expect(unstable && fallingNorth && !game.FindPillar(kPillarCell),
           "zero HP arms the pillar and a separate hit tips it away from the tower");
    Expect(hitFlash && toppleFlash, "both damaging and toppling hits flash on the pillar");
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

void TestPadsOnRoad() {
    Game game(Game::kMaxCost);
    constexpr TileCoord road{1, 5};
    constexpr TileCoord boxSite{6, 2};
    game.ForceEnvironment(Mode::Tide);
    game.Update(2.5F);
    Expect(game.CheckBoxPlacement(kPillarCell) == Placement::Occupied &&
           game.CheckPadPlacement(kPillarCell) == Placement::Occupied &&
           game.CheckPlacement(kPillarCell, kLine) == Placement::Occupied,
           "pillar occupancy is shared by tower, box and pad placement");
    Expect(game.CheckPadPlacement(kEntryCell) == Placement::PadSiteRequired &&
           game.CheckPadPlacement(kGoalCell) == Placement::PadSiteRequired,
           "entry and goal are reserved");
    Expect(game.PlacePad(boxSite) == Placement::Allowed &&
           game.CheckBoxPlacement(boxSite) == Placement::Occupied,
           "a pad and a box cannot share a marked road tile");

    game.StartWave();
    for (int i = 0; i < 70; ++i) {
        game.Update(kStep);
    }
    const auto* enemy = game.FindEnemy(1);
    Expect(enemy && game.Grid().WorldToCell(enemy->position) == road, "first enemy occupies the road tile");
    Expect(game.PlacePad(road) == Placement::Allowed &&
           game.PlaceTower({road, kLine, Facing::South}) == Placement::Allowed &&
           game.Routes().Next(kEntryCell) == road && game.BlockedCount(road) == 0,
           "a pad accepts a tower above an occupied route without blocking it");
    for (int i = 0; i < 135; ++i) {
        game.Update(kStep);
    }
    enemy = game.FindEnemy(1);
    Expect(enemy && game.Grid().WorldToCell(enemy->position) == TileCoord{2, 5},
           "enemy walks through the tile underneath the pad");

    game.ForceEnvironment(Mode::Tide, TideDirection::Ebbing);
    game.Update(2.5F);
    const auto* tower = game.FindTower(road);
    Expect(!game.HasPad(road) && tower && !tower->onPad && tower->landedFromPad,
           "a tower lands safely on the normal road as the water recedes");
}

void TestResonanceSpreadAndWash() {
    constexpr auto source = kResonanceSeeds.front();
    constexpr TileCoord right{5, 5};
    constexpr TileCoord nextRing{2, 5};
    constexpr TileCoord raised{3, 6};
    constexpr TileCoord rockWall{6, 6};
    Game game(Game::kMaxCost);
    game.ForceEnvironment(Mode::Normal);
    Deployment panel;
    panel.Inspect(game, source);
    Expect(game.HasResonance(source) && panel.Stage() == DeploymentStage::InspectingFloor,
           "the original resonance source is inspectable");
    game.Update(12.0F);
    Expect(game.GetPhase() == Game::Phase::Build && game.HasResonance(source) &&
           !game.HasResonance(right) && !game.HasResonance({3, 5}) &&
           !game.HasResonance({4, 4}) && !game.HasResonance({4, 6}) &&
           game.ResonanceSpreadProgress(source) == 0.0F,
           "preparation preserves the seed without spreading or banking progress");
    game.StartWave();
    game.Update(2.49F);
    Expect(!game.HasResonance(right) && game.ResonanceSpreadProgress(source) > 0.95F,
           "spread waits a full interval");
    game.Update(0.02F);
    for (const auto cell : {right, TileCoord{3, 5}, TileCoord{4, 4}, TileCoord{4, 6}}) {
        Expect(game.HasResonance(cell), "each eligible orthogonal neighbor is infected");
    }
    Expect(!game.HasResonance(nextRing) && !game.HasResonance({3, 4}),
           "one spread tick does not jump two cells or spread diagonally");
    game.Update(2.5F);
    Expect(game.HasResonance(nextRing) && !game.HasResonance(raised) && !game.HasResonance(rockWall),
           "second generation advances along flat ground but avoids high ground and walls");

    game.ForceEnvironment(Mode::Tide);
    game.Update(0.20F);
    Expect(game.HasResonance(source), "rising water washes only after it covers the floor");
    game.Update(1.0F);
    panel.ValidateInspection(game);
    Expect(!game.HasResonance(source) && game.ResonanceAt(source).washRemaining > 0.0F &&
           panel.Stage() == DeploymentStage::Idle, "wash clears gameplay and selection before the visual fades");
    Expect(!game.HasResonance(right) && game.Grid().At(right).effect == TileEffect::Heal,
           "tide restores the underlying healing floor");
    game.ForceEnvironment(Mode::Tide, TideDirection::Ebbing);
    game.Update(12.0F);
    Expect(!game.HasResonance(source) && game.ResonanceAt(source).washRemaining == 0.0F,
           "ebb does not regenerate washed sources");

    Game fullSpread(Game::kMaxCost);
    fullSpread.ForceEnvironment(Mode::Normal);
    constexpr TileCoord boxSite{6, 2};
    Expect(fullSpread.PlaceBox(boxSite) == Placement::Allowed, "demo box site admits a route box");
    fullSpread.StartWave();
    fullSpread.Update(100.0F);
    int count = 0;
    for (int z = 0; z < fullSpread.Grid().CellsZ(); ++z) {
        for (int x = 0; x < fullSpread.Grid().CellsX(); ++x) {
            count += fullSpread.HasResonance({x, z}) ? 1 : 0;
        }
    }
    Expect(count > 36 && fullSpread.HasResonance({0, 7}) && fullSpread.HasResonance({15, 0}),
           "spread exceeds the former cap and reaches both distant map edges");
    Expect(!fullSpread.HasResonance(boxSite) && !fullSpread.HasResonance(kDisplacementPitCell) &&
           !fullSpread.HasResonance(kEntryCell),
           "unlimited spread still avoids boxes, pits and reserved cells");
    fullSpread.Reset();
    Expect(fullSpread.HasResonance(source) && !fullSpread.HasResonance(right),
           "reset restores only the configured seeds");
}

void TestResonanceStunAndSuppression() {
    constexpr auto source = kResonanceSeeds.front();
    constexpr TileCoord neighbor{3, 5};
    Game game(Game::kMaxCost);
    game.ForceEnvironment(Mode::Normal);
    Expect(game.PlaceTower({source, kLine, Facing::South}) == Placement::Allowed &&
           game.IsResonanceSuppressed(source) && game.ResonanceSpreadProgress(source) == 0.0F,
           "deployment immediately suppresses the resonance source");
    game.StartWave();
    const auto step = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            game.Update(kStep);
        }
    };
    step(280);
    const auto* tower = game.FindTower(source);
    Expect(tower && !tower->IsStunned() && tower->ResonanceMeter() > 0.85F &&
           game.BlockedCount(source) > 0 && !game.HasResonance(neighbor),
           "corruption rises while the tower blocks and the source stays contained");
    step(50);
    tower = game.FindTower(source);
    Expect(tower && tower->IsStunned() && !game.CanTowerAct(*tower) &&
           tower->ResonanceMeter() < 1.0F && game.BlockedCount(source) == 0 &&
           game.Projectiles().empty() && game.IsResonanceSuppressed(source),
           "stun stops attacks and blocking but retains suppression while the meter drains");
    step(176);
    tower = game.FindTower(source);
    Expect(tower && !tower->IsStunned() && game.CanTowerAct(*tower) &&
           tower->ResonanceMeter() < 0.03F, "recovery ends at zero and restarts the meter");
    step(110);
    tower = game.FindTower(source);
    Expect(tower && tower->ResonanceMeter() > 0.30F && game.BlockedCount(source) > 0,
           "recovered tower can block again while the next cycle builds up");
    Expect(game.RetreatTower(source) && !game.IsResonanceSuppressed(source) &&
           game.ResonanceSpreadProgress(source) == 0.0F, "retreat restarts the full spread interval");
    step(248);
    Expect(!game.HasResonance(neighbor), "retreat does not spread immediately");
    step(4);
    Expect(game.HasResonance(neighbor), "the source spreads after the full interval following retreat");

    Game washed;
    washed.ForceEnvironment(Mode::Normal);
    washed.PlaceTower({source, kLine, Facing::South});
    washed.Update(3.2F);
    tower = washed.FindTower(source);
    Expect(tower && tower->ResonanceMeter() == 0.0F, "preparation freezes tower corruption too");
    washed.StartWave();
    for (int i = 0; i < 330; ++i) {
        washed.Update(kStep);
    }
    Expect(washed.FindTower(source) && washed.FindTower(source)->IsStunned(),
           "tower corruption begins when the first wave starts");
    washed.ForceEnvironment(Mode::Tide);
    washed.Update(1.0F);
    tower = washed.FindTower(source);
    Expect(tower && !tower->IsStunned() && tower->ResonanceMeter() == 0.0F &&
           washed.IsTowerSubmerged(*tower) && washed.CanTowerAct(*tower),
           "flooding clears corruption and lets the submerged tower fire again");
}

void TestResonanceWhilePausedAndReset() {
    constexpr auto source = kResonanceSeeds.front();
    Game game;
    game.ForceEnvironment(Mode::Normal);
    Expect(game.PlaceTower({kHealTowerCell, kLine, Facing::North}) == Placement::Allowed,
           "the tower starts beside the resonance source");
    game.StartWave();
    game.Update(0.2F);
    const auto* enemy = game.FindEnemy(1);
    Expect(enemy != nullptr, "the wave spawns an enemy before pause");
    if (!enemy) {
        return;
    }
    const auto position = enemy->position;
    const int cost = game.Cost();
    const float environmentTime = game.GetEnvironment().AnimationTime();
    const float spreadProgress = game.ResonanceSpreadProgress(source);
    game.ToggleSpeed();
    game.TogglePause();
    game.Update(5.0F);
    const auto* tower = game.FindTower(kHealTowerCell);
    Expect(!game.HasResonance(kHealTowerCell) && game.ResonanceSpreadProgress(source) == spreadProgress &&
           tower && tower->ResonanceMeter() == 0.0F &&
           game.Enemies().size() == 1 && game.Enemies().front().position == position &&
           game.Cost() == cost && game.GetEnvironment().AnimationTime() == environmentTime,
           "global pause freezes spread, enemies, economy and environment, even at 2x");
    game.ToggleSpeed();
    game.TogglePause();
    game.Update(2.25F);
    Expect(!game.HasResonance(kHealTowerCell), "resuming still requires the remaining spread time");
    game.Update(0.1F);
    tower = game.FindTower(kHealTowerCell);
    Expect(game.HasResonance(kHealTowerCell) && tower &&
           tower->ResonanceMeter() > 0.0F && tower->ResonanceMeter() < 0.05F,
           "spread resumes from its frozen progress and starts the tower meter");
    const float meter = tower ? tower->ResonanceMeter() : 0.0F;
    game.TogglePause();
    game.Update(5.0F);
    Expect(tower && tower->ResonanceMeter() == meter, "global pause freezes an already active meter");
    game.Reset();
    Expect(!game.IsPaused() && game.GetPhase() == Game::Phase::Build &&
           game.Towers().empty() && game.Enemies().empty() && game.Cost() == Game::kInitialCost &&
           game.BaseHealth() == Game::kInitialBaseHealth && game.GetEnvironment().State() == Mode::Normal &&
           game.HasResonance(source) && !game.HasResonance(kHealTowerCell) &&
           game.ResonanceSpreadProgress(source) == 0.0F,
           "reset from pause restores the initial level and resonance timer");
}

} // namespace

int main() {
    TestFloors();
    TestDarkFloors();
    TestPillar(false);
    TestPillar(true);
    TestPadsAndPit();
    TestPadsOnRoad();
    TestResonanceSpreadAndWash();
    TestResonanceStunAndSuppression();
    TestResonanceWhilePausedAndReset();
    return failures == 0 ? 0 : 1;
}
