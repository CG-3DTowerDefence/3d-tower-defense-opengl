#include "Deployment.h"
#include "LevelMap.h"
#include "LevelJson.h"
#include "Picking.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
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
        Expect(a.preset == AtmospherePreset::Legacy && !a.tideLevel && actual.sceneProps.empty() &&
               actual.surfaceDecals.empty(), "legacy levels do not acquire authored atmosphere or decorations");
        Game game;
        game.SetLevel(std::move(parsed));
        const RouteField builtinRoute(map, expected.goalCell, {}, std::nullopt, expected.portals);
        Expect(game.Routes().DistanceToGoal(expected.entryCell) == (id == LevelId::Classic ? 21 : 22),
               "built-in shortest route keeps its pre-change step count");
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

void TestDefaultLevels() {
    const auto levels = DiscoverLevelFiles(TD_BUILTIN_LEVEL_DIR);
    const std::array<std::string_view, 5> filenames{
        "custom_stage.json", "custom_stage_2.json", "custom_stage_3.json",
        "custom_stage_4.json", "custom_stage_5.json"
    };
    Expect(levels.size() >= filenames.size(), "all five built-in levels are discoverable");
    if (levels.size() < filenames.size()) return;
    Expect(std::count_if(levels.begin(), levels.end(), [](const LevelFile& f) { return f.readOnly; }) == 5,
           "the library has exactly five read-only templates");
    Expect(NextBuiltinLevel(levels, "a_custom_level") == 0U, "F2 from a custom level enters level 1");
    for (std::size_t i = 0; i < filenames.size(); ++i) {
        const auto& file = levels[i];
        Expect(file.readOnly && file.id == LevelId::Builtin && file.builtinNumber == i + 1 &&
               file.path.filename().u8string() == filenames[i], "built-in order follows ASCII filenames");
        Expect(NextBuiltinLevel(levels, file.key) == (i + 1) % filenames.size(),
               "F2 cycles through built-in levels in order");
        const auto source = ReadLevelJson(file.path);
        Expect(source.has_value(), "built-in JSON is readable");
        if (!source) continue;
        auto level = ParseLevelJson(*source, file.id);
        const auto& cfg = level.config;
        const auto encoded = SerializeLevelJson(level);
        Expect(SerializeLevelJson(ParseLevelJson(encoded, file.id)) == encoded,
               "built-in JSON round-trips with map, environment and waves intact");
        Expect(cfg.EffectiveDisplayName() == file.displayName && cfg.waves.size() == 3 &&
               cfg.TotalEnemyCount() == file.enemyCount, "library metadata matches the authored level");
        const RouteField routes(level.grid, cfg.goals, {}, std::nullopt, cfg.portals);
        Expect(!cfg.groundSpawns.empty() && !cfg.goals.empty() &&
               std::all_of(cfg.groundSpawns.begin(), cfg.groundSpawns.end(),
                           [&](TileCoord spawn) { return routes.ReachesGoal(spawn); }),
               "all built-in ground spawns reach a goal");
        Game game;
        game.SetLevel(level);
        Expect(game.Cost() == cfg.initialCost && game.BaseHealth() == cfg.initialBaseHp &&
               game.TotalWaves() == static_cast<int>(cfg.waves.size()) &&
               game.Remaining() == cfg.TotalEnemyCount(), "game uses authored economy and wave schedule");
        const auto& atmosphere = cfg.defaultAtmosphere;
        game.StartWave();
        for (int tick = 0; tick < 1800; ++tick) game.Update(kStep);
        Expect(game.WaveStarted(0) && game.WaveSpawnedCount(0) == game.WaveTotalCount(0),
               "the opening wave spawns all of its authored enemies");
        Expect(game.GetEnvironment().State() == atmosphere.environment &&
               (!atmosphere.tideLevel || std::abs(game.GetEnvironment().WaterHeight() - *atmosphere.tideLevel) < 1e-5F),
               "the wave clock leaves JSON atmosphere and tide intact");
        for (int tick = 0; tick < 2400 && game.IsPlaying() && game.PendingSpawns() > 0; ++tick) {
            game.Update(0.03F);
        }
        for (int wave = 0; wave < game.TotalWaves(); ++wave) {
            Expect(game.WaveStarted(wave) && game.WaveSpawnedCount(wave) == game.WaveTotalCount(wave),
                   "every authored wave and its trigger completes spawning");
        }
        game.Reset();
        Expect(game.Cost() == cfg.initialCost && game.BaseHealth() == cfg.initialBaseHp &&
               game.GetEnvironment().State() == atmosphere.environment,
               "restart restores authored economy and environment");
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
    constexpr float logicStep = static_cast<float>(Game::kLogicStepSeconds);
    for (int frame = 0; frame < 900; ++frame) { // Two ticks per iteration, 30 seconds total.
        game.Update(logicStep);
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
        game.Update(logicStep);
        if (!game.Enemies().empty() && game.Enemies().front().id == 1) {
            continuous &= glm::length(game.Enemies().front().position - before) <= 2.0F * logicStep + 0.001F;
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

void TestMultiSpawnAirAndJsonRoundTrip() {
    LevelData custom{LevelConfig{}, MapGrid{16, 8, 1.0F}};
    auto& cfg = custom.config;
    auto& grid = custom.grid;
    cfg.id = LevelId::Custom;
    cfg.customId = "multi_air_test";
    cfg.name = "多口空袭验证";
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 16; ++x) {
            grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
    }
    // Two parallel horizontal lanes (z=2 and z=5) plus a vertical cross-road at x=6 and x=12,
    // a high-ground platform at z=1 (height 1.5), and a pit at {5, 1} directly on the air lane.
    for (int x = 0; x < 16; ++x) {
        grid.SetTile({x, 2}, {TileKind::Path, 0.0F, x == 8});
        grid.SetTile({x, 5}, {TileKind::Path, 0.0F, false});
    }
    for (int z = 2; z <= 5; ++z) {
        grid.SetTile({6, z}, {TileKind::Path, 0.0F, false});
        grid.SetTile({12, z}, {TileKind::Path, 0.0F, false});
    }
    grid.SetTile({2, 1}, {TileKind::Build, 1.50F});   // High-ground air spawn!
    grid.SetTile({5, 1}, {TileKind::Pit, MapGrid::kPitDepth}); // Pit under air lane!
    grid.SetTile({8, 0}, {TileKind::Build, 1.20F});   // High ground for Fan anti-air!
    grid.SetTile({0, 2}, {TileKind::Start, 0.0F});
    grid.SetTile({0, 5}, {TileKind::Start, 0.0F});
    grid.SetTile({15, 2}, {TileKind::Goal, 0.0F});
    grid.SetTile({15, 5}, {TileKind::Goal, 0.0F});

    cfg.entryCell = {0, 2};
    cfg.goalCell = {15, 2};
    cfg.groundSpawns = {{0, 2}, {0, 5}};
    cfg.airSpawns = {{2, 1}}; // 2 ground + 1 air = 3 spawns vs 2 goals (M != N)
    cfg.goals = {{15, 2}, {15, 5}};
    cfg.enemyTemplates = {
        EnemyTemplate{"紫色巨型Boss", EnemyVisualVariant::FurMonster, {0.78F, 0.22F, 1.0F},
                      1.65F, 18, 2.2F, 3, 3, true, false, 5},
        EnemyTemplate{"高空青龙", EnemyVisualVariant::RedMonster, {0.25F, 0.95F, 1.0F},
                      0.95F, 3, 2.5F, 1, 1, true, true, 2},
    };
    cfg.spawnEvents = {
        SpawnEvent{0.0F, 1, 1.0F, SpawnSourceType::Ground, 0, {0, 0}, 0,
                   SpawnPathMode::Waypoints, 1, {{{6, 2}, 1.0F}}},
        SpawnEvent{0.1F, 1, 1.0F, SpawnSourceType::Air, 0, {0, 0}, 1,
                   SpawnPathMode::Waypoints, 0, {{{8, 1}, 1.6F}}},
    };

    // 1) Lossless JSON round-trip
    const auto encoded = SerializeLevelJson(custom);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded, "multi-spawn/air/template/event JSON round-trip is lossless");
    Expect(decoded.config.groundSpawns.size() == 2U && decoded.config.airSpawns.size() == 1U &&
           decoded.config.goals.size() == 2U, "JSON preserves M!=N spawns, air spawns, and goals");
    Expect(decoded.config.enemyTemplates.size() == 2U && decoded.config.enemyTemplates[0].maxHp == 18 &&
           decoded.config.enemyTemplates[1].isFlying, "JSON preserves custom enemy templates");
    Expect(decoded.config.spawnEvents.size() == 2U && decoded.config.spawnEvents[0].waypoints.size() == 1U &&
           decoded.config.spawnEvents[0].waypoints[0].waitSeconds == 1.0F, "JSON preserves spawn timeline & waypoints");

    // 2) Live simulation: ground boss pauses at waypoint and reaches target goal #1 with goalDamage=5;
    //    flying enemy ignores ground Line tower, pit, and displacement, and reaches goal #0 with goalDamage=2!
    Game game(Game::kMaxCost);
    game.SetLevel(decoded);
    game.ForceEnvironment(EnvironmentState::Normal);
    Expect(game.TotalWaves() == 1 && game.Remaining() == 2, "custom timeline exposes 1 wave and 2 scheduled enemies");
    // Place a ground Line tower facing north on {6, 1} / {4, 2} to verify it ignores the flying enemy!
    Expect(game.PlaceTower({{5, 2}, TowerPreset::Line, Facing::North}) == Placement::Allowed,
           "ground Line tower placed facing north toward air lane");
    game.StartWave();
    bool sawBossWait = false;
    bool sawFlyingHigh = false;
    bool flyingDisplacementRejected = false;
    const int initBase = game.BaseHealth();
    for (int step = 0; step < 1200; ++step) {
        game.Update(0.02F);
        for (const auto& e : game.Enemies()) {
            if (!e.isFlying && e.waypointWaitRemaining > 0.5F) {
                sawBossWait = true;
            }
            if (e.isFlying) {
                if (e.position.y > 1.8F) sawFlyingHigh = true;
                if (game.TryDisplaceEnemy(e.id, {1, 0}) == Game::Displacement::Unavailable) {
                    flyingDisplacementRejected = true;
                }
                Expect(!e.blockedBy.has_value(), "flying enemy is never blocked by ground towers");
            }
        }
        if (game.GetPhase() == Game::Phase::Victory) break;
    }
    Expect(sawBossWait, "ground Boss paused at waypoint {6,2} for waitSeconds");
    Expect(sawFlyingHigh && flyingDisplacementRejected, "flying enemy cruises overhead and ignores displacement");
    Expect(game.GetPhase() == Game::Phase::Victory && game.BaseHealth() == initBase - 7,
           "Boss (5 dmg) + Flying (2 dmg) both breached their respective goals untouched by non-anti-air Line tower");

    // 3) Anti-air verification: Fan tower on high ground {8, 0} shoots down the flying enemy!
    game.Reset();
    game.ForceEnvironment(EnvironmentState::Normal);
    Expect(game.PlaceTower({{8, 0}, TowerPreset::Fan, Facing::South}) == Placement::Allowed,
           "high-ground Fan tower placed covering flying waypoint {8,1}");
    game.StartWave();
    for (int step = 0; step < 1200 && game.GetPhase() != Game::Phase::Victory; ++step) {
        game.Update(0.02F);
    }
    Expect(game.Kills() >= 1 && game.BaseHealth() == initBase - 5,
           "anti-air Fan tower kills the 3-HP flying enemy so only the Boss breaches");
}

void TestAirdropSpawnAndJsonRoundTrip() {
    LevelData custom{LevelConfig{}, MapGrid{16, 8, 1.0F}};
    auto& cfg = custom.config;
    auto& grid = custom.grid;
    cfg.id = LevelId::Custom;
    cfg.customId = "airdrop_test";
    cfg.name = "空降兵验证";
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 16; ++x) {
            grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
    }
    for (int x = 0; x < 16; ++x) {
        grid.SetTile({x, 4}, {TileKind::Path, 0.0F, false, x == 6 ? TileEffect::Originium : TileEffect::None});
    }
    grid.SetTile({0, 4}, {TileKind::Start, 0.0F});
    grid.SetTile({15, 4}, {TileKind::Goal, 0.0F});
    cfg.entryCell = {0, 4};
    cfg.goalCell = {15, 4};
    cfg.groundSpawns = {{0, 4}};
    cfg.goals = {{15, 4}};
    cfg.enemyTemplates = {
        EnemyTemplate{"空降突击兵", EnemyVisualVariant::RedMonster, {1.0F, 0.45F, 0.20F},
                      1.15F, 12, 2.2F, 2, 1, false, false, 3},
    };
    SpawnEvent dropEv;
    dropEv.spawnTime = 0.0F;
    dropEv.count = 1;
    dropEv.interval = 1.0F;
    dropEv.spawnType = SpawnSourceType::Airdrop;
    dropEv.dropCell = {6, 4}; // Originium floor tile!
    dropEv.templateIndex = 0;
    dropEv.pathMode = SpawnPathMode::Waypoints;
    dropEv.targetGoalIndex = 0;
    dropEv.waypoints = {{{10, 4}, 2.5F}};
    cfg.spawnEvents = {dropEv};

    // 1) Lossless JSON round-trip for Airdrop + dropCell
    const auto encoded = SerializeLevelJson(custom);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded, "airdrop LevelJson round-trip is lossless");
    Expect(decoded.config.spawnEvents.size() == 1U &&
           decoded.config.spawnEvents[0].spawnType == SpawnSourceType::Airdrop &&
           decoded.config.spawnEvents[0].dropCell == TileCoord{6, 4} &&
           decoded.config.spawnEvents[0].waypoints[0].waitSeconds == 2.5F,
           "airdrop spawnType, dropCell, and waypoint waitSeconds are preserved");

    // 2) Live Airdrop physics: starts at groundY + 5.5, ignores blocking & Originium floor during 0.55s dive,
    //    then lands onto ground, pauses 2.5s at waypoint {10,4}, and breaches goal for 3 damage!
    Game game(Game::kMaxCost);
    game.SetLevel(decoded);
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    game.Update(0.02F);
    Expect(game.Enemies().size() == 1U, "airdrop enemy spawns immediately at t=0");
    if (!game.Enemies().empty()) {
        const auto& e = game.Enemies().front();
        Expect(e.IsAirdropping() && e.position.y > 5.0F, "airdrop enemy starts at ~groundY + 5.5m");
        Expect(game.EnemyFloor(e) == TileEffect::None, "airdropping enemy ignores ground Originium floor");
        Expect(game.TryDisplaceEnemy(e.id, {1, 0}) == Game::Displacement::Unavailable,
               "airdropping enemy cannot be displaced mid-air");
    }
    // Advance 0.40s (still mid-air, > Originium first tick 0.30s -> must still have full 12 HP!)
    for (int i = 0; i < 20; ++i) game.Update(0.02F);
    Expect(!game.Enemies().empty() && game.Enemies().front().IsAirdropping() &&
           game.Enemies().front().health == 12 && game.Enemies().front().position.y > 0.5F,
           "mid-air airdrop enemy stays airborne and takes zero Originium damage before landing");

    // Advance 0.25s more -> lands on {6, 4} at Y = 0.0 and starts marching toward waypoint {10, 4}
    for (int i = 0; i < 13; ++i) game.Update(0.02F);
    Expect(!game.Enemies().empty() && !game.Enemies().front().IsAirdropping() &&
           std::abs(game.Enemies().front().position.y) < 0.05F,
           "airdrop enemy lands cleanly onto dropCell ground height after 0.55s");

    bool sawWaypointWait = false;
    const int initBase = game.BaseHealth();
    for (int step = 0; step < 1200; ++step) {
        game.Update(0.02F);
        if (!game.Enemies().empty() && game.Enemies().front().waypointWaitRemaining > 1.8F) {
            sawWaypointWait = true;
        }
        if (game.GetPhase() == Game::Phase::Victory) break;
    }
    Expect(sawWaypointWait, "landed airdrop enemy pauses for 2.5s at waypoint {10,4}");
    Expect(game.GetPhase() == Game::Phase::Victory && game.BaseHealth() == initBase - 3,
           "landed airdrop enemy completes route and deducts goalDamage=3");
}

