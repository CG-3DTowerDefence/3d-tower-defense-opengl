#include "Game.h"
#include "LevelJson.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "mechanics:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

struct EnemyMechanicsTest {
    static constexpr float dt = 1.0F / 60;
    static constexpr TileCoord stone{4, 2};
    static LevelData Level() {
        LevelData level{LevelConfig{}, MapGrid{12, 6, 1.0F}};
        auto& cfg = level.config;
        cfg.initialCost = 99;
        cfg.groundSpawns = {{0, 2}};
        cfg.goals = {{11, 2}};
        cfg.enemyTemplates.resize(2);
        cfg.waves.resize(1);
        cfg.waves.front().groups.resize(1);
        cfg.waves.front().groups.front().count = 8;
        for (int z = 0; z < 6; ++z)
            for (int x = 0; x < 12; ++x)
                level.grid.SetTile({x,z}, {TileKind::Path, 0, true});
        level.grid.SetTile({0,2}, {TileKind::Start, 0});
        level.grid.SetTile({11,2}, {TileKind::Goal, 0});
        return level;
    }

    static void Targeting() {
        Game g;
        g.SetLevel(Level());
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        CHECK(g.PlaceTowerM1({2,2}, td::TowerClass::Specialist, Facing::East) == Game::Placement::Allowed);
        auto& tower = g.m_towers.front();
        CheckedPush(g.m_enemies, {1, g.Grid().CellCenter({3,2}), TileCoord{4,2}});
        auto& e = g.m_enemies.front();
        e.intrinsicStealth = e.resonantMarked = true;
        e.health = 100;
        for (int i = 0; i < 8; ++i) {
            tower.cls = tower.combat.cls = static_cast<td::TowerClass>(i);
            tower.combat.skillActive = tower.cls == td::TowerClass::Guard;
            tower.combat.mode = td::EffectiveTowerMode(tower.cls, {});
            CHECK(!g.HasValidTargetM1(tower));
            if (tower.cls == td::TowerClass::Medic) {
                --tower.health;
                CHECK(g.HasValidTargetM1(tower));
                ++tower.health;
            } else {
                e.intrinsicStealth = false;
                CHECK(g.HasValidTargetM1(tower));
                e.intrinsicStealth = true;
            }
            CHECK(!g.HasValidTargetM1(tower));
        }
        e.blockedBy = TileCoord{2,2};
        CHECK(e.CanAcquireEnemy());
        g.ReleaseBlocks({2,2});
        e.auraStealth = true;
        g.RefreshEnemyAuras();
        CHECK(!e.auraStealth && e.IsStealthed());
        for (int w = 0; w <= 5; ++w) {
            e.baseWeight = w;
            CHECK(g.SetEnemyWeightReduction(1, 0) && g.EffectiveWeight(e) == w);
            CHECK(g.SetEnemyWeightReduction(1, 99) && g.EffectiveWeight(e) == (w == 2 ? 1 : w));
        }
        g.StartWave();
        e.baseWeight = 0;
        CHECK(g.TryDisplaceEnemy(e.id, {1,0}) == Game::Displacement::Moved);
        e.forced.reset();
        CheckedPush(g.m_enemies, {2, g.Grid().CellCenter({4,2}), TileCoord{5,2}});
        auto& visible = g.m_enemies.back();
        visible.health = 100;
        tower.cls = td::TowerClass::Sniper;
        for (auto mode : {td::TowerMode::Sniper_Precision, td::TowerMode::Sniper_Fan}) {
            tower.combat.mode = mode;
            g.ResolveTowerAttackM1(tower);
            CHECK(g.Projectiles().size() == 1 && g.Projectiles().front().targetId == 2);
            g.m_projectiles.clear();
        }
        tower.combat.mode = td::TowerMode::Sniper_Pierce;
        CHECK(g.HasValidTargetM1(tower));
        g.ResolveTowerAttackM1(tower);
        CHECK(e.health < 100 && visible.health < 100);
        tower.cls = td::TowerClass::Caster;
        tower.combat.mode = td::TowerMode::Caster_Disperse;
        const int before = e.health;
        g.ResolveTowerSkillM1(tower);
        g.ResolveTowerAttackM1(tower);
        CHECK(e.health == before);
        for (const auto& shot : g.Projectiles()) CHECK(shot.targetId == 2);
    }

