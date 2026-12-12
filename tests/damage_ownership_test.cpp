#include "Game.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "ownership:%d %s\n", __LINE__, #expr); std::exit(1); } } while (false)

struct DamageOwnershipTest {
    static constexpr float dt = 1.0F / 60;
    static constexpr TileCoord high{2,1};
    static constexpr TileCoord low{2,2};

    static LevelData Level() {
        LevelData level{LevelConfig{}, MapGrid{12, 6, 1.0F}};
        level.config.initialCost = 99;
        level.config.groundSpawns = {{0,2}};
        level.config.goals = {{11,2}};
        level.config.waves.resize(1);
        level.config.waves.front().groups.resize(1);
        level.config.waves.front().groups.front().count = 16;
        for (int z = 0; z < 6; ++z)
            for (int x = 0; x < 12; ++x) level.grid.SetTile({x,z}, {TileKind::Path, 0});
        level.grid.SetTile(high, {TileKind::Build, 0.9F});
        return level;
    }

    static Game Fixture() {
        Game g;
        g.SetLevel(Level());
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        g.StartWave();
        CheckedPush(g.m_enemies, {1, g.Grid().CellCenter({3,2}), TileCoord{4,2}});
        return g;
    }

    static td::EntityId Deploy(Game& g, td::TowerClass cls = td::TowerClass::Sniper) {
        CHECK(g.PlaceTowerM1(high, cls, Facing::South) == Game::Placement::Allowed);
        const auto id = g.Towers().back().combat.id;
        CHECK(id > UINT32_MAX);
        return id;
    }

    static void Lifecycle() {
        auto g = Fixture();
        auto other = Fixture();
        const auto original = Deploy(g);
        CHECK(Deploy(other) == original);
        auto& tower = g.m_towers.front();
        tower.combat.skillActive = true;
        tower.combat.activeSkillMode = td::TowerMode::Sniper_Fan;
        g.ResolveTowerAttackM1(tower);
        CHECK(g.Projectiles().size() == 1);
        const auto shot = g.Projectiles().front();
        CHECK(shot.damageOwnerId == original && shot.originPos == g.TowerBase(high));
        CHECK(shot.attackMode == td::TowerMode::Sniper_Fan && shot.skillShot && shot.onHitStunSec > 0);
        tower.combat.skillActive = false;
        tower.combat.mode = td::TowerMode::Sniper_Pierce;
        CHECK(g.RetreatTower(high));
        const auto replacement = Deploy(g, td::TowerClass::Caster);
        CHECK(replacement != original && g.Projectiles().front().attackMode == shot.attackMode);
        auto& target = g.m_enemies.front();
        target.health = 1;
        target.position = g.Grid().CellCenter({10,2});
        target.bountyOwnerId = replacement;
        target.bountyRemaining = 2;
        for (int i = 0; i < 90; ++i) g.MoveProjectiles(dt);
        CHECK(g.Deaths().size() == 1 && g.Enemies().empty() && g.Projectiles().empty());
        CHECK(g.Deaths().front().killerId == original && g.Deaths().front().bountyOwnerId == replacement);
        CHECK(g.Deaths().front().generation == g.LevelGeneration());
        auto bad = Level();
        bad.config.waves.front().groups.front().count = 17000;
        const auto epoch = g.LevelGeneration();
        CHECK(!g.TrySetLevel(bad) && g.LevelGeneration() == epoch && g.Towers().front().combat.id == replacement);
        g.Reset();
        CHECK(g.Deaths().empty() && g.LevelGeneration() > epoch);
        const auto afterReset = Deploy(g);
        CHECK(afterReset > replacement);
        g.SetLevel(Level());
        CHECK(Deploy(g) > afterReset);
        CheckedPush(g.m_enemies, {1, shot.position, std::nullopt});
        CheckedPush(g.m_projectiles, shot);
        g.MoveProjectiles(dt);
        CHECK(g.Projectiles().empty() && g.Enemies().front().health == Game::kEnemyHealth);
        g.m_generation = std::numeric_limits<std::uint32_t>::max();
        bool rejected = false;
        try { g.Reset(); } catch (const std::overflow_error&) { rejected = true; }
        CHECK(rejected && g.Towers().size() == 1);
    }

    static void InvalidTargets() {
        for (bool stasis : {false, true}) {
            auto g = Fixture();
            const auto owner = Deploy(g, td::TowerClass::Caster);
            g.ResolveTowerAttackM1(g.m_towers.front());
            CHECK(!g.Projectiles().empty() && g.Projectiles().front().damageOwnerId == owner);
            CHECK(g.Projectiles().front().originPos == g.TowerBase(high));
            g.m_enemies.front().inStasis = stasis;
            if (!stasis) g.m_enemies.front().health = 0;
            CheckedPush(g.m_enemies, {2, g.Enemies().front().position, std::nullopt});
            g.MoveProjectiles(dt);
            CHECK(g.Projectiles().empty() && !g.Enemies().back().lastDamageOwnerId);
            CHECK(!stasis || g.Enemies().front().health == Game::kEnemyHealth);
        }
    }

