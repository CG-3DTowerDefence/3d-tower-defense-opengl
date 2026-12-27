#include "Game.h"
#include "LevelJson.h"

#include <algorithm>

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <new>
#ifdef _MSC_VER
#include <malloc.h>
#ifdef _DEBUG
#include <crtdbg.h>
#endif
#endif

namespace {
bool tracking = false;
unsigned allocations = 0, crtAllocations = 0;
#if defined(_MSC_VER) && defined(_DEBUG)
int __cdecl HeapHook(int operation, void*, std::size_t, int, long, const unsigned char*, int) {
    if (tracking && (operation == _HOOK_ALLOC || operation == _HOOK_REALLOC)) ++crtAllocations;
    return 1;
}
#endif
void Begin() {
    allocations = crtAllocations = 0;
    tracking = true;
}
void* Allocate(std::size_t n, std::size_t alignment = 0) {
    if (tracking) ++allocations;
    if (!n) n = 1;
#ifdef _MSC_VER
    void* p = alignment ? _aligned_malloc(n, alignment) : std::malloc(n);
#else
    void* p = alignment ? std::aligned_alloc(alignment, ((n + alignment - 1) / alignment) * alignment)
                        : std::malloc(n);
#endif
    if (!p) throw std::bad_alloc();
    return p;
}
}

void* operator new(std::size_t n) { return Allocate(n); }
void* operator new[](std::size_t n) { return Allocate(n); }
void* operator new(std::size_t n, std::align_val_t a) { return Allocate(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return ::operator new(n, a); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete[](p); }
void operator delete(void* p, std::align_val_t) noexcept {
#ifdef _MSC_VER
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete[](void* p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }

namespace {
void Check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "combat capacity failure at %d\n", line);
        std::exit(1);
    }
}
#define CHECK(x) Check((x), __LINE__)

void End(const char* label) {
    tracking = false;
    std::printf("%s new=%u crt=%u\n", label, allocations, crtAllocations);
    CHECK(!allocations && !crtAllocations);
}

void TestReset() {
    Game g;
    Begin();
    for (int pass = 0; pass < 2; ++pass) {
        g.Reset();
        g.StartWave();
        for (int i = 0; i < 300; ++i) g.Update(1.0F / 60);
    }
    End("legacy reset/replay");
}

void TestBuiltins() {
    for (const auto& file : DiscoverLevelFiles(TD_BUILTIN_LEVEL_DIR)) {
        if (!file.readOnly) continue;
        const auto json = ReadLevelJson(file.path);
        CHECK(json.has_value());
        Game g;
        g.SetLevel(ParseLevelJson(*json, file.id));
        const auto& p = g.CombatCapacity();
        std::printf("%s cells=%zu sites=%zu enemies=%zu shots=%zu horses=%zu bytes=%zu\n",
                    file.key.c_str(), p.gridCells, p.deployableCells, p.maxEnemies,
                    p.maxProjectiles, p.maxStampedes, p.budgetBytes);
        Begin();
        g.Reset();
        g.StartWave();
        for (int i = 0; i < 120; ++i) g.Update(1.0F / 60);
        End("builtin");
    }
}

