#include "Deployment.h"
#include "LevelMap.h"
#include "LevelJson.h"
#include "Picking.h"

#include <iostream>
#include <stdexcept>
#include <utility>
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

void TestLevelJson() {
    const auto dir = std::filesystem::path(TD_TEST_LEVEL_DIR);
    for (const auto id : {LevelId::Classic, LevelId::FungiOldDam}) {
        const auto source = ReadLevelJson(LevelJsonPath(dir, id));
        Expect(source.has_value(), "checked-in level JSON is readable from an independent working directory");
        if (!source) continue;
        auto parsed = ParseLevelJson(*source, id);
        const auto serialized = SerializeLevelJson(parsed);
        parsed = ParseLevelJson(serialized, id);
        Expect(SerializeLevelJson(parsed) == serialized, "built-in level serialization is field-lossless");
        const auto& actual = parsed.config;
        const auto expected = GetLevelConfig(id);
        const auto map = CreateLevelMap(id);
        Expect(actual.id == expected.id && actual.name == expected.name &&
               actual.entryCell == expected.entryCell && actual.goalCell == expected.goalCell,
               "level identity, start and goal match the built-in data");
        Expect(actual.springCells == expected.springCells && actual.pillarCells == expected.pillarCells &&
               actual.resonanceSeeds == expected.resonanceSeeds, "springs, pillars and resonance seeds match");
        Expect(actual.portals.size() == expected.portals.size(), "portal count matches");
        for (std::size_t i = 0; i < actual.portals.size() && i < expected.portals.size(); ++i) {
            const auto& a = actual.portals[i];
            const auto& e = expected.portals[i];
            Expect(a.id == e.id && a.entryCell == e.entryCell && a.exitCell == e.exitCell &&
                   a.entryFacing == e.entryFacing && a.exitFacing == e.exitFacing &&
                   a.color == e.color, "portal fields match exactly");
        }
        Expect(actual.fungiProps.size() == expected.fungiProps.size(), "fungi count matches");
        for (std::size_t i = 0; i < actual.fungiProps.size() && i < expected.fungiProps.size(); ++i) {
            const auto& a = actual.fungiProps[i];
            const auto& e = expected.fungiProps[i];
            Expect(a.kind == e.kind && a.cell == e.cell && a.offsetXZ == e.offsetXZ &&
                   a.scale == e.scale && a.yawRad == e.yawRad && a.color == e.color &&
                   a.emitPointLight == e.emitPointLight, "fungi fields match exactly");
        }
        const auto& a = actual.defaultAtmosphere;
        const auto& e = expected.defaultAtmosphere;
        Expect(a.sunElevation == e.sunElevation && a.sunAzimuth == e.sunAzimuth &&
               a.environment == e.environment && a.springsEnabled == e.springsEnabled &&
               a.overrideFogDensity == e.overrideFogDensity && a.fogDensity == e.fogDensity,
               "default atmosphere matches");
        Game game;
        game.SetLevel(std::move(parsed));
        const RouteField builtinRoute(map, expected.goalCell, {}, std::nullopt, expected.portals);
        Expect(game.Grid().TileSize() == map.TileSize() && game.Grid().CellsX() == map.CellsX() &&
               game.Grid().CellsZ() == map.CellsZ(), "JSON map dimensions match");
        for (int z = 0; z < map.CellsZ(); ++z) {
            for (int x = 0; x < map.CellsX(); ++x) {
                const TileCoord cell{x, z};
                const auto tile = game.Grid().At(cell);
                const auto base = map.At(cell);
                Expect(tile.kind == base.kind && tile.height == base.height && tile.effect == base.effect &&
                       tile.boxAllowed == base.boxAllowed, "each JSON terrain cell matches its built-in tile");
                Expect(game.Routes().Next(cell) == builtinRoute.Next(cell), "JSON route decisions match");
            }
        }
    }
    LevelData custom{GetLevelConfig(LevelId::Classic), CreateLevelMap()};
    custom.config.id = LevelId::Custom;
    custom.config.customId = "custom_test";
    custom.config.name = "自制关卡 \"测试\"\n第二行";
    custom.config.springCells = {{{3, 0}, {-1, -1}}};
    custom.config.defaultAtmosphere.sunElevation = -5.0F;
    custom.config.defaultAtmosphere.environment = EnvironmentState::Darkness;
    custom.grid.SetTile({8, 6}, {TileKind::Pit, -0.90F});
    const auto encoded = SerializeLevelJson(custom);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded && decoded.config.name == custom.config.name &&
           decoded.config.springCells == custom.config.springCells &&
           decoded.config.defaultAtmosphere.sunElevation == -5.0F &&
           decoded.grid.At({8, 6}).height == -0.90F, "custom JSON preserves special characters, optional springs and edited heights");
    for (const auto* forbidden : {"CLASSIC.JSON", "fungi_dam", "../custom", "NUL.json"}) {
        try {
            CustomLevelKey(forbidden);
            Expect(false, "editor must reject unsafe and built-in filenames");
        } catch (const std::runtime_error&) {
        }
    }
    try {
        ParseLevelJson("{\"tiles\":[", LevelId::Classic);
        Expect(false, "a malformed edit must be rejected");
    } catch (const std::runtime_error&) {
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

void TestCrossHeightPortals() {
    Game dam(Game::kMaxCost, LevelId::FungiOldDam);
    Expect(dam.Portals().size() == 2U, "Fungi Old Dam defines 2 paired cross-height portals");
    const auto& portalA = dam.Portals()[0];
    const auto& portalB = dam.Portals()[1];

    // 1) Cross-height route reaches goal strictly via the portals (cannot climb cliffs without portals).
    Expect(dam.Routes().ReachesGoal(dam.EntryCell()), "Tier-3 entry reaches Tier-2 goal via paired portals");
    Expect(dam.Routes().Next(portalA.entryCell) == portalA.exitCell, "Portal A entry links directly to valley exit");
    Expect(dam.Routes().Next(portalB.entryCell) == portalB.exitCell, "Portal B entry links directly to east terrace exit");

    const RouteField noPortals(dam.Grid(), dam.GoalCell(), {}, std::nullopt, {});
    Expect(!noPortals.ReachesGoal(dam.EntryCell()), "without portals, enemies cannot jump or climb vertical cliffs");

    // 2) Portal cells strictly reject towers and boxes.
    for (const TileCoord cell : {portalA.entryCell, portalA.exitCell, portalB.entryCell, portalB.exitCell}) {
        Expect(dam.CheckPlacement(cell, TowerPreset::Line) == Placement::Blocked, "portal cells reject towers");
        Expect(dam.CheckBoxPlacement(cell) == Placement::BoxSiteRequired, "portal cells reject boxes");
    }

    // 3) Box rerouting & anti-blocking work across the multi-tier flow field.
    Expect(dam.PlaceBox({7, 1}) == Placement::Allowed, "blocking north valley branch keeps main/south routes open");
    Expect(dam.PlaceBox({6, 3}) == Placement::Allowed, "blocking middle valley branch still leaves south channel open");
    Expect(dam.CheckBoxPlacement({5, 6}) == Placement::RouteBlocked, "closing the last valley channel is rejected");
    Expect(dam.RetreatBox({7, 1}) && dam.RetreatBox({6, 3}), "retreating boxes restores valley branches");

    // 4) Live enemy walks Tier 3 -> teleports through Portal A -> Valley -> teleports through Portal B -> Tier 2 Goal!
    dam.ForceEnvironment(EnvironmentState::Normal);
    dam.StartWave();
    bool sawGen1Valley = false;
    bool sawGen2East = false;
    const int initHp = dam.BaseHealth();
    for (int frame = 0; frame < 3000; ++frame) {
        dam.Update(0.02F);
        for (const auto& e : dam.Enemies()) {
            if (e.id != 1) continue;
            if (e.teleportGeneration == 1 && std::abs(e.position.y - 0.0F) < 0.05F) {
                sawGen1Valley = true;
            }
            if (e.teleportGeneration == 2 && std::abs(e.position.y - 0.90F) < 0.05F) {
                sawGen2East = true;
            }
        }
        if (dam.BaseHealth() < initHp) {
            break;
        }
    }
    Expect(sawGen1Valley, "enemy teleports from Y=+1.60 dam down to Y=0.00 valley with teleportGeneration == 1");
    Expect(sawGen2East, "enemy teleports from Y=0.00 valley up to Y=+0.90 east terrace with teleportGeneration == 2");
    Expect(dam.BaseHealth() < initHp, "teleported enemy reaches the Tier-2 east terrace goal");
}

} // namespace

int main() {
    TestLevelJson();
    TestPlacement();
    TestLiveDetour();
    TestCrossHeightPortals();
    return failures == 0 ? 0 : 1;
}