    static void Splits() {
        auto level = Level();
        auto& parent = level.config.enemyTemplates[0];
        parent.deathrattle = DeathrattleKind::Split;
        parent.splitCount = 16;
        parent.splitTemplateIndex = 1;
        auto& child = level.config.enemyTemplates[1];
        child.deathrattle = DeathrattleKind::Split;
        child.carrierCapacity = 4;
        child.hitCountHp = 7;
        child.intrinsicStealth = child.canBreachObstacles = true;
        child.attackRange = 4;
        child.baseWeight = 0;
        Game g;
        g.SetLevel(level);
        CHECK(g.CombatCapacity().maxEnemies == 136 && g.CombatCapacity().carrierSlots == 512);
        CheckedPush(g.m_pendingSplits, {g.Grid().CellCenter({2,2}), 0, 16, 1});
        g.SpawnDeathBursts();
        CHECK(g.Enemies().size() == 16);
        for (auto& e : g.m_enemies) {
            CHECK(e.carrierCapacity == 4 && e.remainingHits == 7 && e.baseWeight == 0);
            CHECK(e.IsStealthed() && e.canBreachObstacles && e.attackRange == 4);
            CHECK(e.templateIndex == 1 && e.deathrattle == DeathrattleKind::None);
            g.QueueDeathBurst(e);
        }
        CHECK(g.m_pendingSplits.empty());
        parent.splitTemplateIndex = 2;
        CHECK(!g.TrySetLevel(level) && g.Enemies().size() == 16);
        parent.splitTemplateIndex = 1;
        child.isFlying = true;
        parent.splitCount = 0;
        g.SetLevel(level);
        CHECK(g.CombatCapacity().maxEnemies == 32);
        CheckedPush(g.m_pendingSplits, {g.Grid().CellCenter({2,2}), 0, 3, 1});
        g.SpawnDeathBursts();
        CHECK(g.Enemies().size() == 3 && g.Enemies()[0].isFlying && g.Enemies()[0].pitImmune);
    }

    static void Obstacles() {
        auto level = Level();
        auto& cfg = level.config;
        CHECK(SerializeLevelJson(level).find("breachableRocks") == std::string::npos);
        cfg.breachableRocks.push_back({stone});
        cfg.waves.resize(2);
        auto& trigger = cfg.waves[1].trigger;
        trigger.type = WaveTriggerType::ObstacleDestroyed;
        trigger.obstacleCell = stone;
        cfg.waves[1].groups.resize(1);
        const auto copy = ParseLevelJson(SerializeLevelJson(level), cfg.id);
        CHECK(copy.config.breachableRocks.size() == 1 && copy.config.breachableRocks.front().maxHp == 6);
        Game g;
        g.SetLevel(copy);
        CHECK(g.CheckBoxPlacement(stone) == Game::Placement::Occupied);
        CHECK(g.CheckPlacement(stone, TowerPreset::Line) == Game::Placement::Occupied);
        CHECK(!g.WalkableForRecovery(stone, std::nullopt));
        CHECK(!g.Routes().ReachesGoal(stone) && g.m_breachRoutes.ReachesGoal(stone));
        Game::Enemy hammer{1, g.Grid().CellCenter({3,2}), stone};
        hammer.canBreachObstacles = true;
        hammer.customAttack = 3;
        hammer.targetGoalIndex = 0;
        CHECK(g.NextEnemyStep(hammer, {3,2}, false) == stone);
        Game::Pillar falling{{2,2}};
        falling.fallStep = TileCoord{1,0};
        g.FinishCollapse(falling);
        CHECK(!g.HasRock(stone) && g.HasBreachableRock(stone));
        g.m_waveRuntimes.front().started = true;
        const auto fired = [&] { return g.PreviousWaveSatisfiesTrigger(1, trigger.type); };
        CHECK(!fired() && g.TryBreachObstacle(hammer, 1));
        CHECK(!fired() && g.FindBreachableRock(stone)->health == 3);
        CHECK(g.TryBreachObstacle(hammer, 1) && fired() && !g.HasBreachableRock(stone));
        CHECK(g.Routes().ReachesGoal(stone));
        CHECK(g.CheckPlacement(stone, TowerPreset::Line) == Game::Placement::Allowed);
        CHECK(g.CheckBoxPlacement(stone) == Game::Placement::Allowed);
        g.Reset();
        CHECK(!g.m_obstacleDestroyed[g.CellIndex(stone)] && g.FindBreachableRock(stone)->health == 6);
        cfg.breachableRocks.push_back({stone});
        CHECK(!g.TrySetLevel(level));
        cfg.breachableRocks.clear();
        CHECK(!g.TrySetLevel(level));
        trigger.maxWaitSeconds = 5;
        cfg.waves.front().trigger = trigger;
        CHECK(!g.TrySetLevel(level));
        cfg.waves.front().trigger = {};
        CHECK(g.TrySetLevel(level));
        g.m_waveRuntimes.front().started = true;
        CHECK(g.PlaceBox(stone) == Game::Placement::Allowed);
        CHECK(g.RetreatBox(stone) && !fired());
        CHECK(g.PlaceBox(stone) == Game::Placement::Allowed);
        hammer.movementTarget = g.NextEnemyStep(hammer, {3,2}, false);
        CHECK(hammer.movementTarget == stone && g.TryBreachObstacle(hammer, 1));
        CHECK(fired() && !g.HasBox(stone));
        level.grid.SetTile(stone, {TileKind::Obstacle, 0});
        CHECK(!g.TrySetLevel(level));
        cfg.pillarCells.push_back(stone);
        g.SetLevel(level);
        g.m_waveRuntimes.front().started = true;
        hammer.movementTarget = stone;
        CHECK(!g.TryBreachObstacle(hammer, 2) && !g.m_breachRoutes.ReachesGoal(stone));
        auto& pillar = g.m_pillars.front();
        CHECK(pillar.health == Game::kPillarHealth);
        pillar.health = 0;
        CHECK(!fired());
        pillar.fallStep = TileCoord{1,0};
        g.UpdatePillars(dt);
        CHECK(!fired());
        g.UpdatePillars(Game::kPillarFallSeconds);
        CHECK(fired() && !g.FindPillar(stone));
        CHECK(g.HasRock({6,2}) && !g.m_breachRoutes.ReachesGoal({6,2}));
        g.Reset();
        CHECK(g.FindPillar(stone)->health == Game::kPillarHealth && g.Rocks().empty());
    }

