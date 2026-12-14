// 第五步验收：M3 主动技能（重装回弹 / 辅助凛冬 / 医疗晶幕 / 先锋千骑 / 特种连携）。
#include "Game.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void StepSeconds(Game& game, float seconds, float dt = 1.0F / 60.0F) {
    const int steps = std::max(1, static_cast<int>(std::lround(seconds / dt)));
    for (int i = 0; i < steps; ++i) {
        game.Update(dt);
    }
}

LevelData MakeCorridorLevel(int cols = 14) {
    const MapGrid classic = CreateLevelMap(LevelId::Classic);
    const Tile highSample = classic.At({2, 4});
    const Tile flatSample = classic.At({1, 4});

    LevelData level{GetLevelConfig(LevelId::Classic), MapGrid{cols, 5, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;

    cfg.id = LevelId::Custom;
    cfg.customId = "tower_m3_unit";
    cfg.name = "TowerM3Unit";
    cfg.initialCost = Game::kMaxCost;
    cfg.initialBaseHp = 50;
    cfg.groundSpawns = {{0, 2}};
    cfg.airSpawns = {{0, 2}};
    cfg.goals = {{cols - 1, 2}};
    cfg.entryCell = {0, 2};
    cfg.goalCell = {cols - 1, 2};
    cfg.pillarCells.clear();
    cfg.pillarYawDegrees.clear();
    cfg.resonanceSeeds.clear();
    cfg.springCells = {{{-1, -1}, {-1, -1}}};
    cfg.portals.clear();
    cfg.fungiProps.clear();
    cfg.sceneProps.clear();
    cfg.surfaceDecals.clear();
    cfg.enemyTemplates.clear();
    cfg.spawnEvents.clear();
    cfg.waves.clear();
    cfg.defaultAtmosphere.environment = EnvironmentState::Normal;

    for (int z = 0; z < 5; ++z) {
        for (int x = 0; x < cols; ++x) {
            if (z == 2) {
                if (x == 0) {
                    grid.SetTile({x, z}, {TileKind::Start, 0.0F, false, TileEffect::None});
                } else if (x == cols - 1) {
                    grid.SetTile({x, z}, {TileKind::Goal, 0.0F, false, TileEffect::None});
                } else {
                    grid.SetTile({x, z}, {TileKind::Path, 0.0F, true, TileEffect::None});
                }
            } else if (z == 1) {
                grid.SetTile({x, z}, flatSample);
            } else if (z == 3) {
                grid.SetTile({x, z}, highSample);
            } else {
                grid.SetTile({x, z}, {TileKind::Obstacle, 0.0F, false, TileEffect::None});
            }
        }
    }
    return level;
}

Wave MakeWave(int templateIndex, int count, float interval = 0.2F, float moveActivation = -1.0F) {
    WaveSpawnGroup group;
    group.count = count;
    group.intervalSeconds = interval;
    group.enemyTemplateId = templateIndex;
    group.moveActivationTime = moveActivation;
    Wave wave;
    wave.name = "M3";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.trigger.delaySeconds = 0.0F;
    wave.groups = {group};
    return wave;
}

EnemyTemplate MakeDummy(float maxHp, float speed) {
    EnemyTemplate tpl;
    tpl.maxHp = static_cast<int>(maxHp);
    tpl.moveSpeed = speed;
    tpl.attackDamage = 1;
    return tpl;
}

// ---------------------------------------------------------------------------
// 1. 重装空间回弹 + RecallLimiter + 过传送门清锚
// ---------------------------------------------------------------------------
void TestDefenderRecallAndLimiter() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(2000.0F, 1.0F)};
    level.config.waves = {MakeWave(0, 1, 0.2F, /*moveActivation=*/13.0F)};

    Game game(60);
    game.SetLevel(std::move(level));
    // 重装站在 z=1 平地（不阻挡走廊），禾田按 3×3 逐格铺到走廊 (3,2)
    Expect(game.PlaceTowerM1({3, 1}, td::TowerClass::Defender, Facing::South) ==
           Game::Placement::Allowed, "[M3] defender deploys beside the corridor");

    game.StartWave();
    StepSeconds(game, 13.1F); // 12s 时第 3 次蔓延已覆盖 (3,2)
    Expect(game.HasGoldenTile({3, 2}), "[M3] golden field reaches the corridor");
    game.SetTowerSp({3, 1}, 100.0F);
    Expect(game.ActivateTowerSkillM1({3, 1}), "[M3] defender skill activates");

    std::uint32_t enemyId = 0;
    for (const Game::Enemy& enemy : game.Enemies()) {
        enemyId = enemy.id;
    }
    Expect(enemyId != 0, "[M3] recall target exists");
    if (enemyId == 0) return;
    const std::uint32_t genBefore = game.FindEnemy(enemyId)->teleportGeneration;
    bool anchored = false;
    std::uint32_t recalls = 0;
    std::uint32_t lastGen = genBefore;
    TileCoord recallCell{};
    bool haveRecallCell = false;
    for (int i = 0; i < 900; ++i) {
        game.Update(1.0F / 60.0F);
        const Game::Enemy* enemy = game.FindEnemy(enemyId);
        if (enemy == nullptr) break;
        if (enemy->goldenAnchor.valid) anchored = true;
        if (enemy->teleportGeneration != lastGen) {
            lastGen = enemy->teleportGeneration;
            ++recalls;
            // 回弹落地当下采样：之后敌人会继续往前走
            const auto cell = game.Grid().WorldToCell(enemy->position);
            if (cell) {
                recallCell = *cell;
                haveRecallCell = true;
            }
        }
    }
    Expect(anchored, "[M3] walking over the golden field stamps a recall anchor");
    Expect(recalls == 2, "[M3] the 10s/2-recall budget allows exactly two recalls");
    Expect(std::count_if(game.GetCombatVisualEvents().begin(), game.GetCombatVisualEvents().end(),
        [enemyId](const auto& e) {
            return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::DefenderRecall &&
                   e.targetId == enemyId && glm::distance(e.startPos, e.endPos) > 2.0F;
        }) == 2, "[M3] each real recall publishes its departure and arrival");
    Expect(haveRecallCell && recallCell.z == 2 && recallCell.x >= 3 && recallCell.x <= 4,
           "[M3] the recalled enemy lands back inside the golden field");
    const Game::Enemy* enemy = game.FindEnemy(enemyId);
    Expect(enemy != nullptr && enemy->recallLimiter.lastRecallTime > 0.0F,
           "[M3] recalls are recorded on the limiter");

    // --- 过传送门清锚 ---
    auto level2 = MakeCorridorLevel(14);
    level2.config.portals = {{0, {5, 2}, {9, 2}, Facing::East, Facing::East, {0.2F, 0.8F, 1.0F}}};
    level2.config.enemyTemplates = {MakeDummy(2000.0F, 1.0F)};
    level2.config.waves = {MakeWave(0, 1, 0.2F, 13.0F)};
    Game g2(60);
    g2.SetLevel(std::move(level2));
    Expect(g2.PlaceTowerM1({3, 1}, td::TowerClass::Defender, Facing::South) == Game::Placement::Allowed,
           "[M3] defender deploys for the portal scenario");
    g2.StartWave();
    StepSeconds(g2, 13.1F);
    g2.SetTowerSp({3, 1}, 100.0F);
    g2.ActivateTowerSkillM1({3, 1});
    std::uint32_t id2 = 0;
    for (const Game::Enemy& e : g2.Enemies()) id2 = e.id;
    bool sawAnchor = false;
    bool clearedAfterPortal = false;
    bool portalSeen = false;
    for (int i = 0; i < 900; ++i) {
        g2.Update(1.0F / 60.0F);
        const Game::Enemy* e = g2.FindEnemy(id2);
        if (e == nullptr) break;
        if (e->goldenAnchor.valid) sawAnchor = true;
        if (e->teleportGeneration > 0) {
            portalSeen = true;
            if (!e->goldenAnchor.valid) clearedAfterPortal = true;
        }
    }
    Expect(sawAnchor, "[M3] anchor set before the portal ride");
    Expect(portalSeen, "[M3] the enemy rode the portal");
    Expect(clearedAfterPortal, "[M3] crossing a portal clears the recall anchor");
}