void TestCustomMapDimensions() {
    // 1) 8x6 Mini-map: centered world coordinates, picking, routing, and JSON round-trip.
    {
        LevelData mini{LevelConfig{}, MapGrid{8, 6, 1.0F}};
        auto& cfg = mini.config;
        auto& grid = mini.grid;
        cfg.id = LevelId::Custom;
        cfg.customId = "mini_8x6";
        cfg.name = "迷你8x6地图";
        for (int z = 0; z < 6; ++z) {
            for (int x = 0; x < 8; ++x) {
                grid.SetTile({x, z}, {TileKind::Build, 0.0F});
            }
        }
        for (int x = 0; x < 8; ++x) {
            grid.SetTile({x, 3}, {TileKind::Path, 0.0F, x == 4});
        }
        grid.SetTile({0, 3}, {TileKind::Start, 0.0F});
        grid.SetTile({7, 3}, {TileKind::Goal, 0.0F});
        cfg.entryCell = {0, 3};
        cfg.goalCell = {7, 3};
        cfg.groundSpawns = {{0, 3}};
        cfg.goals = {{7, 3}};

        Expect(std::abs(grid.Min().x + 4.0F) < 1e-4F && std::abs(grid.Min().z + 3.0F) < 1e-4F,
               "8x6 mini map centers around (0, 0) with min=(-4, -3)");
        const auto encoded = SerializeLevelJson(mini);
        const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
        Expect(SerializeLevelJson(decoded) == encoded &&
               decoded.grid.CellsX() == 8 && decoded.grid.CellsZ() == 6,
               "8x6 mini map JSON round-trip preserves dimensions losslessly");

        Game game(Game::kMaxCost);
        game.SetLevel(decoded);
        Expect(game.Routes().DistanceToGoal({0, 3}) == 7, "8x6 mini map route distance is exact");
        const glm::vec3 cellCenter = game.Grid().CellCenter({7, 3});
        const Ray ray{cellCenter + glm::vec3{0.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}};
        Expect(PickTile(ray, game.Grid()) == TileCoord{7, 3}, "3D picking hits exact edge tile on 8x6 map");
    }

    // 2) 24x16 Large map: cross-height portal, picking at far corners, routing, resonance, and JSON round-trip.
    {
        LevelData large{LevelConfig{}, MapGrid{24, 16, 1.0F}};
        auto& cfg = large.config;
        auto& grid = large.grid;
        cfg.id = LevelId::Custom;
        cfg.customId = "large_24x16";
        cfg.name = "巨型24x16沙盘";
        for (int z = 0; z < 16; ++z) {
            for (int x = 0; x < 24; ++x) {
                grid.SetTile({x, z}, {TileKind::Build, x < 10 ? 1.40F : 0.0F});
            }
        }
        for (int x = 0; x <= 9; ++x) grid.SetTile({x, 4}, {TileKind::Path, 1.40F});
        for (int x = 10; x < 24; ++x) grid.SetTile({x, 12}, {TileKind::Path, 0.0F});
        grid.SetTile({0, 4}, {TileKind::Start, 1.40F});
        grid.SetTile({23, 12}, {TileKind::Goal, 0.0F});
        cfg.entryCell = {0, 4};
        cfg.goalCell = {23, 12};
        cfg.groundSpawns = {{0, 4}};
        cfg.goals = {{23, 12}};
        cfg.portals = {PortalPair{0, {9, 4}, {10, 12}, Facing::East, Facing::East, {0.15F, 0.90F, 1.0F}}};
        cfg.resonanceSeeds = {{14, 12}};
        cfg.springCells = {{{2, 2}, {2, 14}}};

        Expect(std::abs(grid.Min().x + 12.0F) < 1e-4F && std::abs(grid.Min().z + 8.0F) < 1e-4F,
               "24x16 large map centers around (0, 0) with min=(-12, -8)");
        const auto encoded = SerializeLevelJson(large);
        const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
        Expect(SerializeLevelJson(decoded) == encoded &&
               decoded.grid.CellsX() == 24 && decoded.grid.CellsZ() == 16 &&
               decoded.config.portals.size() == 1U,
               "24x16 large map with cross-height portal JSON round-trip is lossless");

        Game game(Game::kMaxCost);
        game.SetLevel(decoded);
        Expect(game.Routes().ReachesGoal({0, 4}) && game.Routes().DistanceToGoal({0, 4}) == 23,
               "24x16 large map routes across high-ground portal (9 + 1 + 13 = 23 steps)");
        const glm::vec3 farCorner = game.Grid().CellCenter({23, 15});
        const Ray ray{farCorner + glm::vec3{0.0F, 4.0F, 0.0F}, {0.0F, -1.0F, 0.0F}};
        Expect(PickTile(ray, game.Grid()) == TileCoord{23, 15}, "3D picking hits far corner {23,15} on 24x16 map");
        Expect(game.HasResonance({14, 12}), "ResonanceField dynamically allocates and tracks cells on 24x16 map");
    }

    // 3) Out-of-range dimensions must be rejected by LevelJson.
    try {
        LevelData bad{LevelConfig{}, MapGrid{4, 4, 1.0F}};
        bad.config.id = LevelId::Custom;
        bad.config.customId = "too_small";
        bad.grid.SetTile({0, 0}, {TileKind::Start, 0.0F});
        bad.grid.SetTile({3, 3}, {TileKind::Goal, 0.0F});
        bad.config.groundSpawns = {{0, 0}};
        bad.config.goals = {{3, 3}};
        ParseLevelJson(SerializeLevelJson(bad), LevelId::Custom);
        Expect(false, "LevelJson must reject dimensions smaller than 6x6");
    } catch (const std::runtime_error&) {
    }
}