void TestCampaign() {
    using C = td::TowerClass;
    using F = Facing;
    struct Drop { int second; C cls; TileCoord cell; F facing; bool fan = false; };
    const auto play = [](const char* file, std::initializer_list<Drop> drops, int expectedKills) {
        const auto json = ReadLevelJson(std::filesystem::path(TD_BUILTIN_LEVEL_DIR) / file);
        CHECK(json.has_value());
        auto level = ParseLevelJson(*json, LevelId::Builtin);
        AddBossToFinalStage(level);
        Game game;
        game.SetTowerRuleset(Game::TowerRuleset::Classes8);
        game.SetPlayableLevel(std::move(level));
        Begin();
        game.Reset();
        CHECK(game.Cost() == 10 && game.BaseHealth() == 1);
        CHECK(game.GetRedeploySnapshotM1(C::Vanguard).deployCost == 8);
        int tick = 0;
        for (; tick < 120 * 60 && game.IsPlaying(); ++tick) {
            for (const auto& drop : drops) {
                if (tick == drop.second * 60) {
                    CHECK(game.PlaceTowerM1(drop.cell, drop.cls, drop.facing) == Game::Placement::Allowed);
                    const auto* tower = game.FindTower(drop.cell);
                    CHECK(tower && tower->health == tower->maxHealth);
                }
                if (drop.fan && tick == drop.second * 60 + 30)
                    CHECK(game.TrySwitchTowerModeM1(drop.cell, td::TowerMode::Sniper_Fan));
            }
            if (!tick) game.StartWave();
            game.Update(1.0F / 60);
        }
        CHECK(game.GetPhase() == Game::Phase::Victory && game.BaseHealth() == 1);
        CHECK(game.WaveNumber() == 3 && game.Kills() == expectedKills && game.Enemies().empty());
        game.CheatRestoreBaseHealth();
        CHECK(game.BaseHealth() == 1 && game.MaxBaseHealth() == 1);
        game.Reset();
        CHECK(game.BaseHealth() == 1 && game.Cost() == 10 && game.Towers().empty());
        game.CheatRestoreBaseHealth();
        CHECK(game.BaseHealth() == 99 && game.MaxBaseHealth() == 99 && game.Level().initialBaseHp == 1);
        game.Reset();
        CHECK(game.BaseHealth() == 1 && game.MaxBaseHealth() == 1);
        End(file);
        std::printf("victory %.2fs, %d kills\n", tick / 60.0, expectedKills);
    };
    play("custom_stage.json", {{2,C::Sniper,{8,2},F::South,true}, {14,C::Defender,{9,3},F::East}}, 24);
    play("custom_stage_2.json", {{2,C::Sniper,{6,5},F::South,true}}, 28);
    play("custom_stage_3.json", {{2,C::Sniper,{2,2},F::East,true}, {10,C::Vanguard,{5,3},F::East},
                                 {16,C::Vanguard,{4,3},F::East}}, 24);
    play("custom_stage_4.json", {{0,C::Vanguard,{2,2},F::North}, {4,C::Vanguard,{7,4},F::South},
                                 {10,C::Sniper,{7,3},F::West,true}, {18,C::Sniper,{4,2},F::West}}, 26);
    play("custom_stage_5.json", {{2,C::Defender,{8,1},F::North}, {14,C::Defender,{7,3},F::North},
                                 {26,C::Sniper,{9,1},F::South}, {38,C::Defender,{10,3},F::East},
                                 {50,C::Sniper,{7,2},F::East}}, 28);
}

LevelData MixedLevel() {
    LevelData level{LevelConfig{}, MapGrid{16, 6, 1.0F}};
    auto& cfg = level.config;
    cfg.initialCost = 99;
    cfg.groundSpawns = {{0, 2}};
    cfg.goals = {{15, 2}};
    cfg.resonanceSeeds = {{8, 2}};
    for (int x = 0; x < 16; ++x) {
        level.grid.SetTile({x, 1}, {TileKind::Build, 0.0F});
        level.grid.SetTile({x, 2}, {TileKind::Path, 0.0F, true});
        level.grid.SetTile({x, 3}, {TileKind::Build, 0.9F});
    }
    for (int x = 9; x <= 13; ++x) level.grid.SetTile({x, 1}, {TileKind::Path, 0.0F});
    for (int x = 10; x <= 12; ++x) cfg.breachableRocks.push_back({{x, 2}, 6});
    cfg.enemyTemplates.resize(7);
    auto& types = cfg.enemyTemplates;
    for (auto& type : types) {
        type.maxHp = 10000;
        type.name.assign(80, 'X');
        type.moveSpeed = 0.5F;
    }
    types[0].transportable = true;
    types[1].carrierCapacity = 4;
    types[2].deathrattle = DeathrattleKind::Split;
    types[2].splitCount = 16;
    types[2].splitTemplateIndex = 0;
    types[3].totemAura = TotemAuraKind::Haste;
    types[4].totemAura = TotemAuraKind::Deflect;
    types[5].canBreachObstacles = true;
    types[6].deathrattle = DeathrattleKind::Explode;
    cfg.waves.resize(1);
    const int counts[] = {64, 8, 12, 3, 3, 1, 2};
    for (int type = 0; type < 7; ++type) {
        for (int n = 0; n < counts[type]; ++n) {
            WaveSpawnGroup group;
            group.enemyTemplateId = type;
            if (type == 5) {
                group.pathMode = SpawnPathMode::Waypoints;
                group.waypoints.push_back({{4, 2}, 0.1F});
            }
            cfg.waves.front().groups.push_back(group);
        }
    }
    return level;
}