// ---------------------------------------------------------------------------
// 2. 辅助凛冬多源聚合 + 6s/1.2s 防永冻
// ---------------------------------------------------------------------------
void TestSupporterWinterAggregationAndFreezeCap() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(5000.0F, 0.25F)};
    level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};

    Game game(80);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({2, 3}, td::TowerClass::Supporter, Facing::South) == Game::Placement::Allowed,
           "[M3] supporter A deploys");
    Expect(game.PlaceTowerM1({3, 3}, td::TowerClass::Supporter, Facing::South) == Game::Placement::Allowed,
           "[M3] supporter B deploys");
    Expect(game.SwitchTowerModeM1({2, 3}, td::TowerMode::Supporter_Silence), "[M3] A switches to silence");
    Expect(game.SwitchTowerModeM1({3, 3}, td::TowerMode::Supporter_Silence), "[M3] B switches to silence");
    game.StartWave();
    StepSeconds(game, 0.6F); // 0.5s Morphing 完成
    game.SetTowerSp({2, 3}, 100.0F);
    Expect(game.ActivateTowerSkillM1({2, 3}), "[M3] supporter A casts winter");
    StepSeconds(game, 0.6F); // 16f 主脉冲触发后 skillActive 生效
    Expect(game.FindTower({2, 3})->combat.skillActive, "[M3] supporter A skill is active");
    Expect(game.HasActiveWinterSource(), "[M3] an active supporter counts as a winter source");

    std::uint32_t targetId = 0;
    for (const Game::Enemy& enemy : game.Enemies()) targetId = enemy.id;
    Expect(targetId != 0, "[M3] freeze target exists");
    if (targetId == 0) return;

    // B 稍后开大（A 的窗口已经冻结过该敌人）
    StepSeconds(game, 1.8F);
    game.SetTowerSp({3, 3}, 100.0F);
    Expect(game.ActivateTowerSkillM1({3, 3}), "[M3] supporter B casts winter");
    StepSeconds(game, 0.6F);
    Expect(game.HasActiveWinterSource(), "[M3] winter stays active with two sources");

    // 撤退 A：B 仍在，凛冬不断档
    Expect(game.RetreatTower({2, 3}), "[M3] supporter A retreats");
    game.Update(1.0F / 60.0F);
    Expect(game.HasActiveWinterSource(), "[M3] winter survives the retreat while B is still casting");

    // 6s 固定窗累计冻结时长 <= 1.2s（此刻场上只剩 B 一个源）
    float frozenAccum = 0.0F;
    for (int i = 0; i < 360; ++i) {
        game.Update(1.0F / 60.0F);
        const Game::Enemy* enemy = game.FindEnemy(targetId);
        if (enemy != nullptr && enemy->freezeRemaining > 0.0F) {
            frozenAccum += 1.0F / 60.0F;
        }
    }
    Expect(frozenAccum <= 1.2F + 5e-2F,
           "[M3] the 6s/1.2s freeze limiter caps accumulated freeze");

    // B 大招生效 6s 后结束 -> 权重平滑回落
    for (int i = 0; i < 600 && game.HasActiveWinterSource(); ++i) {
        game.Update(1.0F / 60.0F);
    }
    Expect(!game.HasActiveWinterSource(), "[M3] winter ends when every supporter skill expires");
    StepSeconds(game, 0.2F);
    Expect(game.GetSnowSkillWeight() < 1.0F,
           "[M3] the visual snow weight fades instead of snapping to zero");
    game.SetTowerSp({3, 3}, 100.0F);
    Expect(game.ActivateTowerSkillM1({3, 3}), "[M3] supporter can cast again before the level reset");
    StepSeconds(game, 1.0F);
    Expect(game.GetSnowSkillWeight() > 0.0F, "[M3] winter is visible before the level reset");
    game.Reset();
    Expect(game.GetSnowSkillWeight() == 0.0F && !game.HasActiveWinterSource(),
           "[M3] reset clears winter sources and visual weight immediately");
}

