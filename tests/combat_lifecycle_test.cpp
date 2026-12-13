#include "r2_e_fixture.h"

struct EnemyMechanicsTest {
    static void Start(Game& game, LevelData level) {
        game.SetTowerRuleset(Game::TowerRuleset::Classes8);
        game.SetLevel(std::move(level));
        game.StartWave();
        game.Update(dt);
        CHECK(!game.Enemies().empty());
    }

    static void Split() {
        for (int cause = 0; cause < 4; ++cause) {
            auto l = Level(T::E1_Split);
            l.config.enemyTemplates[0].maxHp = 1;
            l.config.waves[0].groups[0].moveActivationTime = 100;
            auto& wave = l.config.waves.emplace_back();
            wave.trigger.type = WaveTriggerType::PreviousWaveCleared;
            wave.groups.emplace_back();
            if (cause == 1) l.grid.SetTile({0,2}, {TileKind::Start, 0, false, TileEffect::Originium});
            Game g;
            Start(g, l);
            if (cause == 0) {
                CHECK(g.PlaceTowerM1({1,2}, td::TowerClass::Vanguard, Facing::West) == Game::Placement::Allowed);
                for (int i = 0; i < 180 && !g.Kills(); ++i) g.Update(dt);
            } else if (cause == 1) {
                g.Update(0.4F);
            } else {
                auto& e = g.m_enemies.front();
                e.silenced = cause == 2;
                CHECK(g.ApplyDamage(1, {0, e.position, 1, DamageType::True,
                    cause == 2 ? Game::DamageCause::DirectAttack : Game::DamageCause::VoidKill, true}));
            }
            g.Update(dt);
            if (cause < 2) {
                CHECK(g.Kills() == 1 && !g.WaveStarted(1) && g.WaveLiveCount(0) == 3);
                for (const auto& child : g.Enemies()) CHECK(g.ApplyDamage(child.id, 999));
                g.Update(2 * dt);
            }
            CHECK(g.WaveStarted(1));
        }
    }

    static void Activation() {
        Game g;
        auto l = Level(T::E7);
        auto& group = l.config.waves[0].groups[0];
        group.attackActivationTime = 4;
        l.config.breachableRocks = {{{1,2},1}};
        Start(g, l);
        g.Update(3);
        CHECK(g.HasBreachableRock({1,2}) && g.Enemies()[0].breachProgress == 0);
        CHECK(g.Grid().WorldToCell(g.Enemies()[0].position) == TileCoord{0,2});
        g.Update(3);
        CHECK(!g.HasBreachableRock({1,2}));
        for (auto type : {T::B1,T::B4}) {
            l = Level(type);
            l.config.waves[0].groups[0].attackActivationTime = 5;
            l.config.enemyTemplates[0].maxHp = 1000;
            Start(g, l);
            CHECK(g.PlaceTowerM1({1,2}, td::TowerClass::Vanguard, Facing::West) == Game::Placement::Allowed);
            g.Update(4);
            CHECK(g.Towers().front().health == Game::kTowerHealth && g.Enemies()[0].meleeProgress == 0);
            g.Update(3);
            CHECK(g.Towers().empty() || g.Towers().front().health < Game::kTowerHealth);
        }
        l = Level(T::E8);
        l.config.waves[0].groups[0].abilityActivationTime = 2;
        Start(g,l);
        CHECK(g.ApplyDamage(1, 1));
        g.Update(2);
        CHECK(g.Enemies()[0].overloadState == Game::Enemy::OverloadState::Dormant);
        CHECK(g.ApplyDamage(1, 1));
        CHECK(g.SetEnemyFrozen(1, 1));
        g.Update(1);
        CHECK(g.Enemies()[0].overloadWarmupRemaining == 1.5F);
        g.Update(1.6F);
        CHECK(g.Enemies()[0].IsOverloaded());

        l = Level(T::E10);
        l.config.waves[0].groups[0].unloadCell = {0,2};
        l.config.waves[0].groups[0].abilityActivationTime = 2;
        Start(g,l);
        g.Update(1);
        CHECK(!g.Enemies()[0].unloaded && g.Grid().WorldToCell(g.Enemies()[0].position) == TileCoord{0,2});
        g.Update(1.1F);
        CHECK(g.Enemies()[0].unloaded);

        l = Level(T::E10);
        l.config.portals.push_back({0,{2,2},{6,2}});
        auto& truck = l.config.waves[0].groups[0];
        truck.unloadCell = {2,2};
        truck.abilityActivationTime = 4;
        l.config.enemyTemplates.push_back(MakeEnemyTemplate(T::B1));
        l.config.waves[0].groups.emplace_back().enemyTemplateId = 1;
        Start(g,l);
        CHECK(!g.Enemies().front().passengerCount);
        g.Update(3);
        CHECK(!g.Enemies()[0].unloaded && !g.Enemies()[0].teleportGeneration);
        CHECK(g.Grid().WorldToCell(g.Enemies()[0].position) == TileCoord{2,2});
        g.Update(1.2F);
        CHECK(g.Enemies()[0].unloaded && g.Enemies()[0].teleportGeneration == 1);
    }