void TestLevelMetadataAndCustomLibrary() {
    // 1) Round-trip metadata (displayName, initialCost, initialBaseHp) + persistent yawDegrees on pillars & fungi.
    LevelData custom{LevelConfig{}, MapGrid{10, 8, 1.0F}};
    auto& cfg = custom.config;
    auto& grid = custom.grid;
    cfg.id = LevelId::Custom;
    cfg.customId = "meta_test";
    cfg.name = "meta_test";
    cfg.displayName = "高坝突袭·测试";
    cfg.initialCost = 24;
    cfg.initialBaseHp = 18;
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 10; ++x) grid.SetTile({x, z}, {TileKind::Build, 0.0F});
    }
    for (int x = 0; x < 10; ++x) grid.SetTile({x, 4}, {TileKind::Path, 0.0F});
    grid.SetTile({0, 4}, {TileKind::Start, 0.0F});
    grid.SetTile({9, 4}, {TileKind::Goal, 0.0F});
    cfg.entryCell = {0, 4};
    cfg.goalCell = {9, 4};
    cfg.groundSpawns = {{0, 4}};
    cfg.goals = {{9, 4}};
    cfg.AddPillar({4, 3}, 90.0F);
    cfg.AddPillar({6, 3}, 270.0F);
    FungiPropSpec shroom;
    shroom.kind = FungiKind::StainedGlass;
    shroom.cell = {5, 2};
    shroom.scale = 1.35F;
    shroom.SetYawDegrees(135.0F);
    cfg.fungiProps.push_back(shroom);
    cfg.enemyTemplates = DefaultEnemyTemplates();
    cfg.spawnEvents.push_back(SpawnEvent{0.5F, 7, 1.0F, SpawnSourceType::Ground, 0, {0, 0}, 0,
                                         SpawnPathMode::FlowField, -1, {}});

    const auto encoded = SerializeLevelJson(custom);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(decoded.config.displayName == "高坝突袭·测试" &&
           decoded.config.EffectiveDisplayName() == "高坝突袭·测试" &&
           decoded.config.initialCost == 24 && decoded.config.initialBaseHp == 18,
           "JSON preserves displayName, initialCost, and initialBaseHp");
    Expect(decoded.config.pillarCells.size() == 2U &&
           std::abs(decoded.config.PillarYawAt(0) - 90.0F) < 1e-3F &&
           std::abs(decoded.config.PillarYawAt(1) - 270.0F) < 1e-3F,
           "JSON preserves persistent pillar yawDegrees");
    Expect(decoded.config.fungiProps.size() == 1U &&
           std::abs(decoded.config.fungiProps[0].YawDegrees() - 135.0F) < 1e-2F,
           "JSON preserves persistent mushroom yawDegrees");

    Game game;
    game.SetLevel(decoded);
    Expect(game.Cost() == 24 && game.BaseHealth() == 18 && game.MaxBaseHealth() == 18,
           "Game applies custom level initialCost and initialBaseHp on SetLevel/Reset");
    Expect(game.Pillars().size() == 2U && std::abs(game.Pillars()[0].yawDegrees - 90.0F) < 1e-3F,
           "Game::Pillar carries persistent yawDegrees from level config");

    // 2) Custom directory discovery, save, delete, and autosave draft round-trip (including disconnected draft).
    const auto tmpRoot = std::filesystem::temp_directory_path() / "td_custom_lib_test";
    std::error_code ec;
    std::filesystem::remove_all(tmpRoot, ec);
    const auto savedKey = SaveCustomLevel(tmpRoot, custom, "gaoba_raid");
    Expect(savedKey == "gaoba_raid" &&
           std::filesystem::is_regular_file(CustomLevelsDirectory(tmpRoot) / "gaoba_raid.json"),
           "SaveCustomLevel writes into assets/levels/custom/<key>.json");
    const auto discovered = DiscoverLevelFiles(tmpRoot);
    Expect(discovered.size() == 1U && !discovered[0].readOnly && discovered[0].key == "gaoba_raid" &&
           discovered[0].displayName == "高坝突袭·测试" &&
           discovered[0].cols == 10 && discovered[0].rows == 8 && discovered[0].enemyCount == 7,
           "DiscoverLevelFiles reads custom metadata without inventing absent built-in templates");

    // Autosave supports even disconnected mid-edit drafts!
    LevelData disconnected = custom;
    disconnected.grid.SetTile({5, 4}, {TileKind::Build, 0.75F});
    SaveAutosaveDraft(tmpRoot, disconnected);
    Expect(HasAutosaveDraft(tmpRoot), "Autosave writes .autosave.json in custom directory");
    const auto recovered = LoadAutosaveDraft(tmpRoot);
    Expect(recovered.has_value() && recovered->config.displayName == "高坝突袭·测试",
           "LoadAutosaveDraft restores half-finished disconnected drafts");
    ClearAutosaveDraft(tmpRoot);
    Expect(!HasAutosaveDraft(tmpRoot), "ClearAutosaveDraft removes .autosave.json");
    const auto savedFile = CustomLevelsDirectory(tmpRoot) / "gaoba_raid.json";
    Expect(DeleteCustomLevel(tmpRoot, savedFile) &&
           !std::filesystem::exists(savedFile),
           "DeleteCustomLevel removes custom JSON safely");
    std::filesystem::remove_all(tmpRoot, ec);
}