// ---------------------------------------------------------------------------
// 3. 医疗：技能打断普攻 / 翡翠晶幕 / 满血纯净化
// ---------------------------------------------------------------------------
void TestMedicInterruptVeilAndPureCleanse() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(500.0F, 0.25F)};
    level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};

    Game game(60);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({3, 3}, td::TowerClass::Medic, Facing::South) == Game::Placement::Allowed,
           "[M3] medic deploys on high ground");
    Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Vanguard, Facing::East) == Game::Placement::Allowed,
           "[M3] ally deploys inside the medic radius");
    game.SetTowerHealth({3, 2}, 5);
    game.StartWave();
    StepSeconds(game, 0.12F); // 普攻第 ~5f，17f 结算尚未到达
    Expect(game.FindTower({3, 3})->combat.state == td::TowerState::Attacking,
           "[M3] medic is mid normal attack");

    game.SetTowerSp({3, 3}, 100.0F);
    Expect(game.ActivateTowerSkillM1({3, 3}), "[M3] medic skill interrupts the normal attack");
    Expect(game.FindTower({3, 3})->combat.state == td::TowerState::SkillStart,
           "[M3] the interrupted attack is replaced by SkillStart");
    Expect(game.FindTower({3, 2})->health == 5,
           "[M3] the cancelled normal attack never resolved its 17f heal");

    StepSeconds(game, 0.42F); // 12f = 0.400s
    Expect(game.FindTower({3, 3})->combat.skillActive, "[M3] medic skill becomes active");
    Expect(game.FindTower({3, 2})->combat.emeraldVeilSec > 1.9F,
           "[M3] the 12f group pulse grants a 2.0s emerald veil to full-HP allies");
    Expect(game.FindTower({3, 2})->health > 5, "[M3] the 12f group pulse also heals");
    Expect(std::any_of(game.GetCombatVisualEvents().begin(), game.GetCombatVisualEvents().end(),
        [&](const auto& e) {
            return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::MedicHealBeam &&
                   e.targetId == game.FindTower({3, 2})->combat.id &&
                   (e.flags & td::CombatVisualEvent::kSkill);
        }), "[M3] the 12f pulse publishes beams for actual treated allies");

    // 满血纯净化：只清负面、不治疗、不产 SP
    game.SetTowerHealth({3, 2}, Game::kTowerHealth);
    Expect(game.SetTowerBurn({3, 2}, 1.0F, 30.0F), "[M3] a 30s burn is applied to the full-HP ally");
    float spBefore = game.FindTower({3, 3})->combat.sp;
    int cleanseFrames = 0;
    while (cleanseFrames < 900 && game.FindTower({3, 3}) != nullptr &&
           game.FindTower({3, 2})->burnRemaining > 0.0F) {
        game.Update(1.0F / 60.0F);
        ++cleanseFrames;
    }
    Expect(game.FindTower({3, 3}) != nullptr && game.FindTower({3, 2})->burnRemaining <= 0.0F,
           "[M3] the medic pure-cleanses a full-HP ally's burn");
    const float spAfter = game.FindTower({3, 3})->combat.sp;
    const float elapsed = static_cast<float>(cleanseFrames) / 60.0F;
    Expect(spAfter <= spBefore + 5.0F * elapsed + 1.0F,
           "[M3] pure cleansing grants no bonus skill points");

    // 阶段一：顺手验通只读快照接口（非空 + 只读）
    {
        std::vector<td::GoldenTileSnapshot> tiles;
        game.CollectGoldenTileSnapshots(tiles);
        Expect(tiles.size() <= game.GoldenTileCount(), "[M3] golden tile snapshot never exceeds the field");
        std::vector<td::PhantomSteedSnapshot> steeds;
        game.CollectPhantomSteedSnapshots(steeds);
        const td::ClassRedeploySnapshot redeploy = game.GetRedeploySnapshotM1(td::TowerClass::Medic);
        Expect(redeploy.deployCost == td::kTowerSpecs[5].deployCost,
               "[M3] redeploy snapshot exposes the contract deploy cost");
        Expect(redeploy.remainingSec >= 0.0F, "[M3] redeploy snapshot is read-only and bounded");
    }
}

// ---------------------------------------------------------------------------
// 4. 先锋千骑：24f 立刻 +3 费，同一技能只踩 1 次
// ---------------------------------------------------------------------------
void TestVanguardStampedeGuaranteeAndSingleHit() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(1000.0F, 0.25F)};
    level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)}; // 敌人原地，等战马扫过

    Game game(40);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({2, 2}, td::TowerClass::Vanguard, Facing::West) == Game::Placement::Allowed,
           "[M3] vanguard deploys on the corridor facing the spawn side");
    game.StartWave();
    StepSeconds(game, 0.1F);
    game.SetTowerSp({2, 2}, 100.0F);
    const int costBefore = game.Cost();
    std::uint32_t enemyId = 0;
    for (const Game::Enemy& enemy : game.Enemies()) enemyId = enemy.id;
    Expect(enemyId != 0, "[M3] stampede target exists");
    if (enemyId == 0) return;
    const int healthBefore = game.FindEnemy(enemyId)->health;
    Expect(game.ActivateTowerSkillM1({2, 2}), "[M3] vanguard skill activates");

    StepSeconds(game, 0.9F); // 24f = 0.8s
    const int gained = game.Cost() - costBefore;
    Expect(gained >= 3, "[M3] the 24f event pays 3 deploy points immediately");

    std::vector<td::PhantomSteedSnapshot> steeds;
    steeds.reserve(16);
    const auto reserved = steeds.capacity();
    bool sawSkillSteed = false;
    for (int i = 0; i < 132; ++i) {
        game.CollectPhantomSteedSnapshots(steeds);
        for (const auto& steed : steeds) {
            sawSkillSteed |= steed.isSkillSteed;
            Expect(game.Grid().WorldToCell(steed.worldPos).has_value(),
                   "[M3] stampede snapshots omit off-board horses");
        }
        game.Update(1.0F / 60.0F);
    }
    Expect(sawSkillSteed && steeds.capacity() == reserved, "[M3] stampede reuses preallocated snapshot storage");
    const Game::Enemy* enemy = game.FindEnemy(enemyId);
    Expect(enemy != nullptr, "[M3] stampede target survived");
    if (enemy == nullptr) return;
    Expect(enemy->lastStampedeId != 0, "[M3] the stampede id is stamped on the enemy");
    Expect(enemy->HasBounty(), "[M3] the stampede refreshes the 8s bounty mark");
    // 去重计数：4 匹马穿过同一敌人只应结算 1 次践踏（不受同时在打的普攻干扰）
    Expect(enemy->stampedeHits == 1,
           "[M3] four horses stomping the same enemy deal exactly one stampede hit");
    Expect(std::count_if(game.GetCombatVisualEvents().begin(), game.GetCombatVisualEvents().end(),
        [enemyId](const auto& e) {
            return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SteedImpact && e.targetId == enemyId &&
                   (e.flags & td::CombatVisualEvent::kSkill);
        }) == 1, "[M3] hit deduplication also avoids duplicate stampede impact events");
    const int lost = healthBefore - enemy->health;
    Expect(lost >= 2, "[M3] stampede damage actually landed on the enemy");
}

