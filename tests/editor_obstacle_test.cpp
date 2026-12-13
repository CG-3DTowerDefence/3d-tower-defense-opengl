#include "editor_fixture.h"

using namespace editor_test;
using Pick = LevelEditor::Pick;

static void Placement() {
    auto level = Fixture();
    auto& cfg = level.config;
    cfg.breachableRocks.push_back({{4,2},1});
    for (int hp : {1,9999}) {
        cfg.breachableRocks[0].maxHp = hp;
        CHECK(RoundTrip(level).config.breachableRocks[0].maxHp == hp);
    }
    for (int hp : {0,10000}) {
        cfg.breachableRocks[0].maxHp = hp;
        CHECK(Rejected([&] { cfg.ValidateObstacles(level.grid); }));
    }
    cfg.breachableRocks[0].maxHp = 9999;
    cfg.breachableRocks.push_back({{4,2},6});
    CHECK(Rejected([&] { cfg.ValidateObstacles(level.grid); }));
    cfg.breachableRocks.pop_back();
    cfg.waves[0].groups[0].spawnType = SpawnSourceType::Airdrop;
    cfg.waves[0].groups[0].dropCell = {4,2};
    CHECK(Rejected([&] { cfg.ValidateObstacles(level.grid); }));
    cfg.waves[0].groups[0].spawnType = SpawnSourceType::Ground;
    LevelEditor ed;
    CHECK(ed.Load(level,"editor",false));
    ed.SelectRockBrush();
    Click(ed,{0,2});
    Click(ed,{11,2});
    CHECK(!ed.IsDirty());
    ed.SelectCategory(1);
    Click(ed,{4,2});
    CHECK(ed.CopySelection());
    ed.UpdatePointer(false,TileCoord{6,3});
    CHECK(ed.PasteClipboard());
    CHECK(LevelEditorData::RockHp(ed.Draft().config,{6,3}) == 9999);
    Click(ed,{7,3},true);
    CHECK(ed.MirrorSelection(true));
    CHECK(LevelEditorData::RockHp(ed.Draft().config,{7,3}) == 9999);
    CHECK(!LevelEditorData::RockHp(ed.Draft().config,{6,3}));
    ed.ResizeMap(7,6,false);
    CHECK(ed.Draft().grid.CellsX() == 12);
    Click(ed,{7,3});
    CHECK(ed.DeleteSelectedObjects());
    CHECK(!LevelEditorData::RockHp(ed.Draft().config,{7,3}) && ed.Draft().grid.At({7,3}).kind == TileKind::Path);
    CHECK(ed.DeleteSelectedObjects() && ed.Draft().grid.At({7,3}).kind == TileKind::Void);
    ed.Undo();
    ed.Undo();
    CHECK(LevelEditorData::RockHp(ed.Draft().config,{7,3}) == 9999);
}

static void Persistence(const LevelData& draft) {
    const std::filesystem::path root = "editor_obstacle_fixture";
    const auto path = root / "custom/editor.json";
    auto large = draft;
    auto& name = large.config.enemyTemplates[0].name;
    name = "测试";
    constexpr std::size_t limit = 1048576;
    const auto bytes = SerializeLevelJson(large).size();
    CHECK(bytes < limit);
    name.append(limit - bytes, 'a');
    SaveCustomLevel(root,large,"editor");
    SaveAutosaveDraft(root,large);
    const auto file = ReadLevelJson(path);
    const auto backup = ReadLevelJson(AutosavePath(root));
    CHECK(file && file->size() == limit && backup && backup->size() == limit);
    name += 'a';
    int errors = 0;
    try { SaveCustomLevel(root,large,"editor"); } catch (const LevelSizeError&) { ++errors; }
    try { SaveAutosaveDraft(root,large); } catch (const LevelSizeError&) { ++errors; }
    CHECK(errors == 2 && file == ReadLevelJson(path) && backup == ReadLevelJson(AutosavePath(root)));
}