    static void Floor() {
        for (auto mode : {EnvironmentState::Normal, EnvironmentState::Darkness, EnvironmentState::Tide,
                          EnvironmentState::Freeze, EnvironmentState::OriginiumStorm}) {
            Game g;
            auto l = Level(T::E9);
            l.grid.SetTile({0,2}, {TileKind::Start, 0, false, TileEffect::Originium});
            l.config.waves[0].groups[0].moveActivationTime = 100;
            Start(g,l);
            g.ForceEnvironment(mode);
            auto& e = g.m_enemies.front();
            e.position = g.Grid().CellCenter({2,2});
            CHECK(g.SetEnemyFrozen(1, 3));
            for (int i = 1; i < 17; ++i) g.Update(dt);
            CHECK(e.health == 15 && e.remainingHits == 15);
            g.Update(dt);
            CHECK(e.health == 14 && e.remainingHits == 14);
            e.position = g.Grid().CellCenter({0,2});
            g.Update(0.5F);
            const float left = e.originiumTickRemaining;
            e.inStasis = true;
            g.Update(2);
            CHECK(e.originiumTickRemaining == left && e.health == 14);
            e.inStasis = false;
            g.Update(0.5F);
            CHECK(e.health == 13 && e.remainingHits == 13);
            CHECK(g.ApplyDamage(1,999) && e.remainingHits == 12 && e.health == 12);
            Game::DamageEvent hit;
            hit.rawAmount = 2;
            CHECK(g.ApplyDamage(1,hit) && e.remainingHits == 11 && e.health == 11);
            e.position = g.Grid().CellCenter({2,2});
            g.Update(11);
            CHECK(g.Enemies().empty() && g.Kills() == 1);
        }
    }

    static void TransportDot() {
        auto l = Level(T::E10);
        auto& cfg = l.config;
        cfg.enemyTemplates.push_back(MakeEnemyTemplate(T::E9));
        cfg.enemyTemplates.back().transportable = true;
        cfg.waves[0].groups[0].abilityActivationTime = 0.2F;
        cfg.waves[0].groups[0].moveActivationTime = 100;
        auto& passenger = cfg.waves[0].groups.emplace_back();
        passenger.enemyTemplateId = 1;
        passenger.moveActivationTime = 100;
        l.grid.SetTile({0,2}, {TileKind::Start, 0, false, TileEffect::Originium});
        Game g;
        Start(g,l);
        g.Update(0.25F);
        auto& e = g.m_enemies.at(1);
        CHECK(e.inStasis && e.originiumTickRemaining > 0 && e.originiumTickRemaining < 0.2F);
        const float left = e.originiumTickRemaining;
        g.Update(1);
        CHECK(e.originiumTickRemaining == left && e.remainingHits == 15);
        CHECK(g.ApplyDamage(g.Enemies().front().id, 999));
        g.Update(dt);
        CHECK(g.Enemies().size() == 1 && !g.Enemies()[0].inStasis);
        CHECK(g.Enemies()[0].originiumTickRemaining == left);
        g.Update(0.2F);
        CHECK(g.Enemies()[0].remainingHits == 14);
    }

    static void Replay() {
        // The first contact lasts less than the first damage delay. The
        // subsequent ticks must survive movement and the frame-rate change.
        for (const int fps : {30, 60, 144}) {
            auto level = Level(T::E9);
            level.grid.SetTile({0,2}, {TileKind::Start,0,false,TileEffect::Originium});
            level.config.enemyTemplates[0].moveSpeed = 2.0F;
            Game g;
            g.SetLevel(level);
            g.StartWave();
            for (int i = 0; i < 4 * fps; ++i) g.Update(1.0F / fps);
            CHECK(g.LogicTick() == 240 && g.Enemies().size() == 1);
            CHECK(g.Enemies()[0].remainingHits == 11 && g.Enemies()[0].health == 11);
        }
    }

    static void Stampede() {
        Game g;
        auto l = Level();
        l.config.enemyTemplates[0].maxHp = 1000;
        l.config.waves[0].groups[0].moveActivationTime = 100;
        Start(g,l);
        auto& e = g.m_enemies.front();
        e.position = g.Grid().CellCenter({5,2});
        for (int x : {1,2}) {
            CHECK(g.PlaceTowerM1({x,2},td::TowerClass::Vanguard,Facing::East) == Game::Placement::Allowed);
            g.ResolveTowerSkillM1(g.m_towers.back());
        }
        CHECK(g.RetreatTower({1,2}));
        for (int i = 0; i < 120; ++i) g.TickStampedes(dt);
        CHECK(e.stampedeHits == 2 && g.m_stampedes.empty());
        g.ResolveTowerSkillM1(g.m_towers.front());
        for (int i = 0; i < 120; ++i) g.TickStampedes(dt);
        CHECK(e.stampedeHits == 3);
        g.Reset();
        for (const auto word : g.m_steedHits) CHECK(word == 0);
        for (const auto& slot : g.m_steedGroups) CHECK(slot.remaining == 0);
    }
};

int main() {
    EnemyMechanicsTest::Split();
    EnemyMechanicsTest::Activation();
    EnemyMechanicsTest::Floor();
    EnemyMechanicsTest::TransportDot();
    EnemyMechanicsTest::Replay();
    EnemyMechanicsTest::Stampede();
}