// ---------------------------------------------------------------------------
// 5. 特种连携：普攻中开大强牵引 + 0.8s 眩晕（霸体免疫）
// ---------------------------------------------------------------------------
void TestSpecialistCancelComboAndPullStun() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(2000.0F, 1.0F)};
    level.config.waves = {MakeWave(0, 2, 0.2F)};

    Game game(60);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Specialist, Facing::East) == Game::Placement::Allowed,
           "[M3] specialist deploys on the corridor");
    Expect(game.SwitchTowerModeM1({3, 2}, td::TowerMode::Specialist_Pull),
           "[M3] specialist switches to pull mode");
    game.StartWave();
    StepSeconds(game, 0.6F); // Morphing 结束

    std::uint32_t normalId = 0;
    std::uint32_t bossId = 0;
    for (const Game::Enemy& enemy : game.Enemies()) {
        if (normalId == 0) normalId = enemy.id;
        else if (bossId == 0) bossId = enemy.id;
    }
    Expect(normalId != 0 && bossId != 0, "[M3] two enemies spawned");
    if (normalId == 0 || bossId == 0) return;
    game.SetEnemyBossTag(bossId, true);

    // 等特种进入普攻，再开大打断后摇
    bool attacking = false;
    for (int i = 0; i < 900 && !attacking; ++i) {
        game.Update(1.0F / 60.0F);
        const Game::Tower* tower = game.FindTower({3, 2});
        attacking = tower != nullptr && tower->combat.state == td::TowerState::Attacking;
    }
    Expect(attacking, "[M3] specialist reaches its 8f attack");
    game.SetTowerSp({3, 2}, 100.0F);
    Expect(game.ActivateTowerSkillM1({3, 2}), "[M3] the skill cancels the attack recovery");
    StepSeconds(game, 0.36F); // 10f = 0.333s

    const Game::Enemy* normal = game.FindEnemy(normalId);
    const Game::Enemy* boss = game.FindEnemy(bossId);
    Expect(normal != nullptr && normal->stunnedRemaining > 0.0F,
           "[M3] the strong pull stuns a displaced normal enemy for 0.8s");
    Expect(boss == nullptr || boss->stunnedRemaining == 0.0F,
           "[M3] boss / unstoppable enemies ignore the pull stun");
}