    static void Boarding() {
        auto g = Fixture();
        Deploy(g);
        g.ResolveTowerAttackM1(g.m_towers.front());
        CHECK(g.Projectiles().size() == 1);
        auto& target = g.m_enemies.front();
        target.transportable = true;
        CheckedPush(g.m_enemies, {2, target.position, TileCoord{4,2}});
        auto& carrier = g.m_enemies.back();
        carrier.carrierCapacity = 4;
        g.UpdateCarrierBoarding(carrier);
        CHECK(target.inStasis && g.Projectiles().empty());
        g.UnloadCarrierPassengers(carrier);
        CHECK(!target.inStasis && g.Projectiles().empty());
    }

    static void CarrierFall() {
        auto g = Fixture();
        const auto owner = Deploy(g);
        auto& passenger = g.m_enemies.front();
        passenger.transportable = true;
        CheckedPush(g.m_enemies, {2, passenger.position, TileCoord{4,2}});
        auto& carrier = g.m_enemies.back();
        carrier.carrierCapacity = 4;
        g.UpdateCarrierBoarding(carrier);
        CHECK(passenger.inStasis);
        g.m_grid.SetTile({4,2}, {TileKind::Pit, -0.5F});
        CHECK(g.TryDisplaceEnemy(carrier.id, {1,0}, owner) == Game::Displacement::Moved);
        for (int i = 0; i < 10; ++i) g.MoveEnemies(dt);
        CHECK(g.Enemies().empty() && g.Kills() == 2 && g.Deaths().size() == 2);
        CHECK(g.Deaths()[0].enemyId != g.Deaths()[1].enemyId);
        for (const auto& death : g.Deaths())
            CHECK(death.killerId == owner && death.cause == Game::DamageCause::VoidKill);
    }

    static void Splash() {
        auto g = Fixture();
        CHECK(g.PlaceTower({high, TowerPreset::Fan, Facing::South}) == Game::Placement::Allowed);
        const auto& tower = g.Towers().front();
        const auto owner = tower.combat.id;
        const auto origin = g.TowerBase(high);
        auto& primary = g.m_enemies.front();
        primary.position = g.Grid().CellCenter(low);
        auto secondary = primary;
        secondary.id = 2;
        secondary.position.y += 0.8F;
        CheckedPush(g.m_enemies, secondary);
        for (auto& enemy : g.m_enemies) {
            enemy.auraDeflectActive = true;
            enemy.auraDeflectReduction = 0.5F;
            enemy.auraDeflectDistance = 1.1F;
        }
        g.Launch(tower, {primary.position, 1, tower.placement, 12, std::nullopt});
        CHECK(g.Projectiles().front().originPos == origin && g.Projectiles().front().splashRadius > 0);
        CHECK(g.RetreatTower(high));
        for (int i = 0; i < 5; ++i) g.MoveProjectiles(dt);
        CHECK(g.Projectiles().empty());
        CHECK(primary.health == Game::kEnemyHealth - 6 && g.Enemies().back().health == Game::kEnemyHealth - 6);
        CHECK(primary.lastDamageOwnerId == owner && g.Enemies().back().lastDamageOwnerId == owner);
    }

    static void Stampede() {
        auto g = Fixture();
        CHECK(g.PlaceTowerM1(low, td::TowerClass::Vanguard, Facing::East) == Game::Placement::Allowed);
        const auto owner = g.Towers().front().combat.id;
        g.ResolveTowerSkillM1(g.m_towers.front());
        CHECK(g.m_stampedes.size() == 4 && g.m_stampedes.front().ownerId == owner);
        const auto sid = g.m_stampedes.front().sid;
        CHECK(g.RetreatTower(low));
        for (int i = 0; i < 120; ++i) g.UpdateTowersM1(dt);
        const auto& e = g.Enemies().front();
        CHECK(e.lastDamageOwnerId == owner && e.bountyOwnerId == owner);
        CHECK(e.lastStampedeId == sid && e.stampedeHits == 1 && g.m_stampedes.empty());
    }

    static void Replacements() {
        auto g = Fixture();
        td::EntityId previous = 0;
        for (int i = 0; i < 12; ++i) {
            CHECK(g.PlaceTower({low, TowerPreset::Line, Facing::East}) == Game::Placement::Allowed);
            const auto& tower = g.m_towers.front();
            CHECK(tower.combat.id > previous);
            previous = tower.combat.id;
            g.FireTowers(dt);
            CHECK(g.Projectiles().size() == static_cast<std::size_t>(i + 1));
            CHECK(g.Projectiles().back().damageOwnerId == previous);
            CHECK(g.RemoveTowerAt(low));
        }
        CHECK(g.Projectiles().size() <= g.CombatCapacity().maxProjectiles);
        for (int i = 0; i < 600; ++i) g.MoveProjectiles(dt);
        CHECK(g.Projectiles().empty() && !g.ProjectileTimeouts());
    }
};

int main() {
    DamageOwnershipTest::Lifecycle();
    DamageOwnershipTest::InvalidTargets();
    DamageOwnershipTest::Boarding();
    DamageOwnershipTest::CarrierFall();
    DamageOwnershipTest::Splash();
    DamageOwnershipTest::Stampede();
    DamageOwnershipTest::Replacements();
}