void TestEmptySpawnsVoidAndTwoStageDelete() {
    // 1) Deleting the last ground spawn & last goal leaves EffectiveGroundSpawns/EffectiveGoals truly empty (no ghost fallback)
    //    and JSON Serialize -> Parse -> Serialize is idempotent preserving [].
    LevelData draft{LevelConfig{}, MapGrid{8, 6, 1.0F}};
    draft.config.id = LevelId::Custom;
    draft.config.customId = "void_and_empty";
    draft.config.name = "虚空与空出入口测试";
    draft.config.displayName = "虚空与空出入口测试";
    for (int z = 0; z < 6; ++z) {
        for (int x = 0; x < 8; ++x) draft.grid.SetTile({x, z}, {TileKind::Build, 0.0F});
    }
    for (int x = 0; x < 8; ++x) draft.grid.SetTile({x, 3}, {TileKind::Path, 0.0F});
    draft.grid.SetTile({0, 3}, {TileKind::Start, 0.0F});
    draft.grid.SetTile({7, 3}, {TileKind::Goal, 0.0F});
    draft.config.AddPillar({3, 2}, 90.0F);
    FungiPropSpec shroom;
    shroom.kind = FungiKind::Jelly;
    shroom.cell = {4, 2};
    draft.config.fungiProps.push_back(shroom);
    SyncLevelSpawnsAndGoals(draft);
    Expect(draft.config.EffectiveGroundSpawns().size() == 1U && draft.config.EffectiveGoals().size() == 1U,
           "initial draft has 1 ground spawn and 1 goal");

    // Delete last spawn and last goal via Stage 1 of SmartDeleteCells
    const auto delDoors = SmartDeleteCells(draft, {{0, 3}, {7, 3}});
    Expect(delDoors.clearedObjects && !delDoors.deletedTerrain,
           "first X on start/goal clears markers without deleting underlying terrain");
    Expect(draft.config.EffectiveGroundSpawns().empty() && draft.config.EffectiveGoals().empty() &&
           draft.config.entryCell == kInvalidCell && draft.config.goalCell == kInvalidCell &&
           !draft.config.HasPlayableSpawn(),
           "deleting last spawn/goal empties arrays and invalidates legacy coords with zero ghost fallback");

    // Game & RouteField must handle empty spawns & goals safely without crashing.
    {
        Game emptyGame;
        emptyGame.SetLevel(draft);
        Expect(emptyGame.GroundSpawns().empty() && emptyGame.Goals().empty() &&
               !emptyGame.Routes().ReachesGoal({0, 3}),
               "Game and RouteField safely handle empty spawns and goals");
        emptyGame.StartWave();
        emptyGame.Update(0.1F);
        Expect(emptyGame.Enemies().empty(), "empty spawns safely spawn zero enemies");
    }

    // Built-in pillars also author a dark obstacle tile underneath the prop.
    LevelData classic{GetLevelConfig(LevelId::Classic), CreateLevelMap()};
    const auto original = classic;
    const auto deleted = SmartDeleteCells(classic, {kPillarCell});
    Expect(deleted.clearedObjects && !deleted.deletedTerrain && classic.config.pillarCells.empty() &&
           classic.grid.At(kPillarCell).kind == TileKind::Ground &&
           classic.grid.At(kPillarCell).height == original.grid.At(kPillarCell).height,
           "deleting the classic pillar removes its obstacle material at the same elevation");
    const TileCoord independentRock{2, 1};
    Expect(!RemoveEditorPillar(classic, independentRock) &&
           classic.grid.At(independentRock).kind == TileKind::Obstacle,
           "an obstacle without a pillar keeps its terrain material");
    classic = original;
    Expect(classic.config.pillarCells.size() == 1U && classic.grid.At(kPillarCell).kind == TileKind::Obstacle,
           "undo snapshot restores both pillar and its original footprint");

    LevelData dam{GetLevelConfig(LevelId::FungiOldDam), CreateLevelMap(LevelId::FungiOldDam)};
    const auto keptPillar = dam.config.pillarCells[1];
    const auto removedPillar = dam.config.pillarCells[0];
    const auto removedSpring = dam.config.springCells[0];
    const auto removedPortal = dam.config.portals[0].entryCell;
    const auto removedFungi = dam.config.fungiProps[0].cell;
    SmartDeleteCells(dam, {removedPillar, removedSpring, removedPortal, removedFungi});
    Expect(dam.config.pillarCells == std::vector<TileCoord>{keptPillar} &&
           dam.config.springCells[1] == kInvalidCell && dam.config.portals.size() == 1U &&
           dam.grid.At(removedPillar).kind == TileKind::Ground &&
           std::none_of(dam.config.fungiProps.begin(), dam.config.fungiProps.end(),
                        [&](const auto& prop) { return prop.cell == removedFungi; }),
           "deleting several kinds of props removes all selected sources and keeps unrelated instances");

    // 2) Two-stage smart delete on cells with pillar/mushroom:
    //    Stage 1 clears pillar & mushroom while preserving solid terrain;
    //    Stage 2 converts clean solid terrain cells to TileKind::Void;
    //    Undo snapshot restores exact state.
    const LevelData undoBeforeStage1 = draft;
    const auto stage1 = SmartDeleteCells(draft, {{3, 2}, {4, 2}});
    Expect(stage1.clearedObjects && !stage1.deletedTerrain &&
           draft.config.pillarCells.empty() && draft.config.fungiProps.empty() &&
           draft.grid.At({3, 2}).kind == TileKind::Build && draft.grid.At({4, 2}).kind == TileKind::Build,
           "two-stage delete stage 1 removes objects and preserves solid terrain");

    const LevelData undoBeforeStage2 = draft;
    const auto stage2 = SmartDeleteCells(draft, {{3, 2}, {4, 2}});
    Expect(!stage2.clearedObjects && stage2.deletedTerrain &&
           draft.grid.At({3, 2}).kind == TileKind::Void && draft.grid.At({4, 2}).kind == TileKind::Void,
           "two-stage delete stage 2 carves clean terrain cells into TileKind::Void");

    // 3) JSON Serialize -> Parse -> Serialize round-trip preserves empty arrays [] AND "void" tiles losslessly.
    const auto encoded = SerializeLevelJson(draft);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded &&
           decoded.config.EffectiveGroundSpawns().empty() &&
           decoded.config.EffectiveGoals().empty() &&
           decoded.grid.At({3, 2}).kind == TileKind::Void &&
           decoded.grid.At({4, 2}).kind == TileKind::Void,
           "JSON round-trip is idempotent for empty groundSpawns/goals [] and TileKind::Void");

    // 4) Void tile gameplay & picking: impassable, undeployable, gameplay pick skips Void, editor pick hits Void!
    Game voidGame(Game::kMaxCost);
    voidGame.SetLevel(decoded);
    Expect(voidGame.CheckPlacement({3, 2}, TowerPreset::Line) == Placement::Blocked &&
           voidGame.CheckPlacement({3, 2}, TowerPreset::Fan) == Placement::Blocked &&
           !voidGame.Routes().ReachesGoal({3, 2}),
           "Void tile rejects tower deployment and is impassable to ground units");
    const glm::vec3 voidCenter = voidGame.Grid().CellCenter({3, 2});
    const Ray downRay{voidCenter + glm::vec3{0.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}};
    Expect(!PickTile(downRay, voidGame.Grid(), false).has_value() &&
           PickTile(downRay, voidGame.Grid(), true) == TileCoord{3, 2},
           "gameplay picking ignores Void while editor picking resolves Void cell on y=0 plane");

    // Undo verification restores exact stage 2 -> stage 1 -> original objects.
    draft = undoBeforeStage2;
    Expect(draft.grid.At({3, 2}).kind == TileKind::Build, "undo stage 2 restores solid terrain from Void");
    draft = undoBeforeStage1;
    Expect(draft.config.pillarCells.size() == 1U && draft.config.fungiProps.size() == 1U,
           "undo stage 1 restores removed pillar and mushroom");
}

void TestEightPortalPairsAndColors() {
    // 8 paired portals chained across 5 different elevations on a 16x8 sandbox.
    // Every segment is height-isolated (|dh| > 0.35) so only portal edges can stitch
    // the route together: this exercises the full 8-pair / 16-door budget.
    LevelData multi{LevelConfig{}, MapGrid{16, 8, 1.0F}};
    auto& cfg = multi.config;
    auto& grid = multi.grid;
    cfg.id = LevelId::Custom;
    cfg.customId = "multi_portal";
    cfg.name = "multi_portal";
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 16; ++x) grid.SetTile({x, z}, {TileKind::Build, 0.0F});
    }
    const auto path = [&](TileCoord cell, float height) { grid.SetTile(cell, {TileKind::Path, height}); };
    for (const auto cell : {TileCoord{0, 0}, {1, 0}, {2, 0}}) path(cell, 2.00F);   // Segment 0 / P0 entry
    for (const auto cell : {TileCoord{14, 0}, {13, 0}, {12, 0}, {11, 0}}) path(cell, 0.00F);
    for (const auto cell : {TileCoord{2, 2}, {3, 2}, {4, 2}, {5, 2}}) path(cell, 1.00F);
    for (const auto cell : {TileCoord{14, 2}, {13, 2}, {12, 2}, {11, 2}}) path(cell, 0.50F);
    for (const auto cell : {TileCoord{2, 4}, {3, 4}, {4, 4}, {5, 4}}) path(cell, 1.50F);
    for (const auto cell : {TileCoord{14, 4}, {13, 4}, {12, 4}, {11, 4}}) path(cell, 2.00F);
    for (const auto cell : {TileCoord{2, 6}, {3, 6}, {4, 6}, {5, 6}}) path(cell, 0.00F);
    for (const auto cell : {TileCoord{14, 6}, {13, 6}, {12, 6}, {11, 6}}) path(cell, 1.00F);
    for (const auto cell : {TileCoord{7, 7}, {8, 7}, {9, 7}}) path(cell, 0.50F);
    grid.SetTile({0, 0}, {TileKind::Start, 2.00F});
    grid.SetTile({9, 7}, {TileKind::Goal, 0.50F});
    cfg.entryCell = {0, 0};
    cfg.goalCell = {9, 7};
    cfg.groundSpawns = {{0, 0}};
    cfg.goals = {{9, 7}};
    cfg.portals = {
        {0, {2, 0}, {14, 0}, Facing::South, Facing::West, DefaultPortalColor(0)},
        {1, {11, 0}, {2, 2}, Facing::West, Facing::East, DefaultPortalColor(1)},
        {2, {5, 2}, {14, 2}, Facing::East, Facing::West, DefaultPortalColor(2)},
        {3, {11, 2}, {2, 4}, Facing::West, Facing::East, DefaultPortalColor(3)},
        {4, {5, 4}, {14, 4}, Facing::East, Facing::West, DefaultPortalColor(4)},
        {5, {11, 4}, {2, 6}, Facing::West, Facing::East, DefaultPortalColor(5)},
        {6, {5, 6}, {14, 6}, Facing::East, Facing::West, DefaultPortalColor(6)},
        {7, {11, 6}, {7, 7}, Facing::West, Facing::South, DefaultPortalColor(7)},
    };
    // Two pairs intentionally use hand-picked colors instead of the palette.
    cfg.portals[0].color = {0.1234F, 0.5678F, 0.9012F};
    cfg.portals[5].color = {0.9876F, 0.1111F, 0.7777F};
    cfg.enemyTemplates = DefaultEnemyTemplates();
    cfg.spawnEvents = {SpawnEvent{0.0F, 1, 1.0F, SpawnSourceType::Ground, 0, {0, 0}, 0}};

    const RouteField route(grid, cfg.goalCell, {}, std::nullopt, cfg.portals);
    Expect(route.ReachesGoal(cfg.entryCell), "8-pair portal chain reaches the goal");
    Expect(route.DistanceToGoal(cfg.entryCell) == 33, "8-pair chain distance counts every portal hop");
    for (const auto& pair : cfg.portals) {
        Expect(route.Next(pair.entryCell) == pair.exitCell, "every portal entry links directly to its paired exit");
    }
    const RouteField withoutPortals(grid, cfg.goalCell, {}, std::nullopt, {});
    Expect(!withoutPortals.ReachesGoal(cfg.entryCell),
           "without portal edges the 5-elevation chain stays disconnected");

    // 1) Lossless JSON round-trip for 8 pairs, including the two custom colors.
    const auto encoded = SerializeLevelJson(multi);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded, "8-pair colored portal JSON round-trip is lossless");
    Expect(decoded.config.portals.size() == 8U, "JSON preserves all eight portal pairs");
    for (std::size_t i = 0; i < decoded.config.portals.size() && i < cfg.portals.size(); ++i) {
        const auto& a = decoded.config.portals[i];
        const auto& e = cfg.portals[i];
        Expect(a.id == e.id && a.color == e.color && a.entryCell == e.entryCell && a.exitCell == e.exitCell &&
               a.entryFacing == e.entryFacing && a.exitFacing == e.exitFacing,
               "each pair keeps its id, endpoints, facings and custom color");
    }

    // 2) Backward compatibility: JSON without "color" fields falls back to the palette by pair id.
    std::string legacy = encoded;
    for (std::size_t pos = 0; (pos = legacy.find(", \"color\": [", pos)) != std::string::npos;) {
        const auto close = legacy.find(']', pos);
        if (close == std::string::npos) break;
        legacy.erase(pos, close + 1 - pos);
    }
    const auto legacyDecoded = ParseLevelJson(legacy, LevelId::Custom);
    Expect(legacyDecoded.config.portals.size() == 8U, "legacy JSON without portal colors still parses");
    for (const auto& pair : legacyDecoded.config.portals) {
        Expect(pair.color == DefaultPortalColor(pair.id), "missing colors fall back to the per-index palette");
    }

    // 3) Pair ids are limited to 0..7 (A..H); duplicates keep one pair per letter.
    const struct {
        const char* replacement;
        const char* message;
    } kMutations[]{
        {"\"id\": 8", "portal ids beyond 7 (pair H) are rejected"},
        {"\"id\": 6", "a duplicated pair id is rejected"},
    };
    for (const auto& mutation : kMutations) {
        std::string mutated = encoded;
        const std::string needle = "\"id\": 7";
        const auto pos = mutated.find(needle);
        Expect(pos != std::string::npos, "serialized level contains pair id 7");
        if (pos == std::string::npos) continue;
        mutated.replace(pos, needle.size(), mutation.replacement);
        bool rejected = false;
        try {
            ParseLevelJson(mutated, LevelId::Custom);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        Expect(rejected, mutation.message);
    }

    // 4) Live enemy chains A -> B -> ... -> H in a single walk.
    Game game(Game::kMaxCost);
    game.SetLevel(decoded);
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    int maxGeneration = 0;
    const int initHp = game.BaseHealth();
    for (int step = 0; step < 4000 && game.BaseHealth() == initHp; ++step) {
        game.Update(0.02F);
        for (const auto& e : game.Enemies()) {
            maxGeneration = std::max(maxGeneration, static_cast<int>(e.teleportGeneration));
        }
    }
    Expect(maxGeneration == 8, "a single enemy chains through all 8 paired portals (A -> B -> ... -> H)");
    Expect(game.BaseHealth() < initHp, "the fully chained enemy finally reaches the goal");
}