// ---------------------------------------------------------------------------
// 6. 狙击三模式主动技能（精准超载 / 扇射超载 / 贯穿超载）
// ---------------------------------------------------------------------------
LevelData MakeVerticalLevel() {
    LevelData level{GetLevelConfig(LevelId::Classic), MapGrid{5, 10, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;
    cfg.id = LevelId::Custom;
    cfg.customId = "tower_m3_vertical";
    cfg.name = "TowerM3Vertical";
    cfg.initialCost = Game::kMaxCost;
    cfg.initialBaseHp = 50;
    cfg.groundSpawns = {{2, 1}};
    cfg.airSpawns = {{2, 1}};
    cfg.goals = {{2, 8}};
    cfg.entryCell = {2, 1};
    cfg.goalCell = {2, 8};
    cfg.pillarCells.clear();
    cfg.pillarYawDegrees.clear();
    cfg.resonanceSeeds.clear();
    cfg.springCells = {{{-1, -1}, {-1, -1}}};
    cfg.portals.clear();
    cfg.fungiProps.clear();
    cfg.sceneProps.clear();
    cfg.surfaceDecals.clear();
    cfg.enemyTemplates.clear();
    cfg.spawnEvents.clear();
    cfg.waves.clear();
    cfg.defaultAtmosphere.environment = EnvironmentState::Normal;
    for (int z = 0; z < 10; ++z) {
        for (int x = 0; x < 5; ++x) {
            grid.SetTile({x, z}, {TileKind::Obstacle, 0.0F, false, TileEffect::None});
        }
    }
    grid.SetTile({2, 0}, {TileKind::Build, 1.0F, false, TileEffect::None}); // 高台狙击位
    grid.SetTile({2, 1}, {TileKind::Start, 0.0F, false, TileEffect::None});
    grid.SetTile({2, 8}, {TileKind::Goal, 0.0F, false, TileEffect::None});
    for (int z = 2; z <= 7; ++z) {
        grid.SetTile({2, z}, {TileKind::Path, 0.0F, false, TileEffect::None});
    }
    return level;
}

void TestSniperThreeModeSkills() {
    // --- 精准超载：攻速翻倍 + 35% 破甲 ---
    {
        auto level = MakeCorridorLevel(14);
        EnemyTemplate tank = MakeDummy(5000.0F, 0.25F);
        tank.defense = 8;
        level.config.enemyTemplates = {tank};
        level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};

        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({2, 3}, td::TowerClass::Sniper, Facing::West) ==
               Game::Placement::Allowed, "[M3] sniper deploys on high ground");
        Expect(game.TrySwitchTowerModeM1({2, 3}, td::TowerMode::Sniper_Precision),
               "[M3] sniper enters precision mode");
        game.StartWave();
        StepSeconds(game, 0.7F); // Morphing 0.60s
        game.SetTowerSp({2, 3}, 100.0F);
        Expect(game.TryActivateSkillM1({2, 3}), "[M3] precision overload activates");

        StepSeconds(game, 0.6F); // 16f 主事件帧后 skillActive 生效
        const Game::Tower* sniper = game.FindTower({2, 3});
        Expect(std::abs(td::GetEffectiveAttackInterval(sniper->combat) -
                        td::kTowerSpecs[0].attackIntervalSec * 0.5F) < 1e-4F,
               "[M3] precision overload halves the logic attack interval");
        Expect(td::GetAttackTiming(td::TowerClass::Sniper, td::TowerMode::Sniper_Precision, true).eventFrame == 12,
               "[M3] overload uses the 30f Skill track with a 12f release");

        // 破甲公式：同一 10 点物理伤害，35% 无视护甲后明显更高
        std::uint32_t targetId = 0;
        for (const Game::Enemy& enemy : game.Enemies()) targetId = enemy.id;
        Expect(targetId != 0, "[M3] armor target exists");
        if (targetId != 0) {
            const int before = game.FindEnemy(targetId)->health;
            game.ApplyDamage(targetId, {1, {0, 0, 0}, 10.0F, DamageType::Physical,
                                        Game::DamageCause::DirectAttack, true, 0.0F});
            const int plainLoss = before - game.FindEnemy(targetId)->health;
            const int before2 = game.FindEnemy(targetId)->health;
            game.ApplyDamage(targetId, {1, {0, 0, 0}, 10.0F, DamageType::Physical,
                                        Game::DamageCause::DirectAttack, true, 0.35F});
            const int pierceLoss = before2 - game.FindEnemy(targetId)->health;
            Expect(pierceLoss > plainLoss,
                   "[M3] 35% armor ignore increases physical damage against armor");
        }

        // 弹道契约：超载箭是 Single 且带 0.35 破甲
        bool sawOverloadArrow = false;
        for (int i = 0; i < 240 && !sawOverloadArrow; ++i) {
            game.Update(1.0F / 60.0F);
            for (const Game::Projectile& shot : game.Projectiles()) {
                if (shot.arrowKind == td::SniperArrowKind::Single &&
                    std::abs(shot.armorIgnoreRatio - 0.35F) < 1e-4F) {
                    sawOverloadArrow = true;
                }
            }
        }
        Expect(sawOverloadArrow, "[M3] overload arrows carry Single kind and 0.35 armor ignore");
    }

    // --- 扇射超载：5 目标齐射 + 低重顿挫 + 霸体免疫 ---
    {
        auto level = MakeCorridorLevel(14);
        EnemyTemplate grunt = MakeDummy(5000.0F, 0.25F);
        EnemyTemplate heavy = MakeDummy(5000.0F, 0.25F);
        heavy.baseWeight = 5;
        level.config.enemyTemplates = {grunt, grunt, grunt, grunt, grunt, heavy};
        WaveSpawnGroup group;
        group.count = 6;
        group.intervalSeconds = 0.05F;
        group.enemyTemplateId = 0;
        group.moveActivationTime = 1000.0F;
        Wave wave;
        wave.name = "Fan";
        wave.trigger.type = WaveTriggerType::AfterTime;
        wave.groups = {group};
        level.config.waves = {wave};

        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({2, 3}, td::TowerClass::Sniper, Facing::West) ==
               Game::Placement::Allowed, "[M3] fan sniper deploys");
        Expect(game.TrySwitchTowerModeM1({2, 3}, td::TowerMode::Sniper_Fan),
               "[M3] sniper enters fan mode");
        game.StartWave();
        StepSeconds(game, 0.7F);
        // 把第一名标成霸体，其余为低重量
        Expect(game.Enemies().size() == 6, "[M3] six fan targets spawned");
        if (game.Enemies().size() == 6) {
            game.SetEnemyBossTag(game.Enemies()[0].id, true);
            std::uint32_t bossId = game.Enemies()[0].id;
            // 记录每名敌人在整段齐射窗口内出现过的最大眩晕值（0.25s 会自然衰减）
            std::vector<std::uint32_t> ids;
            std::vector<float> maxStun;
            for (const Game::Enemy& enemy : game.Enemies()) { ids.push_back(enemy.id); maxStun.push_back(0.0F); }
            game.SetTowerSp({2, 3}, 100.0F);
            Expect(game.TryActivateSkillM1({2, 3}), "[M3] fan overload activates");
            for (int f = 0; f < 180; ++f) {
                game.Update(1.0F / 60.0F);
                for (std::size_t k = 0; k < ids.size(); ++k) {
                    const Game::Enemy* e = game.FindEnemy(ids[k]);
                    if (e != nullptr) maxStun[k] = std::max(maxStun[k], e->stunnedRemaining);
                }
            }
            int stunned = 0;
            for (std::size_t k = 0; k < ids.size(); ++k) {
                if (ids[k] != bossId && maxStun[k] >= 0.20F) ++stunned;
            }
            const float bossMaxStun = maxStun.empty() ? 0.0F : maxStun[0];
            Expect(stunned >= 4,
                   "[M3] fan overload volley stuns at least four low-weight targets");
            Expect(bossMaxStun == 0.0F,
                   "[M3] the fan overload stun never touches unstoppable enemies");
        }
    }

    // --- 贯穿超载：7.0 格外只有超载才够得到 + 50% 破甲 ---
    {
        auto level = MakeVerticalLevel();
        EnemyTemplate parked = MakeDummy(5000.0F, 1.0F);
        parked.defense = 8;
        level.config.enemyTemplates = {parked};
        WaveSpawnGroup group;
        group.count = 1;
        group.enemyTemplateId = 0;
        group.pathMode = SpawnPathMode::Waypoints;
        group.waypoints = {{{2, 7}, 60.0F}};
        Wave wave;
        wave.name = "Pierce";
        wave.trigger.type = WaveTriggerType::AfterTime;
        wave.groups = {group};
        level.config.waves = {wave};

        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({2, 0}, td::TowerClass::Sniper, Facing::South) ==
               Game::Placement::Allowed, "[M3] pierce sniper deploys on the vertical lane");
        Expect(game.TrySwitchTowerModeM1({2, 0}, td::TowerMode::Sniper_Pierce),
               "[M3] sniper enters pierce mode");
        game.StartWave();
        StepSeconds(game, 7.5F); // 敌人走到 (2,7) 并停住
        std::uint32_t parkedId = 0;
        for (const Game::Enemy& enemy : game.Enemies()) parkedId = enemy.id;
        Expect(parkedId != 0, "[M3] pierce target parked");
        if (parkedId == 0) return;
        const int hpBeforeSkill = game.FindEnemy(parkedId)->health;
        StepSeconds(game, 2.0F);
        Expect(game.FindEnemy(parkedId)->health == hpBeforeSkill,
               "[M3] the 7.0-cell target is out of the normal 5.5-cell pierce reach");
        game.SetTowerSp({2, 0}, 100.0F);
        Expect(game.TryActivateSkillM1({2, 0}), "[M3] pierce overload activates");
        StepSeconds(game, 1.8F); // SkillStart 30f -> Idle -> 12f 释放
        Expect(game.FindEnemy(parkedId)->health < hpBeforeSkill,
               "[M3] pierce overload extends the reach to 8.0 cells and connects");
        const auto* sniper = game.FindTower({2, 0});
        Expect(sniper && sniper->attackVisual.startTime > 0.0F &&
               sniper->attackVisual.to.z > sniper->attackVisual.from.z,
               "[M3] instantaneous piercing hits publish an arrow trace without a delayed damage event");
    }
}

