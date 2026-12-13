#include "Game.h"

#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "freeze:%d %s\n", __LINE__, #expr); std::exit(1); } } while (false)

struct FreezeControlTest {
    static constexpr float dt = 1.0F / 60;
    static Game Fixture() {
        LevelData level{LevelConfig{}, MapGrid{12, 6, 1.0F}};
        level.config.groundSpawns = {{0, 2}};
        level.config.goals = {{11, 2}};
        level.config.waves.resize(1);
        level.config.waves.front().groups.resize(1);
        level.config.waves.front().groups.front().count = 4;
        for (int z = 0; z < 6; ++z)
            for (int x = 0; x < 12; ++x) level.grid.SetTile({x,z}, {TileKind::Path, 0});
        Game g(99);
        g.SetLevel(std::move(level));
        g.StartWave();
        CheckedPush(g.m_enemies, {1, g.Grid().CellCenter({3,2}), TileCoord{4,2}});
        g.m_enemies.front().ageSeconds = 1;
        return g;
    }

    static void PulseAndAbilities() {
        auto g = Fixture();
        auto& e = g.m_enemies.front();
        Game::Tower support{{{2,2}, TowerPreset::Line, Facing::East}};
        support.combat.activeSkillMode = td::TowerMode::Supporter_Silence;
        e.refractionResistBonus = 40;
        e.artsResist = 10;
        e.executeTargetCell = TileCoord{1,2};
        e.executeChargeElapsed = 1;
        e.executeChargeSeconds = 2;
        e.executeDamage = 1;
        e.overloadWarmupSeconds = 2;
        e.overloadWarmupRemaining = 1;
        e.overloadState = Game::Enemy::OverloadState::WarmingUp;
        e.canBreachObstacles = true;
        e.breachProgress = 0.5F;
        g.ApplySupporterPulse(support, false);
        CHECK(e.IsFrozen() && e.EffectiveArtsResist() == 10);
        CHECK(!e.executeTargetCell && e.executeChargeElapsed == 0 && e.executeCooldownRemaining == e.executeCooldown);
        const auto pos = e.position;
        for (int i = 0; i < 36; ++i) {
            CHECK(e.IsFrozen());
            g.MoveEnemies(dt);
        }
        CHECK(!e.IsFrozen() && e.position == pos && e.breachProgress == 0.5F);
        CHECK(e.overloadWarmupRemaining == 1 && e.executeCooldownRemaining == e.executeCooldown);
        g.MoveEnemies(dt);
        CHECK(e.position != pos && e.overloadWarmupRemaining < 1 && e.executeCooldownRemaining < e.executeCooldown);
        CHECK(e.EffectiveArtsResist() == 10);
        g.ApplySupporterPulse(support, true);
        CHECK(e.freezeLimiter.frozenAccum == 1.2F);
        CHECK(g.SetEnemyFrozen(1, 0));
        g.m_logicTick = 359;
        g.ApplySupporterPulse(support, false);
        CHECK(!e.IsFrozen());
        g.m_logicTick = 360;
        g.ApplySupporterPulse(support, false);
        CHECK(e.IsFrozen() && e.freezeLimiter.frozenAccum == 0.6F);
        CHECK(g.SetEnemyFrozen(1, 1) && g.SetEnemyFrozen(1, 0.2F));
        g.ApplySupporterPulse(support, true);
        CHECK(e.freezeRemaining == 1 && e.freezeLimiter.frozenAccum == 0.6F);
    }

    static void CombatAndFloor() {
        auto g = Fixture();
        auto& e = g.m_enemies.front();
        e.attackRange = 5;
        e.rangedCooldown = 0.5F;
        e.waypointWaitRemaining = 1;
        e.isFlying = true;
        const auto pos = e.position;
        CHECK(g.SetEnemyFrozen(1, 2));
        g.MoveEnemies(dt);
        CHECK(e.position == pos && e.waypointWaitRemaining == 1 && e.rangedCooldown == 0.5F);
        e.isFlying = false;
        CHECK(g.PlaceTower({{3,2}, TowerPreset::Line, Facing::East}) == Game::Placement::Allowed);
        CHECK(e.blockedBy.has_value());
        e.meleeProgress = 0.999;
        const int hp = g.Towers().front().health;
        g.m_grid.SetTile({3,2}, {TileKind::Path, 0, false, TileEffect::Originium});
        e.originiumTickRemaining = 0.01F;
        const int before = e.health;
        e.selfBleedAccum = 0.999F;
        e.selfBleedPctPerSec = 0.2F;
        g.MoveEnemies(dt);
        CHECK(e.health == before - 2 && e.blockedBy && e.meleeProgress == 0.999);
        CHECK(g.Towers().front().health == hp);
        e.hitCountHp = e.remainingHits = 3;
        CHECK(g.ApplyDamage(1, Game::DamageEvent{0, pos, 1, DamageType::Physical}));
        CHECK(e.remainingHits == 2);
        CHECK(g.SetEnemyFrozen(1, 0));
        g.MoveEnemies(dt);
        CHECK(g.Towers().front().health < hp);
    }