    static void WallAndSplash() {
        auto level = Level();
        level.config.breachableRocks.push_back({stone});
        Game g;
        g.SetLevel(level);
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        CHECK(g.PlaceTowerM1(stone, td::TowerClass::Guard, Facing::East) == Game::Placement::Occupied);
        CHECK(g.PlaceTowerM1({1,2}, td::TowerClass::Specialist, Facing::East) == Game::Placement::Allowed);
        CheckedPush(g.m_enemies, {1, g.Grid().CellCenter({2,2}), TileCoord{3,2}});
        auto& e = g.m_enemies.front();
        e.health = 100;
        g.ResolveTowerAttackM1(g.m_towers.front(), true);
        CHECK(e.forced && e.forced->destination == TileCoord{3,2} && e.stunnedRemaining == 1);
        CHECK(g.FindBreachableRock(stone)->health == 6);
        e.forced.reset();
        e.position = g.Grid().CellCenter({5,2});
        Game::Tower puller{{{3,2}, TowerPreset::Line, Facing::East}};
        puller.cls = td::TowerClass::Specialist;
        puller.combat.mode = td::TowerMode::Specialist_Pull;
        g.ResolveTowerAttackM1(puller);
        CHECK(!e.forced);
        e.position.y = g.TowerBase({1,2}).y + 0.75F;
        const auto hp = g.Towers().front().health;
        g.MeleeSplashTowers(e, {2,2}, 1);
        CHECK(g.Towers().front().health == hp - 1);
        e.position.y += 0.001F;
        g.MeleeSplashTowers(e, {2,2}, 1);
        CHECK(g.Towers().front().health == hp - 1);
    }

    static void Detour() {
        auto level = Level();
        auto& cfg = level.config;
        auto& group = cfg.waves.front().groups.front();
        group.count = 1;
        group.unloadCell = {5,4};
        group.targetGoalIndex = 0;
        group.pathMode = SpawnPathMode::Waypoints;
        group.waypoints.push_back({{2,2}, 0});
        cfg.enemyTemplates.front().carrierCapacity = 4;
        Game g;
        g.SetLevel(level);
        CHECK(g.CheckBoxPlacement(group.unloadCell) == Game::Placement::RouteBlocked);
        g.StartWave();
        bool unloaded = false;
        for (int i = 0; i < 600; ++i) {
            g.Update(dt);
            if (g.Enemies().empty()) break;
            const auto& e = g.Enemies().front();
            if (e.unloaded) {
                CHECK(g.Grid().WorldToCell(e.position) == group.unloadCell);
                unloaded = true;
                break;
            }
        }
        CHECK(unloaded);
    }