void TestTimestampedCasterVisualRing() {
    auto level = MakeCorridorLevel();
    level.config.enemyTemplates = {MakeDummy(10000.0F, 0.25F)};
    level.config.waves = {MakeWave(0, 1, 0.2F, 3600.0F)};
    Game game(99);
    game.SetLevel(std::move(level));
    constexpr TileCoord cell{2, 3};
    Expect(game.PlaceTowerM1(cell, td::TowerClass::Caster, Facing::West) == Game::Placement::Allowed,
           "[M3] caster event fixture deploys");
    game.StartWave();
    StepSeconds(game, 0.20F);
    const auto pulses = [&] {
        return std::count_if(game.GetCombatVisualEvents().begin(), game.GetCombatVisualEvents().end(),
            [](const auto& e) { return e.kind == td::CombatVfxKind::CasterSkillBeam && e.durationSec > 0.0F; });
    };
    game.SetTowerSp(cell, 100.0F);
    Expect(game.TryActivateSkillM1(cell), "[M3] caster starts the paired pulse");
    StepSeconds(game, 0.49F);
    Expect(pulses() == 0, "[M3] the 15f visual event does not appear early");
    StepSeconds(game, 0.08F);
    Expect(pulses() == 1, "[M3] the 15f resolution publishes the first pulse");
    StepSeconds(game, 0.51F);
    Expect(pulses() == 2, "[M3] the 30f resolution publishes the second pulse");
    const auto& fixed = game.GetCombatVisualEvents();
    const float first = std::min(fixed[0].spawnSimTime, fixed[1].spawnSimTime);
    game.TogglePause();
    const float pausedAt = game.SimTime();
    StepSeconds(game, 2.0F);
    Expect(game.SimTime() == pausedAt && pulses() == 2, "[M3] paused visual timestamps and entries are stable");
    game.TogglePause();
    for (std::size_t i = 0; i < Game::kCombatVisualEventCapacity / 2 + 3; ++i) {
        StepSeconds(game, 8.0F, 0.1F);
        game.SetTowerSp(cell, 100.0F);
        Expect(game.TryActivateSkillM1(cell), "[M3] the caster may recast after the skill expires");
    }
    StepSeconds(game, 1.1F);
    Expect(static_cast<std::size_t>(pulses()) == fixed.size() &&
           std::all_of(fixed.begin(), fixed.end(), [first](const auto& e) { return e.spawnSimTime > first; }),
           "[M3] the fixed ring overwrites old events after wrapping");
    game.Reset();
    Expect(pulses() == 0, "[M3] resetting a level clears the render event ring");
}