static void Playtest() {
    auto level = Fixture(T::E7);
    auto& cfg = level.config;
    for (auto id : {T::E10, T::B5, T::B1}) cfg.enemyTemplates.push_back(MakeEnemyTemplate(id));
    cfg.enemyTemplates[2].flightHeight = 3.25F;
    cfg.waves.resize(3);
    cfg.waves[1].groups.emplace_back().enemyTemplateId = 2;
    cfg.waves[2].trigger.type = WaveTriggerType::PreviousWaveCleared;
    cfg.waves[2].trigger.delaySeconds = 15;
    auto& truck = cfg.waves[2].groups.emplace_back();
    truck.enemyTemplateId = 1;
    truck.moveActivationTime = -0.25F;
    truck.attackActivationTime = 12;
    truck.abilityActivationTime = 13.5F;
    truck.targetGoalIndex = 0;
    truck.pathMode = SpawnPathMode::Waypoints;
    truck.waypoints.push_back({{6,2},60});
    cfg.waves[2].groups.emplace_back().enemyTemplateId = 3;
    // A walkable but isolated cell passes the brush check and fails runtime route validation.
    for (auto c : {TileCoord{9,5}, TileCoord{10,4}, TileCoord{11,5}})
        level.grid.SetTile(c,{TileKind::Void,0});
    LevelEditor ed;
    Game game;
    CHECK(ed.Load(level,"editor",false));
    ed.SelectRockBrush();
    Click(ed,{4,2});
    CHECK(ed.Preview().HasBreachableRock({4,2}));
    ed.SelectCategory(6);
    ed.StartPick(Pick::Obstacle,1);
    Click(ed,{4,2});
    CHECK(ed.View().obstacleCell == TileCoord{4,2});
    ed.SelectCategory(1);
    Click(ed,{4,2});
    const auto steps = ed.UndoDepth();
    CHECK(!ed.DeleteSelectedObjects() && ed.UndoDepth() == steps);
    ed.SelectCategory(6);
    ed.StartPick(Pick::Unload,2,0);
    Click(ed,{4,2});
    CHECK(ed.UndoDepth() == steps);
    Click(ed,{8,2});
    CHECK(ed.View().unloadCell == TileCoord{8,2});
    ed.ResizeMap(7,6,false);
    CHECK(ed.Draft().grid.CellsX() == 12 && ed.Connected());
    const auto previous = ed.Preview().LevelGeneration();
    const auto oldGame = game.LevelGeneration();
    ed.StartPick(Pick::Unload,2,0);
    Click(ed,{10,5});
    CHECK(!ed.Connected() && ed.Preview().LevelGeneration() == previous);
    const auto invalid = SerializeLevelJson(ed.Draft());
    const auto invalidSteps = ed.UndoDepth();
    CHECK(!ed.StashForPlaytest(game) && ed.Active() && !ed.HasPlaytestStash());
    CHECK(game.LevelGeneration() == oldGame && ed.Preview().LevelGeneration() == previous);
    CHECK(ed.UndoDepth() == invalidSteps && ed.RedoDepth() == 0 && SerializeLevelJson(ed.Draft()) == invalid);
    ed.Undo();
    CHECK(ed.RefreshPreview() == LevelEditor::Refresh::Full && ed.Connected());
    const auto source = SerializeLevelJson(ed.Draft());
    const auto undo = ed.UndoDepth(), redo = ed.RedoDepth();
    const auto generation = ed.Preview().LevelGeneration();
    auto bad = RoundTrip(ed.Draft());
    bad.config.waves[2].groups[0].unloadCell = {4,2};
    CHECK(!ed.Load(bad,"bad",false));
    CHECK(ed.Preview().LevelGeneration() == generation && SerializeLevelJson(ed.Draft()) == source);
    CHECK(ed.UndoDepth() == undo && ed.RedoDepth() == redo && redo == 1 && ed.SelectedKey() == "editor");
    Persistence(ed.Draft());
    CHECK(ed.StashForPlaytest(game) && !ed.Active());
    CHECK(game.Level().enemyTemplates[2].flightHeight == 3.25F);
    game.StartWave();
    for (int i = 0; i < 1800 && !game.WaveStarted(1); ++i) game.Update(1.0F/60);
    CHECK(!game.HasBreachableRock({4,2}) && game.WaveStarted(1));
    bool picked = false, waited = false, unloaded = false;
    for (int i = 0; i < 7200 && !unloaded; ++i) {
        game.Update(1.0F/60);
        for (const auto& enemy : game.Enemies()) {
            if (!enemy.carrierCapacity) continue;
            picked |= enemy.passengerCount > 0;
            waited |= enemy.waypointWaitRemaining > 59;
            if (enemy.unloaded) {
                CHECK(enemy.unloadCell == TileCoord{8,2} && enemy.passengerCount == 0);
                unloaded = true;
            }
        }
    }
    CHECK(game.WaveStarted(2) && picked && waited && unloaded);
    CHECK(ed.RestoreFromPlaytest() && ed.IsDirty());
    CHECK(ed.UndoDepth() == undo && ed.RedoDepth() == redo && SerializeLevelJson(ed.Draft()) == source);
    ed.Redo();
    ed.RefreshPreview();
    CHECK(!ed.Connected() && SerializeLevelJson(ed.Draft()) == invalid);
}

int main() {
    Placement();
    Playtest();
    return Finish();
}