    static void Cargo(bool passengerFirst) {
        Game g;
        auto level = Level();
        auto& group = level.config.waves.front().groups.front();
        group.offsetSeconds = 100;
        group.unloadCell = {4,4};
        level.config.enemyTemplates.front().carrierCapacity = 4;
        CHECK(g.TrySetLevel(level));
        level.grid.SetTile({4,4}, {TileKind::Void, 0});
        CHECK(!g.TrySetLevel(level));
        level.grid.SetTile({4,4}, {TileKind::Path, 0});
        for (int x = 0; x < 12; ++x) level.grid.SetTile({x,3}, {TileKind::Obstacle, 0});
        CHECK(!g.TrySetLevel(level));
        g.StartWave();
        const auto pos = g.Grid().CellCenter({2,2});
        CheckedPush(g.m_enemies, {1, pos, TileCoord{3,2}});
        CheckedPush(g.m_enemies, {2, pos, TileCoord{3,2}});
        auto& truck = g.m_enemies[passengerFirst ? 1 : 0];
        auto& cargo = g.m_enemies[passengerFirst ? 0 : 1];
        truck.carrierCapacity = 4;
        truck.unloadCell = group.unloadCell;
        truck.moveActivationTime = 100;
        cargo.transportable = true;
        cargo.hitFlashRemaining = cargo.bountyRemaining = cargo.freezeRemaining = 2;
        cargo.prayer.remainingTime = cargo.rangedCooldown = cargo.slowedRemaining = 2;
        cargo.selfBleedPctPerSec = 1;
        cargo.ageSeconds = 1;
        cargo.wallSlam.lastSlamStunTime = 0;
        cargo.recallLimiter.RecordRecall(0);
        CHECK(cargo.freezeLimiter.RequestFreezeDuration(0, 1.2F, false) == 1.2F);
        g.UpdateCarrierBoarding(truck);
        CHECK(cargo.inStasis && truck.passengerCount == 1);
        truck.position = g.Grid().CellCenter({7,2});
        CHECK(!g.EnemyOverlaps({2,2}, Game::kBoxHalfWidth));
        Game::Pillar pillar{{0,2}};
        pillar.fallStep = TileCoord{1,0};
        g.FinishCollapse(pillar);
        CHECK(g.Enemies().size() == 2);
        for (int i = 0; i < 420; ++i) g.Update(dt);
        CHECK(cargo.inStasis && cargo.ageSeconds == 1 && cargo.selfBleedAccum == 0);
        CHECK(cargo.bountyRemaining == 2 && cargo.hitFlashRemaining == 2 && cargo.freezeRemaining == 2);
        CHECK(cargo.rangedCooldown == 2 && cargo.slowedRemaining == 2 && cargo.prayer.remainingTime == 2);
        truck.position = g.Grid().CellCenter(truck.unloadCell);
        g.Update(dt);
        CHECK(!cargo.inStasis && cargo.teleportGeneration == 1 && cargo.ageSeconds == 1);
        CHECK(cargo.freezeRemaining == 2 && cargo.bountyRemaining == 2 && cargo.accumulatedStasisTicks == 420);
        const float now = static_cast<float>(cargo.ActiveWaveTime(g.m_waveClock));
        CHECK(!cargo.wallSlam.TryTriggerSlamStun(now) && !cargo.recallLimiter.CanRecall(now));
        CHECK(cargo.freezeLimiter.RequestFreezeDuration(static_cast<double>(cargo.ActiveTick(g.LogicTick())) * Game::kLogicStepSeconds, 0.6F, false) == 0);
        g.Update(dt);
        CHECK(cargo.freezeRemaining < 2 && cargo.bountyRemaining < 2 && cargo.ageSeconds > 1);
    }