// ---------------------------------------------------------------------------
// 8. Phase 2D-1a: 前 4 职业只读 VFX 事件与独立猫 10f 施法快照回归
// ---------------------------------------------------------------------------
void TestPhase2D1aHeadlessVisualEvents() {
    // a) Sniper Pierce: publishes SniperPierceBeam + SniperPierceHit along path
    {
        auto level = MakeCorridorLevel(14);
        level.config.enemyTemplates = {MakeDummy(500.0F, 0.25F)};
        level.config.waves = {MakeWave(0, 2, 0.2F, 1000.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({0, 3}, td::TowerClass::Sniper, Facing::North) == Game::Placement::Allowed,
               "[2D-1a] sniper deploys for pierce beam check");
        Expect(game.SwitchTowerModeM1({0, 3}, td::TowerMode::Sniper_Pierce), "[2D-1a] sniper switches to pierce");
        game.StartWave();
        StepSeconds(game, 3.0F);
        const auto& evs = game.GetCombatVisualEvents();
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SniperPierceBeam;
               }), "[2D-1a] sniper pierce publishes SniperPierceBeam");
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SniperPierceHit;
               }), "[2D-1a] sniper pierce publishes SniperPierceHit");
    }

    // b) Guard: 10f unsheathe burst + 14f sword wave
    {
        auto level = MakeCorridorLevel(14);
        level.config.enemyTemplates = {MakeDummy(500.0F, 0.25F)};
        level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({1, 2}, td::TowerClass::Guard, Facing::West) == Game::Placement::Allowed,
               "[2D-1a] guard deploys for burst and sword wave check");
        game.StartWave();
        StepSeconds(game, 0.2F);
        game.SetTowerSp({1, 2}, 100.0F);
        Expect(game.ActivateTowerSkillM1({1, 2}), "[2D-1a] guard activates liberation");
        StepSeconds(game, 1.5F);
        const auto& evs = game.GetCombatVisualEvents();
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::GuardSkillBurst &&
                          (e.flags & td::CombatVisualEvent::kCritical);
               }), "[2D-1a] guard 10f publishes full-charge GuardSkillBurst");
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::GuardSwordWave;
               }), "[2D-1a] guard liberation cleave publishes GuardSwordWave");
    }

    // c) Defender: 16f shield wave + 3x3 ally heal pulses
    {
        auto level = MakeCorridorLevel(14);
        level.config.enemyTemplates = {MakeDummy(500.0F, 0.25F)};
        level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({2, 2}, td::TowerClass::Defender, Facing::West) == Game::Placement::Allowed,
               "[2D-1a] defender deploys for 3x3 heal wave check");
        Expect(game.PlaceTowerM1({2, 1}, td::TowerClass::Vanguard, Facing::West) == Game::Placement::Allowed,
               "[2D-1a] ally deploys adjacent to defender");
        game.SetTowerHealth({2, 1}, 5);
        game.StartWave();
        game.SetTowerSp({2, 2}, 100.0F);
        Expect(game.ActivateTowerSkillM1({2, 2}), "[2D-1a] defender activates skill");
        StepSeconds(game, 0.7F);
        const auto& evs = game.GetCombatVisualEvents();
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::DefenderSkillWave;
               }), "[2D-1a] defender 16f publishes DefenderSkillWave");
        Expect(std::any_of(evs.begin(), evs.end(), [&](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::DefenderHealPulse &&
                          e.targetId == game.FindTower({2, 1})->combat.id;
               }), "[2D-1a] defender 16f publishes DefenderHealPulse for healed allies");
    }

    // d) Caster independent drone: 24f timeline, smooth flight/pitch, and 10f cast beam snapshot
    {
        auto level = MakeCorridorLevel(14);
        level.config.enemyTemplates = {MakeDummy(5000.0F, 0.25F)};
        level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({2, 3}, td::TowerClass::Caster, Facing::West) == Game::Placement::Allowed,
               "[2D-1a] caster deploys for drone snapshot check");
        game.StartWave();
        std::vector<td::CasterDroneSnapshot> drones;
        bool sawBeam = false;
        bool sawPitch = false;
        for (int i = 0; i < 120; ++i) {
            game.Update(1.0F / 60.0F);
            game.CollectCasterDroneSnapshots(drones);
            for (const auto& d : drones) {
                if (d.deployed && std::abs(d.pitchRad) > 0.01F) sawPitch = true;
                if (d.hasBeam) sawBeam = true;
            }
        }
        Expect(sawPitch, "[2D-1a] caster drone snapshot produces velocity-driven pitch");
        Expect(sawBeam, "[2D-1a] caster drone snapshot activates 10f cast beam window");
    }
}

