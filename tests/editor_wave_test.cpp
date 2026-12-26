#include "editor_fixture.h"

using namespace editor_test;

int main() {
    auto flat = Fixture();
    flat.config.waves.clear();
    auto& event = flat.config.spawnEvents.emplace_back();
    event.spawnTime = 3.25F;
    event.count = 4;
    event.interval = 0.75F;
    auto parsed = RoundTrip(flat);
    CHECK(parsed.config.originalSpawnEvents && !parsed.config.spawnEvents.empty());
    LevelEditor editor;
    CHECK(editor.Load(parsed, "editor", false));
    const auto& normalized = editor.Draft().config;
    CHECK(normalized.spawnEvents.empty() && !normalized.originalSpawnEvents && normalized.waves.size() == 1);
    const auto& group = normalized.waves.front().groups.front();
    CHECK(group.count == 4 && group.offsetSeconds == 3.25F && group.intervalSeconds == 0.75F);
    parsed.config.spawnEvents.front().count = 7;
    parsed.config.waves.front().groups.front().count = 9;
    CHECK(!editor.Load(parsed, "conflict", false) && group.count == 4);
    auto level = Fixture();
    auto& cfg = level.config;
    auto& g = cfg.waves.front().groups.front();
    for (auto field : {&WaveSpawnGroup::moveActivationTime, &WaveSpawnGroup::attackActivationTime,
                       &WaveSpawnGroup::abilityActivationTime}) {
        for (float value : {-1.0F, -0.25F, 0.0F, 3600.0F}) {
            g.*field = value;
            CHECK(RoundTrip(level).config.waves[0].groups[0].*field == value);
        }
        for (float invalid : {-1.01F, 3600.25F}) {
            g.*field = invalid;
            CHECK(Rejected([&] { cfg.ValidateEnemyTemplates(); }));
        }
        g.*field = -1;
    }
    g.pathMode = SpawnPathMode::Waypoints;
    g.waypoints = {{{6,2},60},{{3,2},0}};
    LevelEditorData::MoveWaypoint(g, 0, 1);
    const auto points = RoundTrip(level).config.waves[0].groups[0].waypoints;
    CHECK(points[0].cell == TileCoord{3,2} && points[0].waitSeconds == 0);
    CHECK(points[1].cell == TileCoord{6,2} && points[1].waitSeconds == 60);
    for (float invalid : {-0.1F, 60.1F}) {
        g.waypoints[0].waitSeconds = invalid;
        CHECK(Rejected([&] { cfg.ValidateEnemyTemplates(); }));
    }
    g.waypoints[0].waitSeconds = 0;
    g.count = 201;
    CHECK(Rejected([&] { cfg.ValidateEnemyTemplates(); }));
    g.count = 200;
    cfg.waves[0].groups.resize(128);
    const auto result = RoundTrip(level);
    CHECK(result.config.waves[0].groups.size() == 128 && result.config.waves[0].groups.front().count == 200);
    CHECK(editor.Load(result, "large", false));
    editor.SelectCategory(6);
    editor.StartPick(LevelEditor::Pick::Waypoint, 0, 127);
    Click(editor, {5,2});
    CHECK(editor.Draft().config.waves[0].groups[127].waypoints.size() == 1);
    CHECK(editor.Draft().config.waves[0].groups[0].waypoints.size() == 2);
    cfg.waves[0].groups.emplace_back();
    CHECK(Rejected([&] { cfg.ValidateEnemyTemplates(); }));
    level = Fixture();
    cfg.waves.emplace_back().groups.emplace_back();
    CHECK(editor.Load(level, "editor", false));
    editor.SelectCategory(6);
    editor.StartPick(LevelEditor::Pick::Obstacle, 0);
    Click(editor, {4,2});
    CHECK(!editor.IsDirty());
    editor.StartPick(LevelEditor::Pick::Obstacle, 1);
    Click(editor, {4,2});
    CHECK(!editor.IsDirty() && editor.UndoDepth() == 0);
    auto& trigger = cfg.waves[1].trigger;
    trigger.type = WaveTriggerType::ObstacleDestroyed;
    trigger.obstacleCell = {4,2};
    CHECK(Rejected([&] { cfg.ValidateObstacles(level.grid); }));
    trigger.maxWaitSeconds = 0.5F;
    CHECK(!LevelEditorData::CanDeleteWave(cfg, 0) && LevelEditorData::CanDeleteWave(cfg, 1));
    CHECK(editor.Load(RoundTrip(level), "editor", false));
    Game game;
    CHECK(editor.StashForPlaytest(game));
    game.StartWave();
    for (int i = 0; i < 90; ++i) game.Update(1.0F / 60);
    CHECK(game.WaveStarted(1));
    cfg.waves.erase(cfg.waves.begin());
    CHECK(Rejected([&] { cfg.ValidateObstacles(level.grid); }));
    // The game uses eight classes for both F3 playtests and custom map reloads.
    LevelEditor battleEditor(Game::TowerRuleset::Classes8);
    auto custom = Fixture();
    custom.config.initialCost = 24;
    custom.config.initialBaseHp = 18;
    CHECK(battleEditor.Load(custom, "editor", false));
    CHECK(battleEditor.Draft().config.initialCost == 10 && battleEditor.Draft().config.initialBaseHp == 1);
    game.SetTowerRuleset(Game::TowerRuleset::Classes8);
    CHECK(battleEditor.StashForPlaytest(game));
    CHECK(game.Cost() == 10 && game.BaseHealth() == 1);
    CHECK(game.GetRedeploySnapshotM1(td::TowerClass::Vanguard).deployCost == 8);
    CHECK(game.OperatorStatsFor(td::TowerClass::Sniper).attack == 5);
    CHECK(battleEditor.RestoreFromPlaytest());
    game.SetPlayableLevel(RoundTrip(custom));
    CHECK(game.BaseHealth() == 1 && game.Cost() == 10);
    CHECK(game.OperatorStatsFor(td::TowerClass::Defender).maxHealth == 16);
    return Finish();
}
