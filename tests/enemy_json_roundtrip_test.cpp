#include "Game.h"
#include "LevelJson.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "roundtrip:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

namespace {
void Compare(const EnemyTemplate& a, const EnemyTemplate& b) {
    // Independent of the writer so a missing field on both sides still fails.
#define FIELD(key) CHECK(a.key == b.key)
    FIELD(name); FIELD(visualVariant); FIELD(colorTint); FIELD(scale); FIELD(maxHp);
    FIELD(moveSpeed); FIELD(attackDamage); FIELD(baseWeight); FIELD(pitImmune);
    FIELD(isFlying); FIELD(goalDamage); FIELD(iconKind); FIELD(tier); FIELD(tags);
    FIELD(defense); FIELD(artsResist); FIELD(hitCountHp); FIELD(attackRange);
    FIELD(attackInterval); FIELD(flightHeight); FIELD(deathrattle); FIELD(splitCount);
    FIELD(splitTemplateIndex); FIELD(explodeRadius); FIELD(explodeDamage);
    FIELD(burnDps); FIELD(burnDuration); FIELD(selfBleedPctPerSec); FIELD(intrinsicStealth);
    FIELD(openingStrikeMultiplier); FIELD(executeChargeSeconds); FIELD(executeDamage);
    FIELD(executeCooldown); FIELD(refractionResistBonus); FIELD(overloadWarmupSeconds);
    FIELD(overloadSpeedMult); FIELD(overloadAttackSpeedMult); FIELD(totemAura);
    FIELD(auraRadius); FIELD(auraHasteBonus); FIELD(deflectDistance); FIELD(deflectReduction);
    FIELD(unblockable); FIELD(transportable); FIELD(canBreachObstacles);
    FIELD(meleeSplashOrthogonal); FIELD(meleeSplashMaxDeltaY); FIELD(carrierCapacity);
    FIELD(carrierPickupRadius); FIELD(archetypeId); FIELD(baseTemplateId);
#undef FIELD
}

LevelData Level() {
    LevelData l{LevelConfig{}, MapGrid{12, 6, 1}};
    auto& cfg = l.config;
    cfg.id = LevelId::Custom;
    cfg.customId = "r2_roundtrip";
    cfg.groundSpawns = {{0,2}};
    cfg.goals = {{11,2}};
    for (int x = 0; x < 12; ++x)
        for (int z = 0; z < 6; ++z) l.grid.SetTile({x,z}, {TileKind::Path, 0, true});
    l.grid.SetTile({0,2}, {TileKind::Start, 0});
    l.grid.SetTile({11,2}, {TileKind::Goal, 0});
    return l;
}

void CheckInvalid(const std::string& text) {
    try { (void)ParseLevelJson(text, LevelId::Custom); }
    catch (const std::exception&) { return; }
    CHECK(false);
}

void Full() {
    using T = EnemyTemplateId;
    auto level = Level();
    auto& c = level.config;
    for (int i = 0; i < 20; ++i)
        c.enemyTemplates.push_back(MakeEnemyTemplate(static_cast<T>(i)));
    const auto get = [&](T id) -> EnemyTemplate& { return c.enemyTemplates.at(static_cast<std::size_t>(id)); };
    auto& b = get(T::B1);
    b.name = "变体 \"/测试\"";
    b.maxHp = 312;
    b.scale = 1.1875F;
    b.moveSpeed = 1.234567F;
    b.pitImmune = true;
    b.goalDamage = 7;
    b.colorTint = {0.13F, 0.23F, 0.89F};
    b.iconKind = EnemyIconKind::Infantry;
    b.tier = EnemyTier::Boss;
    b.tags = {"近战", "运输"};
    get(T::B2).archetypeId.reset();
    get(T::B3).baseTemplateId.reset();
    get(T::B5).flightHeight = 3.4F;
    get(T::E1_Split).splitTemplateIndex = 1;
    get(T::E1_Split).splitCount = 16;
    get(T::E1_Explode).explodeRadius = 2.25F;
    get(T::E5).executeCooldown = 4.5F;
    get(T::E7).meleeSplashMaxDeltaY = 0.625F;
    get(T::E8).overloadAttackSpeedMult = 2.125F;
    get(T::E8).overloadSpeedMult = 2.875F;
    get(T::E10).carrierPickupRadius = 1.375F;
    get(T::E11_Haste).auraHasteBonus = 0.375F;
    get(T::E11_Deflect).deflectDistance = 4.25F;
    get(T::E11_Deflect).deflectReduction = 0.625F;
    c.breachableRocks = {{{4,2}, 14}, {{5,3}}};
    c.waves.resize(2);
    c.waves[0].name = "First";
    c.waves[0].groups.emplace_back().enemyTemplateId = static_cast<int>(T::E7);
    auto& wave = c.waves[1];
    wave.name = "Second";
    wave.trigger = {WaveTriggerType::ObstacleDestroyed, 1.25F, 3, 50, {4,2}};
    auto& g = wave.groups.emplace_back();
    g.enemyTemplateId = static_cast<int>(T::E10);
    g.offsetSeconds = 0.875F;
    g.count = 2;
    g.intervalSeconds = 2.25F;
    g.pathMode = SpawnPathMode::Waypoints;
    g.waypoints.push_back({{3,2}, 0.875F});
    g.targetGoalIndex = 0;
    g.moveActivationTime = -0.5F;
    g.attackActivationTime = 0;
    g.abilityActivationTime = 3.75F;
    g.unloadCell = {8,2};
    g.isKeyTarget = true;
    const auto json = SerializeLevelJson(level);
    const auto parsed = ParseLevelJson(json, c.id);
    CHECK(json == SerializeLevelJson(parsed));
    const auto& out = parsed.config;
    CHECK(out.enemyTemplates.size() == 20 && out.waves.size() == 2);
    for (std::size_t i = 0; i < 20; ++i) Compare(c.enemyTemplates[i], out.enemyTemplates[i]);
    CHECK(out.breachableRocks.size() == 2);
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(out.breachableRocks[i].cell == c.breachableRocks[i].cell);
        CHECK(out.breachableRocks[i].maxHp == c.breachableRocks[i].maxHp);
    }
    const auto& t = out.waves[1].trigger;
    CHECK(t.type == wave.trigger.type && t.obstacleCell == wave.trigger.obstacleCell);
    CHECK(t.maxWaitSeconds == 50 && t.delaySeconds == 1.25F && t.remainingThreshold == 3);
    const auto& r = out.waves[1].groups.at(0);
    CHECK(r.moveActivationTime == -0.5F && r.attackActivationTime == 0 && r.abilityActivationTime == 3.75F);
    CHECK(r.unloadCell == g.unloadCell && r.enemyTemplateId == g.enemyTemplateId && r.isKeyTarget);
    CHECK(r.pathMode == g.pathMode && r.waypoints.size() == 1 && r.waypoints[0].cell == TileCoord{3,2});
    CHECK(r.waypoints[0].waitSeconds == 0.875F && r.targetGoalIndex == 0 && r.count == 2);
    Game game;
    CHECK(game.TrySetLevel(parsed));
    for (const std::string key : {"\"archetypeId\": \"B1\"", "\"baseTemplateId\": \"B1\""}) {
        auto bad = json;
        bad.replace(bad.find(key), key.size(), key.substr(0, key.size()-3) + "Z9\"");
        CheckInvalid(bad);
    }
    b.baseTemplateId = T::E9;
    CheckInvalid(SerializeLevelJson(level));
    b.baseTemplateId = T::B1;
    g.enemyTemplateId = 20;
    CheckInvalid(SerializeLevelJson(level));
}