void TestCapacity() {
    std::vector<int> full;
    full.reserve(1);
    while (full.size() < full.capacity()) CheckedPush(full, 7);
    const auto capacity = full.capacity();
    bool refused = false;
    try { CheckedPush(full, 8); } catch (const std::logic_error&) { refused = true; }
    CHECK(refused && full.capacity() == capacity && full.back() == 7);

    Game game;
    CHECK(game.CombatCapacity().maxEnemies == 48);
    game.StartWave();
    game.Update(0.25F);
    const auto tick = game.LogicTick();
    const auto* data = game.Enemies().data();
    LevelData level{GetLevelConfig(LevelId::Classic), CreateLevelMap()};
    level.config.enemyTemplates.resize(1);
    auto& tpl = level.config.enemyTemplates.front();
    tpl.deathrattle = DeathrattleKind::Split;
    level.config.waves.resize(1);
    // Keep 4097 / 4096 mothers while respecting the persisted 200 per group.
    auto& groups = level.config.waves.front().groups;
    groups.resize(21);
    for (auto& item : groups) item.count = 200;
    groups.front().count = 97;
    tpl.splitCount = 0;
    std::string error;
    CHECK(!game.TrySetLevel(level, &error) && !error.empty());
    CHECK(game.LogicTick() == tick && game.Enemies().data() == data);
    game.Update(0.25F);
    CHECK(game.LogicTick() > tick);
    groups.front().count = 96;
    CHECK(game.TrySetLevel(level, &error) && error.empty());
    CHECK(game.CombatCapacity().maxEnemies == 16384);
    tpl.carrierCapacity = 5;
    CHECK(!game.TrySetLevel(level));
    tpl.carrierCapacity = 0;
    tpl.splitCount = 17;
    CHECK(!game.TrySetLevel(level));
    tpl.splitCount = 16;
    CHECK(!game.TrySetLevel(level));
    groups.resize(1);
    auto& group = groups.front();
    group.count = 2;
    CHECK(game.TrySetLevel(level) && game.CombatCapacity().maxEnemies == 34);
    // The source and normalized schedule each own one path. Move the input
    // so the test only needs one 64 MiB buffer before preflight rejects it.
    group.waypoints.resize(CombatCapacityPlan::byteLimit / (2 * sizeof(PathWaypoint)) + 1);
    bool overBudget = false;
    try {
        game.SetLevel(std::move(level));
    } catch (const std::length_error& ex) {
        overBudget = std::string_view(ex.what()).find("128 MiB") != std::string_view::npos;
    }
    CHECK(overBudget && game.CombatCapacity().maxEnemies == 34);
}
}

struct CombatStorageTest {
    static void Mixed() {
        Game g;
        g.SetLevel(MixedLevel());
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        const auto& p = g.CombatCapacity();
        CHECK(p.maxEnemies == 285 && p.carrierSlots == 32);
        std::size_t peak = 0;
        Begin();
        g.Reset();
        const TileCoord cells[] = {{1, 3}, {2, 3}, {1, 1}, {2, 1}, {3, 1}, {3, 3}, {0, 3}, {0, 1}};
        for (unsigned i = 0; i < 8; ++i) {
            CHECK(g.PlaceTowerM1(cells[i], static_cast<td::TowerClass>(i), Facing::East)
                  == Game::Placement::Allowed);
        }
        g.StartWave();
        g.Update(1.0F / 60);
        CHECK(g.Enemies().size() == 93);
        CHECK(g.EnemyName(g.Enemies().front()).size() == 80);
        int full = 0;
        for (auto& e : g.m_enemies) {
            if (e.carrierCapacity) {
                CHECK(e.passengerCount == 4);
                ++full;
                e.position = g.m_grid.CellCenter({8, 1}); // Force the drop-cell BFS.
                g.UnloadCarrierPassengers(e);
            }
            if (e.canBreachObstacles) {
                for (int x = 10; x <= 12; ++x) {
                    const TileCoord cell{x, 2};
                    CHECK(g.HasBreachableRock(cell));
                    e.position = g.Grid().CellCenter({x - 1, 2});
                    e.movementTarget = cell;
                    for (int swing = 0; swing < 6 && g.HasBreachableRock(cell); ++swing)
                        CHECK(g.TryBreachObstacle(e, Game::kEnemyMeleeInterval));
                    CHECK(!g.HasBreachableRock(cell));
                }
            }
            if (e.deathrattle != DeathrattleKind::None) e.health = 0;
        }
        CHECK(full == 8 && !g.HasBreachableRock({10, 2}) && !g.HasBreachableRock({11, 2}) && !g.HasBreachableRock({12, 2}));
        CHECK(std::count_if(g.Enemies().begin(), g.Enemies().end(),
            [](const Game::Enemy& e) { return !e.inStasis && e.teleportGeneration == 1; }) == 32);
        g.Update(1.0F / 60);
        CHECK(g.Enemies().size() == 271);
        for (auto cell : cells) {
            CHECK(g.SetTowerSp(cell, 100.0F));
            CHECK(g.ActivateTowerSkillM1(cell));
        }
        for (int i = 0; i < 180; ++i) {
            g.Update(1.0F / 60);
            peak = std::max(peak, g.Projectiles().size());
        }
        CHECK(peak > 0);
        g.Reset();
        g.StartWave();
        g.Update(1.0F / 60);
        CHECK(g.Enemies().size() == 93);
        End("mixed");
        std::printf("mixed peak=%zu bytes=%zu\n", peak, p.budgetBytes);

        Begin();
        g.Reset();
        g.CheatFillSp();
        for (unsigned i = 0; i < 8; ++i) {
            CHECK(g.PlaceTowerM1(cells[i], static_cast<td::TowerClass>(i), Facing::East)
                  == Game::Placement::Allowed);
            CHECK(g.Towers().back().combat.sp == 0.0F);
        }
        g.StartWave();
        g.Update(1.0F / 60);
        g.TogglePause();
        const auto pulse = g.VanguardCostPulseSeq();
        CHECK(g.Cost() < Game::kMaxCost && g.m_costProgress > 0.0);
        g.CheatAddCost();
        g.CheatAddCost();
        CHECK(g.Cost() == Game::kMaxCost && g.m_costProgress == 0.0 && g.VanguardCostPulseSeq() == pulse);
        g.CheatFillSp();
        CHECK(g.IsPaused() && g.Towers().size() == 8);
        g.CheatRestoreBaseHealth();
        CHECK(g.IsPaused() && g.BaseHealth() == 99 && g.MaxBaseHealth() == 99);
        for (const auto& tower : g.Towers()) {
            CHECK(tower.combat.sp == tower.combat.maxSp && !tower.combat.skillActive);
        }
        End("battle cheats");
    }