void TestFenceTerrain() {
    // 1) Unified capability口径: fence is ground-deployable, never walkable/airdrop-able.
    Expect(!IsGroundWalkable(TileKind::Fence) && IsGroundDeployable(TileKind::Fence) &&
           !IsHighGroundDeployable(TileKind::Fence) && !CanAirdrop(TileKind::Fence),
           "fence is ground-deployable but enemy-unreachable and never an airdrop landing");
    Expect(IsGroundWalkable(TileKind::Path) && !IsGroundWalkable(TileKind::Build) &&
           IsGroundDeployable(TileKind::Path) && CanAirdrop(TileKind::Path),
           "path keeps its walkable/deployable/airdrop capabilities");

    // 2) 12x8 sandbox: a straight road with a fence wall plus a 3-cell detour.
    const auto buildRoad = []() {
        MapGrid grid{12, 8, 1.0F};
        for (int z = 0; z < 8; ++z) {
            for (int x = 0; x < 12; ++x) grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
        for (int x = 0; x < 12; ++x) grid.SetTile({x, 3}, {TileKind::Path, 0.0F});
        for (const auto cell : {TileCoord{4, 2}, {5, 2}, {6, 2}}) grid.SetTile(cell, {TileKind::Path, 0.0F});
        grid.SetTile({0, 3}, {TileKind::Start, 0.0F});
        grid.SetTile({11, 3}, {TileKind::Goal, 0.0F});
        return grid;
    };
    const MapGrid open = buildRoad();
    const RouteField straight(open, {11, 3}, {}, std::nullopt, {});
    Expect(straight.ReachesGoal({0, 3}) && straight.DistanceToGoal({0, 3}) == 11,
           "sanity: the fence-free road is a straight 11-step route");

    MapGrid walled = open;
    walled.SetTile({5, 3}, {TileKind::Fence, 0.0F});
    walled.SetTile({0, 4}, {TileKind::Fence, 0.0F}); // displacement wall south of the spawn
    const RouteField around(walled, {11, 3}, {}, std::nullopt, {});
    Expect(around.ReachesGoal({0, 3}) && around.DistanceToGoal({0, 3}) == 13,
           "ground flow field automatically detours around fence (13 steps)");
    Expect(around.Next({4, 3}) == TileCoord{4, 2}, "route turns into the detour at the fence boundary");
    Expect(!around.Next({5, 3}).has_value(), "a fence cell has no outgoing route step");

    MapGrid sealed = open;
    sealed.SetTile({5, 3}, {TileKind::Fence, 0.0F});
    for (const auto cell : {TileCoord{4, 2}, {5, 2}, {6, 2}}) sealed.SetTile(cell, {TileKind::Build, 0.0F});
    const RouteField sealedRoute(sealed, {11, 3}, {}, std::nullopt, {});
    Expect(!sealedRoute.ReachesGoal({0, 3}), "a fence sealing the only road makes the level disconnected");

    // 3) JSON round-trip keeps fence terrain verbatim.
    LevelData level{LevelConfig{}, walled};
    auto& cfg = level.config;
    cfg.id = LevelId::Custom;
    cfg.customId = "fence_test";
    cfg.name = "fence_test";
    cfg.entryCell = {0, 3};
    cfg.goalCell = {11, 3};
    cfg.groundSpawns = {{0, 3}};
    cfg.goals = {{11, 3}};
    cfg.enemyTemplates = DefaultEnemyTemplates();
    cfg.spawnEvents = {SpawnEvent{0.0F, 1, 1.0F, SpawnSourceType::Ground, 0, {0, 3}, 0}};
    const auto encoded = SerializeLevelJson(level);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded && decoded.grid.At({5, 3}).kind == TileKind::Fence &&
           decoded.grid.At({0, 4}).kind == TileKind::Fence,
           "fence terrain survives a lossless JSON round-trip");

    // 4) Deployment rules: ground operators yes, high-ground Fan no.
    Game game(Game::kMaxCost);
    game.SetLevel(decoded);
    Expect(game.CheckPlacement({5, 3}, TowerPreset::Line) == Placement::Allowed &&
           game.CheckPlacement({5, 3}, TowerPreset::Push) == Placement::Allowed &&
           game.CheckPlacement({5, 3}, TowerPreset::Slow) == Placement::Allowed,
           "fence allows ground operators (Line/Pusher/Frost)");
    Expect(game.CheckPlacement({5, 3}, TowerPreset::Fan) == Placement::WrongHeight,
           "fence rejects the high-ground Fan operator");
    Expect(game.PlaceTower({{5, 3}, TowerPreset::Line, Facing::North}) == Placement::Allowed,
           "a ground operator can actually deploy inside the fence");

    // 5) A fence-mounted operator still fires at enemies walking past the railing.
    game.ForceEnvironment(EnvironmentState::Normal);
    game.StartWave();
    bool damaged = false;
    for (int i = 0; i < 3000 && !damaged; ++i) {
        game.Update(0.02F);
        for (const auto& enemy : game.Enemies()) {
            if (enemy.health < enemy.customMaxHp) {
                damaged = true;
            }
        }
    }
    Expect(damaged, "a ground operator deployed on fence damages enemies walking past");

    // 6) Displacement: pushing a ground enemy into fence is blocked at the boundary.
    Game shove(Game::kMaxCost);
    shove.SetLevel(decoded);
    shove.ForceEnvironment(EnvironmentState::Normal);
    shove.StartWave();
    for (int i = 0; i < 100 && shove.Enemies().empty(); ++i) {
        shove.Update(0.01F);
    }
    Expect(!shove.Enemies().empty(), "the wave spawned an enemy for the displacement check");
    if (!shove.Enemies().empty()) {
        const std::uint32_t id = shove.Enemies().front().id;
        const glm::vec3 before = shove.Enemies().front().position;
        const auto blocked = shove.TryDisplaceEnemy(id, TileCoord{0, 1});
        const auto* enemy = shove.FindEnemy(id);
        Expect(blocked == Game::Displacement::Blocked && enemy != nullptr && !enemy->forced &&
               glm::distance(enemy->position, before) < 1e-4F,
               "pushing into fence stops the enemy outside the boundary");
        const auto moved = shove.TryDisplaceEnemy(id, TileCoord{1, 0});
        Expect(moved == Game::Displacement::Moved && shove.FindEnemy(id)->forced.has_value() &&
               shove.FindEnemy(id)->forced->destination == TileCoord{1, 3},
               "the same enemy can still be pushed along the open road");
    }

    // 7) Airdrop landing validation: fence is rejected at parse time, path is accepted.
    LevelData air = level;
    air.config.spawnEvents[0].spawnType = SpawnSourceType::Airdrop;
    air.config.spawnEvents[0].dropCell = {5, 3};
    bool rejected = false;
    try {
        ParseLevelJson(SerializeLevelJson(air), LevelId::Custom);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    Expect(rejected, "airdrop landing on fence is rejected at parse time");
    air.config.spawnEvents[0].dropCell = {1, 3};
    const auto airOk = ParseLevelJson(SerializeLevelJson(air), LevelId::Custom);
    Expect(airOk.config.spawnEvents.size() == 1U && airOk.config.spawnEvents[0].dropCell == TileCoord{1, 3},
           "airdrop landing on a road tile remains valid");

    // 8) A live ground enemy paths around the fence and never enters it.
    Game walker(Game::kMaxCost);
    walker.SetLevel(decoded);
    walker.ForceEnvironment(EnvironmentState::Normal);
    walker.StartWave();
    bool enteredFence = false;
    const int hp = walker.BaseHealth();
    for (int i = 0; i < 2000 && walker.BaseHealth() == hp; ++i) {
        walker.Update(0.02F);
        for (const auto& enemy : walker.Enemies()) {
            const auto cell = walker.Grid().WorldToCell(enemy.position);
            if (cell == TileCoord{5, 3} || cell == TileCoord{0, 4}) enteredFence = true;
        }
    }
    Expect(!enteredFence, "ground enemies never step onto a fence cell");
    Expect(walker.BaseHealth() < hp, "the detouring enemy still reaches the goal");
}

void TestNoDeployTerrain() {
    LevelData level{LevelConfig{}, MapGrid{10, 6, 1.0F}};
    auto& grid = level.grid;
    auto& cfg = level.config;
    cfg.id = LevelId::Custom;
    cfg.customId = "no_deploy_test";
    cfg.name = "No Deploy Test";
    cfg.initialCost = Game::kMaxCost;
    cfg.enemyTemplates = DefaultEnemyTemplates();
    constexpr TileCoord spawn{0, 3}, road{1, 3}, wall{4, 3}, raisedWall{4, 4}, goal{9, 3};
    for (int x = 0; x < grid.CellsX(); ++x) grid.SetTile({x, 3}, {TileKind::Path, 0.0F});
    for (int x = 3; x <= 5; ++x) grid.SetTile({x, 2}, {TileKind::NoDeployGround, 0.0F});
    grid.SetTile(spawn, {TileKind::NoDeployGround, 0.0F});
    grid.SetTile(road, {TileKind::NoDeployGround, 0.0F});
    grid.SetTile(wall, {TileKind::NoDeployHighGround, 0.0F});
    grid.SetTile(raisedWall, {TileKind::NoDeployHighGround, kDefaultHighGroundHeight});
    grid.SetTile({0, 4}, {TileKind::NoDeployHighGround, 0.0F});
    grid.SetTile(goal, {TileKind::NoDeployGround, 0.0F});
    cfg.groundSpawns = {spawn};
    cfg.goals = {goal};
    cfg.airSpawns = {raisedWall};
    cfg.spawnEvents = {SpawnEvent{0.0F, 1, 1.0F, SpawnSourceType::Ground, 0, {0, 0}, 0,
                                  SpawnPathMode::Waypoints, 0, {{road, 0.2F}}}};
    SyncLevelSpawnsAndGoals(level);

    const auto encoded = SerializeLevelJson(level);
    const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
    Expect(SerializeLevelJson(decoded) == encoded && decoded.grid.At(road).kind == TileKind::NoDeployGround &&
           decoded.grid.At(raisedWall).kind == TileKind::NoDeployHighGround &&
           decoded.grid.At(raisedWall).height == kDefaultHighGroundHeight &&
           decoded.config.groundSpawns == cfg.groundSpawns && decoded.config.goals == cfg.goals &&
           decoded.config.airSpawns == cfg.airSpawns, "no-deploy terrain, heights and markers round-trip");

    Game game(Game::kMaxCost);
    game.SetLevel(decoded);
    game.ForceEnvironment(EnvironmentState::Normal);
    for (auto preset : {TowerPreset::Line, TowerPreset::Fan, TowerPreset::Push, TowerPreset::Pull, TowerPreset::Slow}) {
        for (const auto cell : {road, wall, raisedWall}) {
            Expect(game.CheckPlacement(cell, preset) == Placement::Blocked &&
                   game.PlaceTower({cell, preset, Facing::North}) == Placement::Blocked,
                   "every operator is blocked on both no-deploy surfaces regardless of height");
        }
    }
    Expect(game.Routes().DistanceToGoal(spawn) == 11 && game.Routes().Next({3, 3}) == TileCoord{3, 2} &&
           !game.Routes().ReachesGoal(wall), "flow field uses no-deploy ground and detours around the high tile");
    game.StartWave();
    game.Update(static_cast<float>(Game::kLogicStepSeconds));
    Expect(!game.Enemies().empty(), "no-deploy ground spawn produces a ground enemy");
    if (!game.Enemies().empty()) {
        const auto id = game.Enemies().front().id;
        Expect(game.TryDisplaceEnemy(id, {0, 1}) == Game::Displacement::Blocked,
               "same-height no-deploy high ground blocks displacement");
        Expect(game.TryDisplaceEnemy(id, {1, 0}) == Game::Displacement::Moved &&
               game.FindEnemy(id)->forced && game.FindEnemy(id)->forced->destination == road,
               "displacement can enter no-deploy ground");
    }
    const int startingHp = game.BaseHealth();
    bool crossedDetour = false;
    for (int i = 0; i < 1200 && game.BaseHealth() == startingHp; ++i) {
        game.Update(0.02F);
        for (const auto& enemy : game.Enemies()) {
            crossedDetour |= game.Grid().WorldToCell(enemy.position) == TileCoord{4, 2};
            Expect(game.Grid().WorldToCell(enemy.position) != wall, "walking enemy stays off no-deploy high ground");
        }
    }
    Expect(crossedDetour && game.BaseHealth() == startingHp - 1, "enemy crosses the detour and reaches the base");

    auto air = decoded;
    auto& event = air.config.spawnEvents.front();
    event.spawnType = SpawnSourceType::Airdrop;
    event.dropCell = road;
    game.SetLevel(ParseLevelJson(SerializeLevelJson(air), LevelId::Custom));
    game.StartWave();
    game.Update(static_cast<float>(Game::kLogicStepSeconds));
    Expect(!game.Enemies().empty() && game.Enemies().front().IsAirdropping(), "no-deploy ground accepts live airdrop");
    bool landed = false;
    for (int i = 0; i < 80; ++i) {
        game.Update(0.01F);
        landed |= !game.Enemies().empty() && !game.Enemies().front().IsAirdropping() &&
                  game.Grid().WorldToCell(game.Enemies().front().position) == road;
    }
    Expect(landed, "airdrop lands on no-deploy ground");
    event.dropCell = raisedWall;
    bool rejected = false;
    try {
        ParseLevelJson(SerializeLevelJson(air), LevelId::Custom);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    Expect(rejected, "no-deploy high ground rejects air drops in JSON");

    auto withPortal = decoded;
    withPortal.config.portals.push_back({0, road, {4, 2}, Facing::East, Facing::West});
    const auto portalLevel = ParseLevelJson(SerializeLevelJson(withPortal), LevelId::Custom);
    Expect(portalLevel.config.portals.size() == 1U, "both portal endpoints can stand on no-deploy ground");

    auto edited = decoded;
    const auto first = SmartDeleteCells(edited, {spawn, goal});
    Expect(first.clearedObjects && !first.deletedTerrain && edited.config.groundSpawns.empty() &&
           edited.config.goals.empty() && edited.grid.At(spawn).kind == TileKind::NoDeployGround,
           "first X removes explicit markers and preserves no-deploy ground");
    Expect(SmartDeleteCells(edited, {spawn, goal}).deletedTerrain &&
           edited.grid.At(spawn).kind == TileKind::Void, "second X removes the terrain");
}

LevelData MakeWaveTestLevel(const char* id) {
    LevelData level{LevelConfig{}, MapGrid{16, 8, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;
    cfg.id = LevelId::Custom;
    cfg.customId = id;
    cfg.name = "波次触发验证";
    cfg.displayName = cfg.name;
    cfg.initialBaseHp = 999;
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 16; ++x) {
            grid.SetTile({x, z}, {TileKind::Build, 0.0F});
        }
    }
    for (int x = 0; x < 16; ++x) {
        grid.SetTile({x, 3}, {TileKind::Path, 0.0F});
    }
    grid.SetTile({0, 3}, {TileKind::Start, 0.0F});
    grid.SetTile({15, 3}, {TileKind::Goal, 0.0F});
    cfg.entryCell = {0, 3};
    cfg.goalCell = {15, 3};
    cfg.groundSpawns = {{0, 3}};
    cfg.goals = {{15, 3}};
    cfg.enemyTemplates = {
        EnemyTemplate{"测试木桩", EnemyVisualVariant::RedMonster, {1.0F, 1.0F, 1.0F},
                      1.0F, 10000, 0.25F, 1, 1, true, false, 1},
    };
    return level;
}

WaveSpawnGroup MakeWaveGroup(int count, float offset, float interval, bool keyTarget = false) {
    WaveSpawnGroup group;
    group.count = count;
    group.offsetSeconds = offset;
    group.intervalSeconds = interval;
    group.enemyTemplateId = 0;
    group.spawnType = SpawnSourceType::Ground;
    group.isKeyTarget = keyTarget;
    return group;
}

Wave MakeWave(WaveTriggerType type, float delay, std::vector<WaveSpawnGroup> groups,
              float maxWait = 0.0F, int threshold = 0) {
    Wave wave;
    wave.name = "测试波次";
    wave.trigger.type = type;
    wave.trigger.delaySeconds = delay;
    wave.trigger.maxWaitSeconds = maxWait;
    wave.trigger.remainingThreshold = threshold;
    wave.groups = std::move(groups);
    return wave;
}

void StepGame(Game& game, float seconds) {
    constexpr float kDt = 0.02F;
    const int steps = static_cast<int>(std::lround(seconds / kDt));
    for (int i = 0; i < steps; ++i) {
        game.Update(kDt);
    }
}

std::vector<std::uint32_t> LivingEnemyIds(const Game& game) {
    std::vector<std::uint32_t> ids;
    for (const auto& enemy : game.Enemies()) {
        if (enemy.health > 0) ids.push_back(enemy.id);
    }
    return ids;
}

void TestStructuredWaveTriggers() {
    // 1) AfterTime: wave 2 starts exactly one second after wave 1 starts.
    {
        auto level = MakeWaveTestLevel("wave_after_time");
        level.config.waves = {
            MakeWave(WaveTriggerType::AfterTime, 0.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
            MakeWave(WaveTriggerType::AfterTime, 1.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
        };
        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepGame(game, 0.2F);
        Expect(game.StructuredWaveCount() == 2 && game.WaveStarted(0) && !game.WaveStarted(1) &&
               game.WaveNumber() == 1, "AfterTime: wave 1 starts immediately, wave 2 waits");
        StepGame(game, 0.6F);
        Expect(!game.WaveStarted(1), "AfterTime: wave 2 still waits before its 1.0s delay");
        StepGame(game, 0.4F);
        Expect(game.WaveStarted(1) && game.WaveNumber() == 2,
               "AfterTime: wave 2 starts after the 1.0s delay");
        Expect(game.WaveSpawnedCount(0) == 1 && game.WaveTotalCount(0) == 1,
               "AfterTime: wave 1 spawn counters stay consistent");
    }

    // 2) PreviousWaveCleared: wave 2 waits for the last enemy of wave 1, then delay.
    {
        auto level = MakeWaveTestLevel("wave_prev_cleared");
        level.config.waves = {
            MakeWave(WaveTriggerType::AfterTime, 0.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
            MakeWave(WaveTriggerType::PreviousWaveCleared, 0.5F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
        };
        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepGame(game, 0.3F);
        const auto ids = LivingEnemyIds(game);
        Expect(ids.size() == 1 && !game.WaveStarted(1),
               "PreviousWaveCleared: wave 2 waits while wave 1 is alive");
        game.ApplyDamage(ids.front(), 99999);
        StepGame(game, 0.2F);
        Expect(!game.WaveStarted(1), "PreviousWaveCleared: clearing starts the 0.5s grace timer");
        StepGame(game, 0.4F);
        Expect(game.WaveStarted(1), "PreviousWaveCleared: wave 2 starts after the grace delay");
        Expect(game.WaveLiveCount(0) == 0, "PreviousWaveCleared: wave 1 has no living enemies left");
    }

    // 3) RemainingAtMost: wave 2 waits until live enemies <= threshold, then delay.
    {
        auto level = MakeWaveTestLevel("wave_remaining");
        level.config.waves = {
            MakeWave(WaveTriggerType::AfterTime, 0.0F, {MakeWaveGroup(3, 0.0F, 0.1F)}),
            MakeWave(WaveTriggerType::RemainingAtMost, 0.5F, {MakeWaveGroup(1, 0.0F, 1.0F)}, 0.0F, 1),
        };
        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepGame(game, 0.4F);
        auto ids = LivingEnemyIds(game);
        Expect(ids.size() == 3 && !game.WaveStarted(1),
               "RemainingAtMost: three live enemies keep wave 2 waiting");
        game.ApplyDamage(ids[0], 99999);
        game.ApplyDamage(ids[1], 99999);
        StepGame(game, 0.2F);
        Expect(!game.WaveStarted(1), "RemainingAtMost: threshold reached, grace timer running");
        StepGame(game, 0.4F);
        Expect(game.WaveStarted(1), "RemainingAtMost: wave 2 starts after the grace delay");
    }

    // 4) TargetDefeated: the key target of wave 1 gates wave 2.
    {
        auto level = MakeWaveTestLevel("wave_key_target");
        level.config.waves = {
            MakeWave(WaveTriggerType::AfterTime, 0.0F,
                     {MakeWaveGroup(1, 0.0F, 1.0F, true), MakeWaveGroup(1, 0.1F, 1.0F, false)}),
            MakeWave(WaveTriggerType::TargetDefeated, 0.2F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
        };
        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepGame(game, 0.3F);
        std::uint32_t keyId = 0;
        std::uint32_t normalId = 0;
        for (const auto& enemy : game.Enemies()) {
            if (enemy.isKeyTarget) keyId = enemy.id;
            else normalId = enemy.id;
        }
        Expect(keyId != 0 && normalId != 0 && !game.WaveStarted(1),
               "TargetDefeated: both wave 1 enemies are alive and wave 2 waits");
        game.ApplyDamage(normalId, 99999);
        StepGame(game, 0.3F);
        Expect(!game.WaveStarted(1), "TargetDefeated: killing a normal enemy does not advance");
        Expect(game.WaveKeyAlive(0) == 1, "TargetDefeated: key target still tracked alive");
        game.ApplyDamage(keyId, 99999);
        StepGame(game, 0.4F);
        Expect(game.WaveKeyAlive(0) == 0 && game.WaveStarted(1),
               "TargetDefeated: wave 2 starts after the key target dies");
    }

    // 5) maxWaitSeconds: a never-cleared wave forces the next wave after the cap.
    {
        auto level = MakeWaveTestLevel("wave_max_wait");
        level.config.waves = {
            MakeWave(WaveTriggerType::AfterTime, 0.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
            MakeWave(WaveTriggerType::PreviousWaveCleared, 10.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}, 1.0F),
        };
        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepGame(game, 0.8F);
        Expect(!game.WaveStarted(1), "maxWaitSeconds: wave 2 waits before the cap");
        StepGame(game, 0.4F);
        Expect(game.WaveStarted(1) && game.WaveLiveCount(0) == 1,
               "maxWaitSeconds: wave 2 is forced while wave 1 is still alive");
    }

    // 6) Without maxWaitSeconds the same setup must not force-advance.
    {
        auto level = MakeWaveTestLevel("wave_no_max_wait");
        level.config.waves = {
            MakeWave(WaveTriggerType::AfterTime, 0.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}),
            MakeWave(WaveTriggerType::PreviousWaveCleared, 10.0F, {MakeWaveGroup(1, 0.0F, 1.0F)}, 0.0F),
        };
        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepGame(game, 1.2F);
        Expect(!game.WaveStarted(1), "maxWaitSeconds = 0 disables the forced timeout");
    }
}

void TestStructuredWaveJsonAndLegacyCompatibility() {
    // A) Authored waves + display metadata round-trip losslessly.
    {
        auto level = MakeWaveTestLevel("wave_json");
        auto& cfg = level.config;
        cfg.enemyTemplates.front().iconKind = EnemyIconKind::Elite;
        cfg.enemyTemplates.front().tier = EnemyTier::Boss;
        cfg.enemyTemplates.front().tags = {"远程", "高护甲"};
        Wave first = MakeWave(WaveTriggerType::AfterTime, 0.5F, {MakeWaveGroup(2, 0.2F, 0.3F, true)}, 3.0F);
        first.groups.front().waypoints = {{{10, 3}, 1.5F}};
        Wave second = MakeWave(WaveTriggerType::PreviousWaveCleared, 1.0F, {MakeWaveGroup(1, 0.0F, 1.0F)});
        Wave third = MakeWave(WaveTriggerType::RemainingAtMost, 0.5F, {MakeWaveGroup(1, 0.0F, 1.0F)}, 2.0F, 2);
        Wave fourth = MakeWave(WaveTriggerType::TargetDefeated, 0.25F, {MakeWaveGroup(1, 0.0F, 1.0F)}, 1.5F);
        WaveSpawnGroup drop;
        drop.count = 1;
        drop.intervalSeconds = 1.0F;
        drop.spawnType = SpawnSourceType::Airdrop;
        drop.dropCell = {8, 3};
        drop.isKeyTarget = true;
        drop.waypoints = {{{12, 3}, 0.75F}};
        fourth.groups.push_back(drop);
        cfg.waves = {first, second, third, fourth};

        const auto encoded = SerializeLevelJson(level);
        const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
        Expect(SerializeLevelJson(decoded) == encoded, "structured wave JSON round-trip is lossless");
        const auto& waves = decoded.config.waves;
        Expect(waves.size() == 4U, "JSON preserves every authored wave");
        if (waves.size() == 4U) {
            Expect(waves[0].trigger.type == WaveTriggerType::AfterTime &&
                   waves[0].trigger.delaySeconds == 0.5F &&
                   waves[0].trigger.maxWaitSeconds == 3.0F,
                   "JSON preserves AfterTime delay and maxWaitSeconds");
            Expect(waves[0].groups.size() == 1U && waves[0].groups[0].count == 2 &&
                   waves[0].groups[0].offsetSeconds == 0.2F &&
                   waves[0].groups[0].intervalSeconds == 0.3F &&
                   waves[0].groups[0].isKeyTarget &&
                   waves[0].groups[0].waypoints.size() == 1U &&
                   waves[0].groups[0].waypoints[0].waitSeconds == 1.5F,
                   "JSON preserves grouped spawn timing, key target flag and waypoints");
            Expect(waves[1].trigger.type == WaveTriggerType::PreviousWaveCleared,
                   "JSON preserves PreviousWaveCleared");
            Expect(waves[2].trigger.type == WaveTriggerType::RemainingAtMost &&
                   waves[2].trigger.remainingThreshold == 2 &&
                   waves[2].trigger.maxWaitSeconds == 2.0F,
                   "JSON preserves RemainingAtMost threshold and maxWaitSeconds");
            Expect(waves[3].trigger.type == WaveTriggerType::TargetDefeated &&
                   waves[3].groups.size() == 2U &&
                   waves[3].groups[1].spawnType == SpawnSourceType::Airdrop &&
                   waves[3].groups[1].dropCell == TileCoord{8, 3} &&
                   waves[3].groups[1].isKeyTarget &&
                   waves[3].groups[1].waypoints[0].waitSeconds == 0.75F,
                   "JSON preserves TargetDefeated, airdrop dropCell and key target groups");
        }
        Expect(decoded.config.enemyTemplates.size() == 1U &&
               decoded.config.enemyTemplates[0].iconKind == EnemyIconKind::Elite &&
               decoded.config.enemyTemplates[0].tier == EnemyTier::Boss &&
               decoded.config.enemyTemplates[0].tags == std::vector<std::string>({"远程", "高护甲"}),
               "JSON preserves EnemyTemplate iconKind / tier / tags");
        Expect(decoded.config.spawnEvents.empty() && decoded.config.TotalEnemyCount() == 6,
               "waves are the single source of truth and TotalEnemyCount matches");
    }

    // B) Historical fixtures still parse. The in-memory benchmark keeps its two-wave plan.
    {
        const auto dir = std::filesystem::path(TD_TEST_LEVEL_DIR);
        for (const auto id : {LevelId::Classic, LevelId::FungiOldDam}) {
            auto parsed = ParseLevelJson(*ReadLevelJson(LevelJsonPath(dir, id)), id);
            Expect(parsed.config.waves.empty() && parsed.config.spawnEvents.empty(),
                   "built-in levels do not gain authored waves");
            Expect(parsed.config.EffectiveWaves().empty(), "legacy JSON has no authored waves");
            Game game;
            game.SetLevel(std::move(parsed));
            Expect(!game.UsesStructuredWaves() && game.TotalWaves() == 0,
                   "loading level data does not inject the old demo waves");
            game.SetLevel(id);
            Expect(game.TotalWaves() == 2, "the explicit in-memory legacy level keeps the demo waves");
        }
    }

    // C) Legacy flat spawnEvents auto-map to one equivalent wave with identical timing.
    {
        auto level = MakeWaveTestLevel("wave_legacy");
        auto& cfg = level.config;
        cfg.spawnEvents = {
            SpawnEvent{0.3F, 2, 0.5F, SpawnSourceType::Ground, 0, {0, 0}, 0,
                       SpawnPathMode::FlowField, -1, {}},
            SpawnEvent{1.0F, 1, 1.0F, SpawnSourceType::Ground, 0, {0, 0}, 0,
                       SpawnPathMode::Waypoints, 0, {{{10, 3}, 1.0F}}},
        };
        const auto encoded = SerializeLevelJson(level);
        const auto decoded = ParseLevelJson(encoded, LevelId::Custom);
        Expect(SerializeLevelJson(decoded) == encoded, "legacy spawnEvents JSON stays field-lossless");
        const auto derived = decoded.config.EffectiveWaves();
        Expect(decoded.config.waves.size() == 1U && decoded.config.spawnEvents.size() == 2U,
               "legacy JSON keeps flat spawnEvents and auto-maps it to one equivalent wave");
        Expect(derived.size() == 1U && derived[0].trigger.type == WaveTriggerType::AfterTime &&
               derived[0].trigger.delaySeconds == 0.0F,
               "legacy spawnEvents derive exactly one immediate wave");
        Expect(derived[0].groups.size() == 2U &&
               derived[0].groups[0].offsetSeconds == 0.3F &&
               derived[0].groups[0].count == 2 &&
               derived[0].groups[0].intervalSeconds == 0.5F &&
               derived[0].groups[1].offsetSeconds == 1.0F &&
               derived[0].groups[1].pathMode == SpawnPathMode::Waypoints &&
               derived[0].groups[1].waypoints.size() == 1U,
               "legacy groups preserve absolute spawn time, count, interval and waypoints");

        Game game(Game::kMaxCost);
        game.SetLevel(decoded);
        Expect(game.UsesStructuredWaves() && game.TotalWaves() == 1 && game.Remaining() == 3,
               "legacy level runs through the structured scheduler as one wave with 3 pending enemies");
        game.StartWave();
        StepGame(game, 0.5F);
        Expect(game.Enemies().size() == 1U, "legacy timing: first enemy at 0.3s");
        StepGame(game, 0.4F);
        Expect(game.Enemies().size() == 2U, "legacy timing: second enemy at 0.8s");
        StepGame(game, 0.3F);
        Expect(game.Enemies().size() == 3U, "legacy timing: third enemy at 1.0s");
    }

    // D) Missing display metadata falls back smoothly for old templates.
    {
        auto level = MakeWaveTestLevel("wave_template_defaults");
        level.config.enemyTemplates = {
            EnemyTemplate{"旧步兵", EnemyVisualVariant::RedMonster, {1.0F, 1.0F, 1.0F},
                          1.0F, 5, 1.5F, 1, 1, false, false, 1},
            EnemyTemplate{"旧重装", EnemyVisualVariant::FurMonster, {1.0F, 1.0F, 1.0F},
                          1.0F, 9, 1.1F, 2, 3, false, false, 2},
            EnemyTemplate{"旧飞行", EnemyVisualVariant::RedMonster, {1.0F, 1.0F, 1.0F},
                          1.0F, 5, 1.8F, 1, 1, true, true, 1},
        };
        const auto decoded = ParseLevelJson(SerializeLevelJson(level), LevelId::Custom);
        Expect(decoded.config.enemyTemplates.size() == 3U, "legacy template list survives");
        const auto& t = decoded.config.enemyTemplates;
        Expect(t[0].iconKind == EnemyIconKind::Auto && t[0].tier == EnemyTier::Normal && t[0].tags.empty(),
               "legacy templates default to Auto/Normal/no tags");
        Expect(ResolveEnemyIcon(t[0]) == EnemyIconKind::Infantry &&
               ResolveEnemyIcon(t[1]) == EnemyIconKind::Heavy &&
               ResolveEnemyIcon(t[2]) == EnemyIconKind::Flying,
               "Auto icon fallback derives infantry / heavy / flying from legacy fields");
    }
}

void TestAuthoredSceneAssets() {
    auto level = MakeWaveTestLevel("scene_assets");
    const TileCoord routeCell{3, 3};
    const TileCoord highCell{2, 1};
    const TileCoord noDeployGround{3, 1};
    const TileCoord noDeployHigh{4, 1};
    level.grid.SetTile(highCell, {TileKind::Build, 0.8F});
    level.grid.SetTile(noDeployGround, {TileKind::NoDeployGround, 0.0F});
    level.grid.SetTile(noDeployHigh, {TileKind::NoDeployHighGround, 0.8F});
    Game bare;
    bare.SetLevel(level);

    const std::array<TileCoord, 7> propCells{
        routeCell, highCell, noDeployGround, noDeployHigh, TileCoord{1, 0}, TileCoord{2, 0}, TileCoord{3, 0}};
    const std::array<TileCoord, 5> decalCells{routeCell, highCell, noDeployGround, noDeployHigh, TileCoord{4, 0}};
    for (std::size_t i = 0; i < propCells.size(); ++i) {
        level.config.sceneProps.push_back({static_cast<ScenePropKind>(i), propCells[i],
            45.0F * static_cast<float>(i), 0.87F + 0.13F * static_cast<float>(i), {0.57F, 0.81F, 0.92F}});
    }
    for (std::size_t i = 0; i < decalCells.size(); ++i) {
        level.config.surfaceDecals.push_back({static_cast<SurfaceDecalKind>(i), decalCells[i],
            90.0F * static_cast<float>(i % 4), 0.76F + 0.24F * static_cast<float>(i)});
    }
    Game decorated;
    decorated.SetLevel(level);
    for (int z = 0; z < level.grid.CellsZ(); ++z) {
        for (int x = 0; x < level.grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            Expect(decorated.Routes().DistanceToGoal(cell) == bare.Routes().DistanceToGoal(cell) &&
                   decorated.Routes().Next(cell) == bare.Routes().Next(cell),
                   "scene decorations preserve reachability and next step");
            for (const auto preset : {TowerPreset::Line, TowerPreset::Fan}) {
                Expect(decorated.CheckPlacement(cell, preset) == bare.CheckPlacement(cell, preset),
                       "scene decorations preserve ground and high-ground deployment");
            }
        }
    }

    constexpr AtmospherePreset presets[]{AtmospherePreset::ClearDaylight, AtmospherePreset::NeonRainNight,
        AtmospherePreset::TidalDam, AtmospherePreset::FrozenTundra, AtmospherePreset::DuskRuins};
    constexpr WeatherKind weather[]{WeatherKind::None, WeatherKind::Rain, WeatherKind::None,
                                    WeatherKind::Snow, WeatherKind::Embers};
    for (std::size_t i = 0; i < std::size(presets); ++i) {
        auto& atmosphere = level.config.defaultAtmosphere;
        atmosphere = MakeAtmospherePreset(presets[i]);
        atmosphere.sunElevation += 1.25F;
        atmosphere.sunAzimuth -= 3.5F;
        atmosphere.fogDensity += 0.037F;
        if (atmosphere.tideLevel) atmosphere.tideLevel = 0.32F;
        const auto encoded = SerializeLevelJson(level);
        auto edited = ParseLevelJson(encoded, LevelId::Custom);
        Expect(edited.config.sceneProps.size() == propCells.size() &&
               edited.config.surfaceDecals.size() == decalCells.size() &&
               SerializeLevelJson(edited) == encoded,
               "all authored types, transforms, colors and atmosphere overrides round-trip");
        Expect(edited.config.defaultAtmosphere.preset == presets[i] &&
               VisualWeather(edited.config.defaultAtmosphere.preset, EnvironmentState::Normal) == weather[i],
               "each environment preset selects its weather");
        decorated.SetLevel(edited);
        if (presets[i] == AtmospherePreset::TidalDam) {
            Expect(decorated.GetEnvironment().WaterHeight() == 0.32F &&
                   decorated.GetEnvironment().State() == EnvironmentState::Tide,
                   "authored tidal water height applies on the first frame");
        }
        auto snapshot = edited;
        std::vector<TileCoord> selection(propCells.begin(), propCells.end());
        selection.insert(selection.end(), decalCells.begin(), decalCells.end());
        const auto deletion = SmartDeleteCells(edited, selection);
        Expect(deletion.clearedObjects && !deletion.deletedTerrain && edited.config.sceneProps.empty() &&
               edited.config.surfaceDecals.empty() && edited.grid.At(routeCell).kind == level.grid.At(routeCell).kind,
               "first X clears scene decorations and retains the underlying terrain");
        const auto cleaned = ParseLevelJson(SerializeLevelJson(edited), LevelId::Custom);
        Expect(cleaned.config.sceneProps.empty() && cleaned.config.surfaceDecals.empty(),
               "deleted props and decals stay absent after reload");
        edited = std::move(snapshot);
        Expect(SerializeLevelJson(edited) == encoded, "undo snapshot restores every authored value");
    }
}

} // namespace

int main() {
    const auto run = [](const char* name, void (*test)()) {
        std::cerr << "[route_test] " << name << '\n';
        test();
    };
    run("level_json", TestLevelJson);
    run("default_levels", TestDefaultLevels);
    run("placement", TestPlacement);
    run("live_detour", TestLiveDetour);
    run("cross_height_portals", TestCrossHeightPortals);
    run("eight_portal_pairs", TestEightPortalPairsAndColors);
    run("fence_terrain", TestFenceTerrain);
    run("no_deploy_terrain", TestNoDeployTerrain);
    run("multi_spawn_air", TestMultiSpawnAirAndJsonRoundTrip);
    run("airdrop_spawn", TestAirdropSpawnAndJsonRoundTrip);
    run("custom_map_dimensions", TestCustomMapDimensions);
    run("level_metadata", TestLevelMetadataAndCustomLibrary);
    run("empty_spawns_void", TestEmptySpawnsVoidAndTwoStageDelete);
    run("structured_wave_triggers", TestStructuredWaveTriggers);
    run("structured_wave_json_legacy", TestStructuredWaveJsonAndLegacyCompatibility);
    run("authored_scene_assets", TestAuthoredSceneAssets);
    return failures == 0 ? 0 : 1;
}