void TestPhase2D1bHeadlessVisualEvents() {
    // a) #05 Vanguard: 18f slam wave, 24f skill summon + monotonic +3 cost broadcast (even at cost cap), unique steed keys
    {
        auto level = MakeCorridorLevel(12);
        level.config.enemyTemplates = {MakeDummy(5000.0F, 1.2F)};
        level.config.waves = {MakeWave(0, 2, 3.0F, 0.0F)};
        Game game(99); // Test at kMaxCost to prove broadcast never relies on Cost() delta
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({2, 2}, td::TowerClass::Vanguard, Facing::West) == Game::Placement::Allowed,
               "[2D-1b] vanguard deploys");
        game.StartWave();
        StepSeconds(game, 2.5F);
        {
            const auto& evs = game.GetCombatVisualEvents();
            Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                       return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::VanguardSlamWave;
                   }), "[2D-1b] vanguard 18f publishes VanguardSlamWave");
        }
        const std::uint32_t seqBefore = game.VanguardCostPulseSeq();
        game.SetTowerSp({2, 2}, 100.0F);
        Expect(game.ActivateTowerSkillM1({2, 2}), "[2D-1b] vanguard activates skill");
        std::vector<td::PhantomSteedSnapshot> steeds;
        std::uint8_t seenHorseBits = 0;
        bool uniqueNonZeroKeys = true;
        for (int i = 0; i < 140; ++i) {
            game.Update(1.0F / 60.0F);
            game.CollectPhantomSteedSnapshots(steeds);
            for (std::size_t a = 0; a < steeds.size(); ++a) {
                if (steeds[a].isSkillSteed) {
                    seenHorseBits |= static_cast<std::uint8_t>(1U << steeds[a].horseIndex);
                    if (steeds[a].steedKey == 0) uniqueNonZeroKeys = false;
                    for (std::size_t b = a + 1; b < steeds.size(); ++b) {
                        if (steeds[a].steedKey == steeds[b].steedKey) uniqueNonZeroKeys = false;
                    }
                }
            }
        }
        Expect(game.VanguardCostPulseSeq() == seqBefore + 1,
               "[2D-1b] vanguard 24f increments read-only VanguardCostPulseSeq even at cost cap");
        Expect(game.VanguardCostPulseSimTime() > 0.0F,
               "[2D-1b] vanguard 24f records VanguardCostPulseSimTime");
        const auto& evs = game.GetCombatVisualEvents();
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::VanguardSkillCall &&
                          (e.flags & td::CombatVisualEvent::kSkill) != 0;
               }), "[2D-1b] vanguard 24f publishes VanguardSkillCall");
        Expect(seenHorseBits == 0x0FU && uniqueNonZeroKeys,
               "[2D-1b] stampede snapshots expose 4 horses with unique non-zero steedKeys");
    }

    // b) #06 Medic: full-HP pure-cleanse beam + cleanse flash, plus 12f skill emerald burst + cleanse
    {
        auto level = MakeCorridorLevel(10);
        level.config.enemyTemplates = {MakeDummy(5000.0F, 0.25F)};
        level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({3, 3}, td::TowerClass::Medic, Facing::North) == Game::Placement::Allowed,
               "[2D-1b] medic deploys");
        Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Defender, Facing::West) == Game::Placement::Allowed,
               "[2D-1b] full-HP ally deploys in medic range");
        game.StartWave();
        Expect(game.SetTowerBurn({3, 2}, 0.2F, 6.0F), "[2D-1b] ignite full-HP ally");
        StepSeconds(game, 2.0F);
        {
            const auto& evs = game.GetCombatVisualEvents();
            Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                       return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::MedicHealBeam &&
                              (e.flags & td::CombatVisualEvent::kVariant) != 0;
                   }), "[2D-1b] medic full-HP pure cleanse publishes MedicHealBeam(kVariant)");
            Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                       return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::MedicCleanse &&
                              (e.flags & td::CombatVisualEvent::kVariant) != 0;
                   }), "[2D-1b] medic full-HP pure cleanse publishes MedicCleanse(kVariant)");
        }
        Expect(game.SetTowerBurn({3, 2}, 0.2F, 6.0F), "[2D-1b] re-ignite ally for skill cleanse");
        game.SetTowerSp({3, 3}, 100.0F);
        Expect(game.ActivateTowerSkillM1({3, 3}), "[2D-1b] medic activates skill");
        StepSeconds(game, 0.7F);
        const auto& evs = game.GetCombatVisualEvents();
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::MedicSkillBurst &&
                          (e.flags & td::CombatVisualEvent::kSkill) != 0;
               }), "[2D-1b] medic 12f publishes MedicSkillBurst");
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::MedicCleanse &&
                          (e.flags & td::CombatVisualEvent::kSkill) != 0;
               }), "[2D-1b] medic 12f publishes MedicCleanse(kSkill)");
    }

    // c) #07 Supporter: 14f attack ripple + 16f/38f double-chime sonic waves in both Silence and Weightless modes
    {
        auto level = MakeCorridorLevel(12);
        level.config.enemyTemplates = {MakeDummy(5000.0F, 1.2F)};
        level.config.waves = {MakeWave(0, 1, 0.2F, 1000.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({1, 3}, td::TowerClass::Supporter, Facing::North) == Game::Placement::Allowed,
               "[2D-1b] supporter A (Silence) deploys");
        Expect(game.PlaceTowerM1({3, 3}, td::TowerClass::Supporter, Facing::North) == Game::Placement::Allowed,
               "[2D-1b] supporter B (Weightless) deploys");
        Expect(game.SwitchTowerModeM1({3, 3}, td::TowerMode::Supporter_Weightless),
               "[2D-1b] supporter B switches to Weightless");
        game.StartWave();
        StepSeconds(game, 2.2F);
        {
            const auto& evs = game.GetCombatVisualEvents();
            Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                       return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SupporterAttackRipple;
                   }), "[2D-1b] supporter 14f publishes SupporterAttackRipple");
        }
        game.SetTowerSp({1, 3}, 100.0F);
        game.SetTowerSp({3, 3}, 100.0F);
        Expect(game.ActivateTowerSkillM1({1, 3}), "[2D-1b] Silence supporter activates skill");
        Expect(game.ActivateTowerSkillM1({3, 3}), "[2D-1b] Weightless supporter activates skill");
        StepSeconds(game, 1.8F);
        const auto& evs = game.GetCombatVisualEvents();
        const auto hasWave = [&](bool weightless, std::uint8_t slot) {
            return std::any_of(evs.begin(), evs.end(), [&](const auto& e) {
                return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SupporterSkillWave &&
                       e.slotIndex == slot &&
                       (((e.flags & td::CombatVisualEvent::kVariant) != 0) == weightless);
            });
        };
        Expect(hasWave(false, 0) && hasWave(false, 1),
               "[2D-1b] Silence supporter publishes both 16f and 38f SupporterSkillWave");
        Expect(hasWave(true, 0) && hasWave(true, 1),
               "[2D-1b] Weightless supporter publishes both 16f and 38f SupporterSkillWave");
    }

    // d) #08 Specialist: 8f push wind wave, 10f 3x3 pull wind wave, and pit/void fall vortex
    {
        auto level = MakeCorridorLevel(12);
        level.grid.SetTile({1, 3}, Tile{TileKind::Pit, -0.5F});
        level.config.enemyTemplates = {MakeDummy(5000.0F, 1.2F)};
        level.config.waves = {MakeWave(0, 2, 3.0F, 0.0F)};
        Game game(60);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({1, 1}, td::TowerClass::Specialist, Facing::South) == Game::Placement::Allowed,
               "[2D-1b] specialist deploys facing Pit");
        game.StartWave();
        StepSeconds(game, 2.5F);
        {
            const auto& evs = game.GetCombatVisualEvents();
            Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                       return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SpecialistWindWave &&
                              (e.flags & td::CombatVisualEvent::kSkill) == 0 &&
                              (e.flags & td::CombatVisualEvent::kVariant) == 0;
                   }), "[2D-1b] specialist 8f push publishes SpecialistWindWave");
            Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                       return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SpecialistPitVortex;
                   }), "[2D-1b] specialist push into Pit publishes SpecialistPitVortex");
        }
        Expect(game.SwitchTowerModeM1({1, 1}, td::TowerMode::Specialist_Pull),
               "[2D-1b] specialist switches to Pull");
        StepSeconds(game, 2.0F);
        game.SetTowerSp({1, 1}, 100.0F);
        Expect(game.ActivateTowerSkillM1({1, 1}), "[2D-1b] specialist activates 3x3 pull skill");
        StepSeconds(game, 0.7F);
        const auto& evs = game.GetCombatVisualEvents();
        Expect(std::any_of(evs.begin(), evs.end(), [](const auto& e) {
                   return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SpecialistWindWave &&
                          (e.flags & td::CombatVisualEvent::kSkill) != 0 &&
                          (e.flags & td::CombatVisualEvent::kVariant) != 0;
               }), "[2D-1b] specialist 10f pull publishes SpecialistWindWave(kSkill|kVariant)");
    }
}

} // namespace

int main() try {
    TestDefenderRecallAndLimiter();
    TestSupporterWinterAggregationAndFreezeCap();
    TestMedicInterruptVeilAndPureCleanse();
    TestVanguardStampedeGuaranteeAndSingleHit();
    TestSpecialistCancelComboAndPullStun();
    TestSniperThreeModeSkills();
    TestTimestampedCasterVisualRing();
    TestPhase2D1aHeadlessVisualEvents();
    TestPhase2D1bHeadlessVisualEvents();

    if (failures == 0) {
        std::cout << "tower_m3_skills_test: 7 M3 skill chains + 2D-1a/2D-1b VFX events passed.\n";
        return 0;
    }
    return 1;
} catch (const std::exception& ex) {
    std::cerr << "UNCAUGHT EXCEPTION: " << ex.what() << '\n';
    return 1;
}
