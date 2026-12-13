#include "r2_e_fixture.h"

#include <fstream>
#include <limits>

template<class F> bool Rejects(F action) {
    try { action(); }
    catch (const std::exception&) { return true; }
    return false;
}

int main() {
    namespace fs = std::filesystem;
    const fs::path root = "persistence_fixture";
    const auto path = root / "custom/test.json";
    auto l = Level();
    auto& c = l.config;
    SaveCustomLevel(root, l, "test");
    SaveAutosaveDraft(root, l);
    const auto saved = ReadLevelJson(path);
    const auto backup = ReadLevelJson(AutosavePath(root));
    CHECK(saved && backup && LoadAutosaveDraft(root));
    auto bad = l;
    bad.config.waves[0].groups[0].enemyTemplateId = 1;
    std::ofstream(root / "custom/bad.json") << SerializeLevelJson(bad);
    std::ofstream(root / "custom/broken.json") << "{";
    const auto entries = DiscoverLevelFiles(root);
    CHECK(entries.size() == 1 && entries.front().key == "test");
    auto invalidCost = l;
    invalidCost.config.initialCost = 100;
    CHECK(Rejects([&]{ SaveCustomLevel(root,invalidCost,"test"); }));
    CHECK(Rejects([&]{ SaveAutosaveDraft(root,invalidCost); }));
    CHECK(ReadLevelJson(path) == saved && ReadLevelJson(AutosavePath(root)) == backup);
    auto big = l;
    constexpr std::size_t limit = 1024 * 1024;
    big.config.enemyTemplates.front().name.append(limit - saved->size(), 'a');
    CHECK(SerializeLevelJson(big).size() == limit);
    SaveCustomLevel(root, big, "test");
    const auto exact = ReadLevelJson(path);
    CHECK(exact && exact->size() == limit);
    big.config.enemyTemplates.front().name += 'z';
    CHECK(Rejects([&]{ SaveCustomLevel(root, big, "test"); }));
    CHECK(Rejects([&]{ SaveAutosaveDraft(root, big); }));
    CHECK(ReadLevelJson(path) == exact && ReadLevelJson(AutosavePath(root)) == backup);
    std::ofstream(AutosavePath(root), std::ios::binary) << std::string(limit + 1, 'x');
    CHECK(!LoadAutosaveDraft(root));

    Game game;
    game.SetLevel(l);
    game.StartWave();
    game.Update(0.1F);
    const auto tick = game.LogicTick();
    const auto* before = game.Enemies().data();
    for (float v : {21.0F, std::numeric_limits<float>::quiet_NaN(),
                    std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
        auto invalid = Level(T::B4);
        invalid.config.enemyTemplates[0].attackRange = v;
        CHECK(!game.TrySetLevel(invalid));
        CHECK(Rejects([&]{ ParseLevelJson(SerializeLevelJson(invalid), LevelId::Custom); }));
        CHECK(game.LogicTick() == tick && game.Enemies().data() == before);
    }
    auto invalidGrid = l;
    CHECK(Rejects([&]{ invalidGrid.grid.SetTile({2,2}, {TileKind::Path,std::numeric_limits<float>::quiet_NaN()}); }));
    invalidGrid.grid.SetTile({2,2}, {TileKind::Path,17.0F});
    CHECK(!game.TrySetLevel(invalidGrid));
    auto invalidWave = l;
    invalidWave.config.waves.front().groups.front().moveActivationTime = 3601;
    CHECK(!game.TrySetLevel(invalidWave));
    c.enemyTemplates = {MakeEnemyTemplate(T::E1_Split), MakeEnemyTemplate(T::B2), MakeEnemyTemplate(T::B1)};
    c.waves[0].groups[0].enemyTemplateId = 2;
    c.enemyTemplates[0].splitTemplateIndex = 1;
    const auto original = SerializeLevelJson(l);
    CHECK(!TryRemoveEnemyTemplate(c, 2) && !TryRemoveEnemyTemplate(c, 1));
    CHECK(SerializeLevelJson(l) == original);
    c.enemyTemplates[0].splitTemplateIndex = 2;
    c.spawnEvents.emplace_back().templateIndex = 2;
    CHECK(TryRemoveEnemyTemplate(c, 1));
    CHECK(c.enemyTemplates[0].splitTemplateIndex == 1 && c.waves[0].groups[0].enemyTemplateId == 1);
    CHECK(c.spawnEvents[0].templateIndex == 1);
    c.waves.clear();
    c.enemyTemplates[0].splitTemplateIndex = -1;
    CHECK(!TryRemoveEnemyTemplate(c, 1));
    auto parsed = ParseLevelJson(SerializeLevelJson(l), LevelId::Custom);
    auto flat = parsed;
    flat.config.spawnEvents[0].count = 9;
    CHECK(flat.config.TotalEnemyCount() == 9 && game.TrySetLevel(flat));
    CHECK(game.CombatCapacity().scheduledEnemies == 9);
    flat.config.waves[0].groups[0].count = 5;
    CHECK(!game.TrySetLevel(flat) && Rejects([&]{ SerializeLevelJson(flat); }));
    flat = parsed;
    flat.config.spawnEvents.clear();
    CHECK(flat.config.TotalEnemyCount() == 0 && BuildEffectiveWaves(flat.config).empty());
    flat = parsed;
    flat.config.waves.clear();
    CHECK(flat.config.WaveEnemyCount() == 0 && flat.config.TotalEnemyCount() == 0);
    CHECK(ParseLevelJson(SerializeLevelJson(flat), LevelId::Custom).config.waves.empty());
    parsed.config.waves[0].groups[0].count = 7;
    parsed.config.NormalizeTimeline();
    CHECK(parsed.config.TotalEnemyCount() == 7 && parsed.config.spawnEvents.empty());
    const auto text = SerializeLevelJson(parsed);
    CHECK(SerializeLevelJson(ParseLevelJson(text, LevelId::Custom)) == text);
}