void Compatibility() {
    auto level = Level();
    auto& c = level.config;
    c.enemyTemplates.emplace_back();
    c.spawnEvents.emplace_back();
    const auto original = SerializeLevelJson(level);
    for (auto key : {"archetypeId", "baseTemplateId", "breachableRocks", "unloadCell", "ActivationTime"})
        CHECK(original.find(key) == std::string::npos);
    auto parsed = ParseLevelJson(original, c.id);
    CHECK(original == SerializeLevelJson(parsed));
    Compare(c.enemyTemplates.front(), parsed.config.enemyTemplates.at(0));
    auto removed = parsed;
    removed.config.waves.clear();
    CHECK(BuildEffectiveWaves(removed.config).empty());
    CHECK(ParseLevelJson(SerializeLevelJson(removed), c.id).config.waves.empty());
    auto fallback = level;
    fallback.config.enemyTemplates.clear();
    auto implicit = SerializeLevelJson(fallback);
    CHECK(ParseLevelJson(implicit, c.id).config.waves.size() == 1);
    implicit.insert(implicit.find('{') + 1, "\"enemyTemplates\": [], ");
    CheckInvalid(implicit);
    auto& group = parsed.config.waves.at(0).groups.at(0);
    group.attackActivationTime = -0.125F;
    group.abilityActivationTime = -0.75F;
    group.isKeyTarget = true;
    const auto upgraded = SerializeLevelJson(parsed);
    CHECK(upgraded.find("\"spawnEvents\"") == std::string::npos);
    const auto edited = ParseLevelJson(upgraded, c.id);
    const auto& g = edited.config.waves.at(0).groups.at(0);
    CHECK(g.attackActivationTime == -0.125F && g.abilityActivationTime == -0.75F && g.isKeyTarget);
    CHECK(SerializeLevelJson(edited) == upgraded);
    parsed.config.spawnEvents.front().count = 7;
    bool conflict = false;
    try { (void)SerializeLevelJson(parsed); }
    catch (const std::invalid_argument&) { conflict = true; }
    CHECK(conflict);
    c.spawnEvents.front().templateIndex = 1;
    CheckInvalid(SerializeLevelJson(level));

    Game game;
    const auto verify = [&](const std::filesystem::path& path, LevelId id) {
        const auto source = ReadLevelJson(path);
        CHECK(source);
        const auto data = ParseLevelJson(*source, id);
        CHECK(game.TrySetLevel(data));
        const auto text = SerializeLevelJson(data);
        CHECK(text == SerializeLevelJson(ParseLevelJson(text, id)));
        CHECK(text.find("baseTemplateId") == std::string::npos && text.find("breachableRocks") == std::string::npos);
    };
    int count = 0;
    for (const auto& f : DiscoverLevelFiles(TD_BUILTIN_LEVEL_DIR)) {
        if (f.readOnly) { verify(f.path, f.id); ++count; }
    }
    CHECK(count == 5);
    for (auto id : {LevelId::Classic, LevelId::FungiOldDam}) verify(LevelJsonPath(TD_TEST_LEVEL_DIR, id), id);
}
} // namespace

int main() {
    Full();
    Compatibility();
}