    static void Carrier() {
        auto g = Fixture();
        auto& e = g.m_enemies.front();
        e.carrierCapacity = 4;
        CheckedPush(g.m_enemies, {2, e.position, TileCoord{4,2}});
        g.m_enemies.back().transportable = true;
        g.SetEnemyFrozen(1, 1);
        g.MoveEnemies(dt);
        CHECK(!e.passengerCount);
        g.SetEnemyFrozen(1, 0);
        g.MoveEnemies(dt);
        CHECK(e.passengerCount == 1);
        e.unloadCell = {3,2};
        g.SetEnemyFrozen(1, 1);
        g.MoveEnemies(dt);
        CHECK(e.passengerCount == 1 && g.m_enemies.back().inStasis);
        e.health = 0;
        g.QueueDeathBurst(e);
        CHECK(e.passengerCount == 0 && !g.m_enemies.back().inStasis);
    }

    static void Motion() {
        auto g = Fixture();
        auto& e = g.m_enemies.front();
        g.SetEnemyFrozen(1, 3);
        e.stunnedRemaining = 2;
        Game::Tower specialist{{{2,2}, TowerPreset::Line, Facing::East}};
        specialist.cls = td::TowerClass::Specialist;
        g.m_grid.SetTile({4,2}, {TileKind::Path, 0, false, TileEffect::Originium});
        g.ResolveTowerSkillM1(specialist);
        CHECK(e.forced && e.forced->end == g.Grid().CellCenter({5,2}));
        for (int i = 0; i < 7; ++i) g.MoveEnemies(dt);
        CHECK(e.originiumTickRemaining < Game::kEnemyOriginiumFirstTick);
        for (int i = 0; i < 8; ++i) g.MoveEnemies(dt);
        CHECK(!e.forced && e.position == g.Grid().CellCenter({5,2}) && e.IsFrozen());
        specialist.combat.mode = td::TowerMode::Specialist_Pull;
        specialist.combat.activeSkillMode = td::TowerMode::Specialist_Pull;
        e.position = g.Grid().CellCenter({2,3});
        g.m_grid.SetTile({3,3}, {TileKind::Obstacle, 0});
        g.ResolveTowerSkillM1(specialist);
        CHECK(!e.forced);
        g.m_grid.SetTile({3,3}, {TileKind::Path, 0});
        g.ResolveTowerSkillM1(specialist);
        CHECK(e.forced);
        for (int i = 0; i < 15; ++i) g.MoveEnemies(dt);
        CHECK(e.position == g.Grid().CellCenter({3,2}));
        CHECK(g.PlaceTowerM1({8,1}, td::TowerClass::Defender, Facing::East) == Game::Placement::Allowed);
        g.m_towers.front().combat.skillActive = true;
        g.EnsureGoldenTile({8,2}, g.FindGoldenTileOwner({8,1}));
        e.goldenAnchor = {g.FindGoldenTileOwner({8,2}), {8,2}, true};
        g.UpdateDefenderRecalls(1);
        CHECK(e.position == g.Grid().CellCenter({8,2}) && e.teleportGeneration == 1 && e.IsFrozen());
        g.m_grid.SetTile({9,2}, {TileKind::Pit, -0.5F});
        e.baseWeight = 1;
        CHECK(g.TryDisplaceEnemy(e.id, {1,0}) == Game::Displacement::Moved);
        for (int i = 0; i < 8; ++i) g.MoveEnemies(dt);
        CHECK(g.Enemies().empty() && g.FallingEnemies().size() == 1);
    }
};

int main() {
    FreezeControlTest::PulseAndAbilities();
    FreezeControlTest::CombatAndFloor();
    FreezeControlTest::Carrier();
    FreezeControlTest::Motion();
}
