#include "r2_e_fixture.h"

struct EnemyMechanicsTest {
    static void DeploymentAndSweep() {
        auto l = Level();
        l.grid.SetTile({2,2}, {TileKind::NoDeployGround, 0});
        l.grid.SetTile({2,3}, {TileKind::Fence, 0});
        l.grid.SetTile({4,3}, {TileKind::Build, 1});
        l.config.waves[0].groups[0].moveActivationTime = 100;
        Game game;
        game.SetTowerRuleset(Game::TowerRuleset::Classes8);
        game.SetLevel(l);
        using C = td::TowerClass;
        for (const auto cell : {TileCoord{0,2}, TileCoord{11,2}, TileCoord{2,2}})
            CHECK(game.CheckPlacementM1(cell, C::Vanguard) != Game::Placement::Allowed);
        CHECK(game.CheckPlacementM1({1,2}, C::Vanguard) == Game::Placement::Allowed);
        CHECK(game.CheckPlacementM1({2,3}, C::Vanguard) == Game::Placement::Allowed);
        CHECK(game.CheckPlacementM1({4,3}, C::Sniper) == Game::Placement::Allowed);
        game.StartWave();
        game.Update(dt);
        auto& e = game.m_enemies.front();
        e.position = game.Grid().CellCenter({4,2});
        e.forced = Game::ForcedMotion{{4,2},{6,2},e.position,game.Grid().CellCenter({6,2}),0,0,false,0};
        CHECK(game.PlaceBox({5,2}) == Game::Placement::EnemyOccupied);
        e.forced->destination = {5,1};
        e.forced->end = game.Grid().CellCenter({5,1});
        CHECK(game.PlaceBox({5,2}) == Game::Placement::EnemyOccupied);
        CHECK(game.PlaceBox({4,1}) == Game::Placement::EnemyOccupied);
        e.forced.reset();
        CHECK(game.PlaceBox({5,2}) == Game::Placement::Allowed);
    }

    static void Pillar() {
        auto l = Level();
        l.grid.SetTile({8,3}, {TileKind::Build, 0.5F});
        l.grid.SetTile({8,2}, {TileKind::Obstacle, 0});
        l.config.pillarCells = {{8,2}};
        l.config.waves[0].groups[0].moveActivationTime = 100;
        auto& w = l.config.waves.emplace_back();
        w.trigger.type = WaveTriggerType::ObstacleDestroyed;
        w.trigger.obstacleCell = {8,2};
        w.groups.emplace_back();
        Game g;
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        g.SetLevel(l);
        CHECK(g.PlaceTowerM1({8,3},td::TowerClass::Sniper,Facing::North) == Game::Placement::Allowed);
        g.StartWave();
        bool unstable = false;
        for (int i = 0; i < 1200 && !g.WaveStarted(1); ++i) {
            g.Update(dt);
            const auto* p = g.FindPillar({8,2});
            if (p && !p->health && !p->fallStep) {
                CHECK(!g.WaveStarted(1));
                unstable = true;
            }
        }
        CHECK(unstable && g.WaveStarted(1));
        g.Reset();
        CHECK(g.FindPillar({8,2})->health == Game::kPillarHealth);
    }

    static void Portal() {
        for (auto type : {T::B1, T::E7, T::E10}) {
            auto l = Level(type);
            l.config.portals.push_back({0,{3,2},{1,2}});
            auto& group = l.config.waves[0].groups[0];
            group.targetGoalIndex = 0;
            group.pathMode = SpawnPathMode::Waypoints;
            group.waypoints.push_back({{6,2}, 0.2F});
            if (type == T::E10) group.unloadCell = {8,2};
            Game game;
            game.SetLevel(l);
            CHECK(game.Routes().Next({3,2}) == TileCoord{1,2});
            game.StartWave();
            const int hp = game.BaseHealth();
            game.Update(60);
            CHECK(game.Enemies().empty() && game.BaseHealth() < hp);
            for (int z = 0; z < 6; ++z)
                if (z != 2) l.grid.SetTile({3,z}, {TileKind::Obstacle,0});
            RouteField routes(l.grid, TileCoord{11,2}, {}, std::nullopt, l.config.portals);
            CHECK(!routes.ReachesGoal({0,2}) && !routes.Next({3,2}));
            if (type == T::E10) CHECK(!game.TrySetLevel(l));
        }
    }

    static void Airdrop() {
        auto l = Level();
        auto& g = l.config.waves[0].groups[0];
        g.spawnType = SpawnSourceType::Airdrop;
        g.dropCell = {4,2};
        g.moveActivationTime = 100;
        l.config.breachableRocks = {{{4,2},6}};
        Game game;
        CHECK(!game.TrySetLevel(l));
        bool rejected = false;
        try { ParseLevelJson(SerializeLevelJson(l), LevelId::Custom); }
        catch (const std::exception&) { rejected = true; }
        CHECK(rejected);
        l.config.breachableRocks.clear();
        l.grid.SetTile({4,1}, {TileKind::Fence,0});
        game.SetLevel(l);
        game.StartWave();
        game.Update(dt);
        CHECK(game.Enemies()[0].IsAirdropping());
        CHECK(game.PlaceBox({4,2}) == Game::Placement::Allowed);
        game.Update(1);
        CHECK(!game.Enemies()[0].IsAirdropping());
        CHECK(game.Grid().WorldToCell(game.Enemies()[0].position) == TileCoord{3,2});
    }
};

int main() {
    EnemyMechanicsTest::DeploymentAndSweep();
    EnemyMechanicsTest::Pillar();
    EnemyMechanicsTest::Portal();
    EnemyMechanicsTest::Airdrop();
}