    static void SplitCarriers() {
        auto level = MixedLevel();
        level.config.enemyTemplates[2].splitTemplateIndex = 1;
        for (int x = 4; x <= 6; ++x) level.grid.SetTile({x, 1}, {TileKind::Path, 0.0F});
        Game g;
        g.SetLevel(level);
        CHECK(g.CombatCapacity().carrierSlots == 32 + 12 * 16 * 4);
        Begin();
        for (int iteration = 0; iteration < 2; ++iteration) {
            g.Reset();
            CHECK(g.FindBreachableRock({10, 2})->health == 6);
            const TileCoord box{5, 2};
            CHECK(g.PlaceBox(box) == Game::Placement::Allowed);
            Game::Enemy hammer{300, g.Grid().CellCenter({4, 2}), box};
            hammer.canBreachObstacles = true;
            CHECK(g.TryBreachObstacle(hammer, Game::kEnemyMeleeInterval) && !g.HasBox(box));
            for (int i = 0; i < 12; ++i)
                CheckedPush(g.m_pendingSplits, {g.Grid().CellCenter({2, 2}), 0, 16, 1});
            g.SpawnDeathBursts();
            CHECK(g.Enemies().size() == 192);
            for (const auto& e : g.Enemies()) CHECK(e.carrierCapacity == 4);
        }
        End("split carriers / box / reset");
    }

    static void Volley() {
        Game g;
        g.SetLevel(MixedLevel());
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        Begin();
        g.StartWave();
        g.Update(1.0F / 60);
        for (auto& e : g.m_enemies) e.position = g.Grid().CellCenter({2, 2});
        // Force simultaneous fan impacts independently of the economy and cooldowns.
        for (int x = 0; x < 4; ++x) {
            const Facing facing = x == 0 ? Facing::East : Facing::North;
            CHECK(g.PlaceTowerM1({x, 3}, td::TowerClass::Sniper, facing) == Game::Placement::Allowed);
            auto& tower = g.m_towers.back();
            tower.combat.skillActive = true;
            tower.combat.activeSkillMode = td::TowerMode::Sniper_Fan;
            for (int i = 0; i < 10; ++i) g.ResolveTowerAttackM1(tower);
            CHECK(g.SetTowerBurn({x, 3}, 10000.0F, 1.0F));
        }
        CHECK(g.Projectiles().size() == 200);
        g.MoveProjectiles(1.0F / 60);
        g.UpdateTowerEffects(1.0F / 60);
        CHECK(g.Towers().empty() && g.Projectiles().size() == 200);
        for (const auto& shot : g.Projectiles()) CHECK(shot.damageOwnerId > UINT32_MAX);
        for (int i = 0; i < 60; ++i) g.MoveProjectiles(1.0F / 60);
        CHECK(g.Projectiles().empty() && !g.ProjectileTimeouts());
        CHECK(std::any_of(g.Enemies().begin(), g.Enemies().end(),
            [](const auto& enemy) { return enemy.lastDamageOwnerId > UINT32_MAX; }));
        End("200 projectiles and burnout");
    }