    static void VisualEvents2D2() {
        static_assert(sizeof(Game::Enemy) == 736, "Game::Enemy size contract must remain 736 B");
        auto level = Level();
        level.grid.SetTile({5, 2}, {TileKind::Path, 0.0F, false, TileEffect::Originium});
        level.grid.SetTile({6, 3}, {TileKind::Pit, -0.5F});
        level.config.breachableRocks.push_back({{4, 2}, 4});
        level.config.pillarCells.push_back({8, 2});
        level.config.enemyTemplates[0].deathrattle = DeathrattleKind::Split;
        level.config.enemyTemplates[0].splitCount = 2;
        level.config.enemyTemplates[1].carrierCapacity = 2;
        level.config.waves.front().groups.front().offsetSeconds = 100.0F;

        Game g;
        CHECK(g.TrySetLevel(level));
        CHECK(g.BreachableRocks().size() == 1 && g.BreachableRocks().front().health == 4);
        g.SetTowerRuleset(Game::TowerRuleset::Classes8);
        CHECK(g.PlaceTowerM1({2, 2}, td::TowerClass::Defender, Facing::East) == Game::Placement::Allowed);
        CHECK(g.PlaceTowerM1({2, 1}, td::TowerClass::Defender, Facing::East) == Game::Placement::Allowed);
        g.StartWave();

        const auto hasEvent = [&](td::CombatVfxKind kind, int slotFilter = -1) {
            for (const auto& ev : g.GetCombatVisualEvents()) {
                if (ev.durationSec > 0.0F && ev.kind == kind &&
                    (slotFilter < 0 || static_cast<int>(ev.slotIndex) == slotFilter)) {
                    return true;
                }
            }
            return false;
        };

        // 1. E6 refraction shatter + E5 execute interrupt + E11 3D deflect + E8 overload burst
        CheckedPush(g.m_enemies, {101, g.Grid().CellCenter({3, 2}), TileCoord{4, 2}});
        auto& e = g.m_enemies.back();
        e.health = 50;
        e.customMaxHp = 50;
        e.refractionResistBonus = 70;
        e.executeChargeSeconds = 2.0F;
        e.executeDamage = 5;
        e.executeTargetCell = TileCoord{2, 2};
        e.executeTargetId = g.Towers().front().combat.id;
        e.auraDeflectActive = true;
        e.auraDeflectDistance = 2.0F;
        e.auraDeflectReduction = 0.75F;
        e.overloadWarmupSeconds = 0.10F;
        CHECK(g.ApplyDamage(101, {0, g.Grid().CellCenter({9, 2}), 10.0F, DamageType::Physical, Game::DamageCause::DirectAttack, true}));
        CHECK(hasEvent(td::CombatVfxKind::EnemyDeflectTrigger));
        CHECK(g.SetEnemySilenced(101, true));
        CHECK(hasEvent(td::CombatVfxKind::EnemyRefractionShatter));
        CHECK(hasEvent(td::CombatVfxKind::EnemyExecuteInterrupt));
        for (int i = 0; i < 12; ++i) g.UpdateEnemyAbilities(g.m_enemies.back(), dt);
        CHECK(hasEvent(td::CombatVfxKind::EnemyOverloadBurst));

        // 2. E5 execute completion + E4 opening strike + E7 orthogonal melee splash + B4/E3 ranged shot
        g.m_enemies.clear();
        CheckedPush(g.m_enemies, {102, g.Grid().CellCenter({2, 2}), TileCoord{3, 2}});
        auto& e5 = g.m_enemies.back();
        e5.health = 30;
        e5.customMaxHp = 30;
        e5.executeChargeSeconds = 0.05F;
        e5.executeDamage = 2;
        e5.executeTargetCell = TileCoord{2, 2};
        e5.executeTargetId = g.Towers().front().combat.id;
        e5.openingStrikeMultiplier = 2.0F;
        e5.openingStrikeAvailable = true;
        e5.meleeSplashOrthogonal = true;
        e5.meleeSplashMaxDeltaY = 1.0F;
        e5.attackRange = 5.0F;
        e5.attackInterval = 3.0F;
        e5.rangedCooldown = 0.0F;
        g.UpdateEnemyAbilities(e5, 0.10F);
        CHECK(hasEvent(td::CombatVfxKind::EnemyExecuteStrike));
        g.AdvanceBlocking(e5, {2, 2}, 1.05F);
        CHECK(hasEvent(td::CombatVfxKind::EnemyOpeningStrike));
        CHECK(hasEvent(td::CombatVfxKind::EnemyMeleeSplash));
        e5.blockedBy.reset();
        g.MoveEnemies(dt);
        CHECK(hasEvent(td::CombatVfxKind::EnemyRangedShot));

        // 3. E1_Explode + TowerBurnTick + EnemyOriginiumTick + Normal & FrozenShatter & VoidSwallow deaths
        g.m_enemies.clear();
        CheckedPush(g.m_enemies, {103, g.Grid().CellCenter({2, 2}), TileCoord{3, 2}});
        auto& bomber = g.m_enemies.back();
        bomber.health = 1;
        bomber.customMaxHp = 10;
        bomber.deathrattle = DeathrattleKind::Explode;
        bomber.explodeRadius = 2.0F;
        bomber.explodeDamage = 1;
        bomber.burnDps = 2.0F;
        bomber.burnDuration = 2.0F;
        bomber.freezeRemaining = 1.0F;
        CHECK(g.ApplyDamage(103, 5));
        g.MoveProjectiles(dt);
        CHECK(hasEvent(td::CombatVfxKind::EnemyDeath, 1));
        CHECK(hasEvent(td::CombatVfxKind::EnemyExplodeBurst));
        for (int i = 0; i < 45; ++i) g.UpdateTowerEffects(dt);
        CHECK(hasEvent(td::CombatVfxKind::TowerBurnTick));

        CheckedPush(g.m_enemies, {104, g.Grid().CellCenter({5, 2}), TileCoord{6, 2}});
        auto& orig = g.m_enemies.back();
        orig.health = 5;
        orig.customMaxHp = 5;
        g.AdvanceEnemyFloor(orig, TileEffect::Originium, 0.35F);
        CHECK(hasEvent(td::CombatVfxKind::EnemyOriginiumTick));
        orig.deathrattle = DeathrattleKind::Split;
        orig.splitCount = 2;
        CHECK(g.ApplyDamage(104, 10));
        g.MoveProjectiles(dt);
        CHECK(hasEvent(td::CombatVfxKind::EnemyDeath, 0));
        CHECK(hasEvent(td::CombatVfxKind::EnemySplitBurst));

        CheckedPush(g.m_enemies, {105, g.Grid().CellCenter({6, 2}), TileCoord{7, 2}});
        auto& faller = g.m_enemies.back();
        faller.health = 5;
        faller.forced = Game::ForcedMotion{{6, 2}, {6, 3}, faller.position, g.Grid().CellCenter({6, 3}), 0.01F, 0.0F, true};
        g.MoveEnemies(0.05F);
        CHECK(hasEvent(td::CombatVfxKind::EnemyDeath, 2));

        // 4. BreachableRock ObstacleHit & ObstacleBreak + Pillar ObstacleHit & ObstacleBreak & PillarCrush death
        g.m_enemies.clear();
        CheckedPush(g.m_enemies, {106, g.Grid().CellCenter({3, 2}), TileCoord{4, 2}});
        auto& breacher = g.m_enemies.back();
        breacher.canBreachObstacles = true;
        breacher.customAttack = 2;
        g.TryBreachObstacle(breacher, 1.05F);
        CHECK(g.BreachableRocks().front().health == 2);
        CHECK(hasEvent(td::CombatVfxKind::ObstacleHit, 1));
        g.TryBreachObstacle(breacher, 1.05F);
        CHECK(g.BreachableRocks().front().health == 0);
        CHECK(hasEvent(td::CombatVfxKind::ObstacleBreak, 1));

        Game::Projectile pShot{};
        pShot.source.cell = {7, 2};
        pShot.source.facing = Facing::East;
        pShot.originPos = g.Grid().CellCenter({7, 2});
        pShot.damage = 6;
        g.HitPillar({8, 2}, pShot);
        CHECK(hasEvent(td::CombatVfxKind::ObstacleHit, 0));
        g.HitPillar({8, 2}, pShot);
        CheckedPush(g.m_enemies, {107, g.Grid().CellCenter({9, 2}), TileCoord{10, 2}});
        g.FinishCollapse(g.m_pillars.front());
        CHECK(hasEvent(td::CombatVfxKind::ObstacleBreak, 0));
        CHECK(hasEvent(td::CombatVfxKind::EnemyDeath, 3));

        // 5. E10 Carrier unload visual event
        g.m_enemies.clear();
        CheckedPush(g.m_enemies, {108, g.Grid().CellCenter({2, 2}), TileCoord{3, 2}});
        CheckedPush(g.m_enemies, {109, g.Grid().CellCenter({2, 2}), TileCoord{3, 2}});
        g.m_enemies[0].carrierCapacity = 2;
        g.m_enemies[1].transportable = true;
        g.UpdateCarrierBoarding(g.m_enemies[0]);
        g.UnloadCarrierPassengers(g.m_enemies[0]);
        CHECK(hasEvent(td::CombatVfxKind::EnemyCarrierUnload));
    }
};

int main() {
    EnemyMechanicsTest::Targeting();
    EnemyMechanicsTest::Splits();
    EnemyMechanicsTest::Obstacles();
    EnemyMechanicsTest::WallAndSplash();
    EnemyMechanicsTest::Detour();
    EnemyMechanicsTest::Cargo(true);
    EnemyMechanicsTest::Cargo(false);
    EnemyMechanicsTest::VisualEvents2D2();
}