    static void Edges() {
        Game g;
        Begin();
        g.EnsureGoldenTile({1, 1}, 1);
        g.EnsureGoldenTile({1, 1}, 2);
        CHECK(g.m_goldenTiles.size() == 1 && g.m_goldenTiles.front().ownerId == 2);
        g.UpdateGoldenTiles(0.1F);
        CHECK(g.m_goldenTiles.front().decaying);
        g.EnsureGoldenTile({1, 1}, 3);
        CHECK(!g.m_goldenTiles.front().decaying && g.m_goldenTiles.front().lingerRemaining == 0);
        g.m_steedGroups.at(0) = {1, 1}; // Synthetic single horse owns one live slot.
        CheckedPush(g.m_stampedes, {{1, 1}, {1, 0}, 1.05F, 0, 1, true});
        for (int i = 0; i < 120; ++i) g.UpdateTowersM1(1.0F / 60);
        CHECK(g.m_stampedes.empty());
        CHECK(g.m_nextCombatVisualEvent == 1);
        g.Reset();
        td::CombatVisualEvent event{};
        event.durationSec = 1;
        for (std::size_t i = 0; i < Game::kCombatVisualEventCapacity + 2; ++i) g.PushCombatVisualEvent(event);
        CHECK(g.VisualEventOverwrites() == 2);
        Game::Pillar pillar{{1, 1}};
        pillar.fallStep = TileCoord{1, 0};
        CheckedPush(g.m_enemies, {1, g.m_grid.CellCenter({2, 1}), std::nullopt});
        g.m_enemies.back().archetype = kArmored;
        CheckedPush(g.m_enemies, {2, g.m_grid.CellCenter({4, 1}), std::nullopt});
        g.FinishCollapse(pillar);
        CHECK(g.m_enemies.size() == 1 && g.m_enemies.front().id == 2);
        CHECK(g.m_pendingBursts.size() == 1);
        g.m_enemies.front().blockedBy = TileCoord{1, 1};
        Game::Projectile shot{};
        shot.position = glm::vec3{1000.0F};
        shot.source.cell = {1, 1};
        shot.targetId = 2;
        shot.targetGeneration = g.LevelGeneration();
        CheckedPush(g.m_projectiles, shot);
        for (unsigned i = 1; i < 600; ++i) g.MoveProjectiles(1.0F / 60);
        CHECK(g.m_projectiles.size() == 1);
        g.MoveProjectiles(1.0F / 60);
        CHECK(g.m_projectiles.empty() && g.ProjectileTimeouts() == 1);
        auto& enemy = g.m_enemies.front();
        enemy.forced = Game::ForcedMotion{{4, 1}, {5, 1}, enemy.position,
            g.m_grid.CellCenter({5, 1}), 0.01F, 0.0F, true};
        g.AdvanceForcedMotion(enemy, 0.02F);
        CHECK(enemy.health == 0 && g.FallingEnemies().size() == 1);
        End("edges");
    }
};

int main() {
#if defined(_MSC_VER) && defined(_DEBUG)
    const auto previous = _CrtSetAllocHook(HeapHook);
#endif
    Begin();
    ::operator delete(::operator new(8));
    ::operator delete[](::operator new[](8));
    ::operator delete(::operator new(64, std::align_val_t{64}), std::align_val_t{64});
    ::operator delete[](::operator new[](64, std::align_val_t{64}), std::align_val_t{64});
    tracking = false;
    CHECK(allocations == 4);
#if defined(_MSC_VER) && defined(_DEBUG)
    CHECK(crtAllocations >= 4);
#endif
    std::printf("sizeof Enemy=%zu Tower=%zu Projectile=%zu DeathRecord=%zu\n",
        sizeof(Game::Enemy), sizeof(Game::Tower), sizeof(Game::Projectile), sizeof(Game::DeathRecord));
    TestReset();
    CombatStorageTest::Edges();
    TestCapacity();
    TestBuiltins();
    TestCampaign();
    CombatStorageTest::Mixed();
    CombatStorageTest::SplitCarriers();
    CombatStorageTest::Volley();
#if defined(_MSC_VER) && defined(_DEBUG)
    _CrtSetAllocHook(previous);
#endif
}
