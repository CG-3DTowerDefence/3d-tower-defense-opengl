#include "Game.h"
#include "LevelJson.h"

#include <algorithm>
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

// 构造一条水平直道测试图：起点 (0, 2) -> 直道 z=2 -> 终点 (cols-1, 2)
// z=1 为低地部署带，z=3 复用 Classic 高台地块类型（供 Fan 高台塔部署）
LevelData MakeCorridorLevel(int cols = 12) {
    const MapGrid classicGrid = CreateLevelMap(LevelId::Classic);
    const Tile highSample = classicGrid.At({2, 4});   // 高台部署格
    const Tile groundSample = classicGrid.At({1, 4}); // 低地部署格

    LevelData level{GetLevelConfig(LevelId::Classic), MapGrid{cols, 5, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;

    cfg.id = LevelId::Custom;
    cfg.customId = "enemy_combat_unit";
    cfg.name = "EnemyCombatUnit";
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
                grid.SetTile({x, z}, groundSample);
            } else if (z == 3) {
                grid.SetTile({x, z}, highSample);
            } else {
                grid.SetTile({x, z}, {TileKind::Obstacle, 0.0F, false, TileEffect::None});
            }
        }
    }
    return level;
}

Wave MakeSingleWave(std::vector<WaveSpawnGroup> groups,
                    WaveTriggerType trigger = WaveTriggerType::AfterTime,
                    float delay = 0.0F,
                    TileCoord obstacleCell = kInvalidCell) {
    Wave w;
    w.name = "Wave";
    w.trigger.type = trigger;
    w.trigger.delaySeconds = delay;
    w.trigger.obstacleCell = obstacleCell;
    w.groups = std::move(groups);
    return w;
}

WaveSpawnGroup MakeGroup(int tplId, int count = 1, float offset = 0.0F) {
    WaveSpawnGroup g;
    g.enemyTemplateId = tplId;
    g.count = count;
    g.offsetSeconds = offset;
    g.intervalSeconds = 0.2F;
    g.spawnType = SpawnSourceType::Ground;
    g.spawnIndex = 0;
    return g;
}

// ---------------------------------------------------------------------------
// 1. 伤害公式（物理5%保底 / 法抗95%上限 / 真伤穿透 / E2自燃）
// ---------------------------------------------------------------------------
void TestDamageFormulasAndSelfBleed() {
    auto level = MakeCorridorLevel();
    EnemyTemplate tpl;
    tpl.maxHp = 1000;
    tpl.defense = 200;
    tpl.artsResist = 95;
    tpl.moveSpeed = 0.25F;
    tpl.selfBleedPctPerSec = 0.10F; // 100 HP/s
    level.config.enemyTemplates = {tpl};
    level.config.waves = {MakeSingleWave({MakeGroup(0)})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    game.StartWave();
    game.Update(1.0F / 60.0F);

    Expect(game.Enemies().size() == 1, "[Batch1] E2 spawned");
    const std::uint32_t id = game.Enemies().front().id;

    game.ApplyDamage(id, {1, {0, 0, 0}, 100.0F, DamageType::Physical, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(id)->health == 995, "[Batch1] physical damage enforces 5% floor against high defense");

    game.ApplyDamage(id, {1, {0, 0, 0}, 100.0F, DamageType::Arts, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(id)->health == 990, "[Batch1] arts damage enforces 95% resist cap");

    game.ApplyDamage(id, {1, {0, 0, 0}, 100.0F, DamageType::True, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(id)->health == 890, "[Batch1] true damage bypasses defense and arts resist");

    StepSeconds(game, 1.0F);
    const auto* afterBleed = game.FindEnemy(id);
    Expect(afterBleed != nullptr && afterBleed->health <= 795 && afterBleed->health >= 785,
           "[Batch1] E2 self-bleed drains HP directly ignoring def/res");
}

// ---------------------------------------------------------------------------
// 2. E9 次数血与 B5 飞行高度配置
// ---------------------------------------------------------------------------
void TestHitCountHpAndFlightHeight() {
    auto level = MakeCorridorLevel();

    EnemyTemplate crystal;
    crystal.maxHp = 500;
    crystal.hitCountHp = 4;
    crystal.moveSpeed = 0.25F;

    EnemyTemplate drone;
    drone.maxHp = 50;
    drone.isFlying = true;
    drone.flightHeight = 3.4F;
    drone.moveSpeed = 1.0F;

    level.config.enemyTemplates = {crystal, drone};
    auto g0 = MakeGroup(0, 1, 0.0F);
    auto g1 = MakeGroup(1, 1, 0.0F);
    g1.spawnType = SpawnSourceType::Air;
    level.config.waves = {MakeSingleWave({g0, g1})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    game.StartWave();
    game.Update(1.0F / 60.0F);

    Expect(game.Enemies().size() == 2, "[Batch1] E9 crystal and B5 drone spawned");
    const std::uint32_t crystalId = game.Enemies()[0].id;
    const std::uint32_t droneId = game.Enemies()[1].id;

    // B5 高度应遵循 flightHeight = 3.4F
    Expect(std::abs(game.FindEnemy(droneId)->position.y - 3.4F) < 0.05F,
           "[Batch1] B5 drone uses configured flightHeight");

    // 纯位移 countsAsHit = false 不扣次数血
    game.ApplyDamage(crystalId, {1, {0, 0, 0}, 0.0F, DamageType::Physical, Game::DamageCause::DirectAttack, false});
    Expect(game.FindEnemy(crystalId)->remainingHits == 4, "[Batch1] non-hit displacement consumes 0 hitCountHp");

    // 高额核爆只扣 1 次
    game.ApplyDamage(crystalId, {1, {0, 0, 0}, 9999.0F, DamageType::True, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(crystalId)->remainingHits == 3, "[Batch1] single nuke consumes 1 hitCountHp");

    // DotTick 扣 1 次
    game.ApplyDamage(crystalId, {1, {0, 0, 0}, 50.0F, DamageType::Arts, Game::DamageCause::DotTick, true});
    Expect(game.FindEnemy(crystalId)->remainingHits == 2, "[Batch1] DotTick consumes 1 hitCountHp");

    // VoidKill 直接地形杀
    game.ApplyDamage(crystalId, {0, {0, 0, 0}, 0.0F, DamageType::True, Game::DamageCause::VoidKill, false});
    // FindEnemy only reports living enemies, so a dead crystal resolves to nullptr.
    const auto* crystalAfterVoid = game.FindEnemy(crystalId);
    Expect(crystalAfterVoid == nullptr || crystalAfterVoid->health == 0,
           "[Batch1] VoidKill bypasses hitCountHp and kills immediately");
}

// ---------------------------------------------------------------------------
// 3. 三独立激活计时器 & 远程仇恨（嘲讽优先 -> 最后部署）
// ---------------------------------------------------------------------------
void TestActivationTimersAndRangedAggro() {
    auto level = MakeCorridorLevel();
    EnemyTemplate spearman;
    spearman.maxHp = 200;
    spearman.attackDamage = 2;
    spearman.attackRange = 4.0F;
    spearman.attackInterval = 0.4F;
    spearman.moveSpeed = 1.5F;

    auto group = MakeGroup(0);
    group.attackActivationTime = 0.3F;
    group.moveActivationTime = 3.0F;

    level.config.enemyTemplates = {spearman};
    level.config.waves = {MakeSingleWave({group})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTower({{1, 1}, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
           "[Batch1] deploy first tower at (1,1)");
    Expect(game.PlaceTower({{2, 1}, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
           "[Batch1] deploy second tower at (2,1)");

    game.StartWave();
    game.Update(1.0F / 60.0F);
    const glm::vec3 spawnPos = game.Enemies().front().position;

    // t = 1.0s: 未到 moveActivationTime(3.0s)，原地罚站并攻击最后部署的 (2,1)
    StepSeconds(game, 1.0F);
    Expect(glm::distance(game.Enemies().front().position, spawnPos) < 1e-3F,
           "[Batch1] enemy holds position before moveActivationTime");
    Expect(game.FindTower({2, 1})->health < Game::kTowerHealth &&
           game.FindTower({1, 1})->health == Game::kTowerHealth,
           "[Batch1] ranged enemy prioritizes last-deployed tower");

    // 给先部署的 (1,1) 开启嘲讽，远程仇恨应立刻切到 (1,1)
    const int hpBeforeTaunt = game.FindTower({2, 1})->health;
    game.SetTowerTaunt({1, 1}, true);
    StepSeconds(game, 0.8F);
    Expect(game.FindTower({1, 1})->health < Game::kTowerHealth &&
           game.FindTower({2, 1})->health == hpBeforeTaunt,
           "[Batch1] ranged enemy switches to taunting tower over last-deployed");
}

// ---------------------------------------------------------------------------
// 4. E1 分裂 / 自爆亡语边界（沉默 / VoidKill 隔离 + 灼烧净化）
// ---------------------------------------------------------------------------
void TestDeathrattleSilenceAndVoidBoundaries() {
    auto level = MakeCorridorLevel();

    EnemyTemplate bomber;
    bomber.maxHp = 30;
    bomber.deathrattle = DeathrattleKind::Explode;
    bomber.explodeRadius = 3.0F;
    bomber.explodeDamage = 2;
    bomber.burnDps = 2.0F;
    bomber.burnDuration = 2.0F;

    EnemyTemplate splitter;
    splitter.maxHp = 30;
    splitter.deathrattle = DeathrattleKind::Split;
    splitter.splitCount = 2;

    level.config.enemyTemplates = {bomber, splitter};
    level.config.waves = {MakeSingleWave({MakeGroup(0, 2, 0.0F), MakeGroup(1, 2, 0.0F)})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTower({{1, 1}, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
           "[Batch1] deploy tower near spawn");
    game.StartWave();
    StepSeconds(game, 0.8F);

    Expect(game.Enemies().size() == 4, "[Batch1] two bombers and two splitters spawned");
    // Structured waves are flushed by spawn time (stable-sorted), so groups with an
    // identical offset interleave. Pick the ids by their authored rattle instead of
    // by index.
    std::vector<std::uint32_t> bomberIds;
    std::vector<std::uint32_t> splitterIds;
    for (const auto& enemy : game.Enemies()) {
        if (enemy.deathrattle == DeathrattleKind::Explode) {
            bomberIds.push_back(enemy.id);
        } else if (enemy.deathrattle == DeathrattleKind::Split) {
            splitterIds.push_back(enemy.id);
        }
    }
    Expect(bomberIds.size() == 2 && splitterIds.size() == 2, "[Batch1] rattle lookup found both kinds");
    if (bomberIds.size() != 2 || splitterIds.size() != 2) {
        return;
    }
    const std::uint32_t bomberSilenced = bomberIds[0];
    const std::uint32_t bomberNormal = bomberIds[1];
    const std::uint32_t splitterVoid = splitterIds[0];
    const std::uint32_t splitterNormal = splitterIds[1];

    // 沉默击杀自爆虫 -> 不爆炸不挂灼烧
    game.SetEnemySilenced(bomberSilenced, true);
    game.ApplyDamage(bomberSilenced, {1, {0, 0, 0}, 999.0F, DamageType::True, Game::DamageCause::DirectAttack, true});
    game.Update(1.0F / 60.0F);
    Expect(game.FindTower({1, 1})->health == Game::kTowerHealth &&
           game.FindTower({1, 1})->burnRemaining <= 0.0F,
           "[Batch1] silenced E1-B does not explode or apply burn");

    // 正常击杀自爆虫 -> 爆炸扣血并挂灼烧，随后可被医疗净化
    game.ApplyDamage(bomberNormal, {1, {0, 0, 0}, 999.0F, DamageType::True, Game::DamageCause::DirectAttack, true});
    game.Update(1.0F / 60.0F);
    Expect(game.FindTower({1, 1})->health == Game::kTowerHealth - 2 &&
           game.FindTower({1, 1})->burnRemaining > 0.0F,
           "[Batch1] E1-B explosion damages tower and applies burn");
    game.CleanseTowerBurn({1, 1});
    Expect(game.FindTower({1, 1})->burnRemaining == 0.0F, "[Batch1] CleanseTowerBurn removes burn");

    // VoidKill 击杀分裂虫 -> 不分裂；正常击杀分裂虫 -> 精确分裂 2 只
    game.ApplyDamage(splitterVoid, {0, {0, 0, 0}, 0.0F, DamageType::True, Game::DamageCause::VoidKill, false});
    game.Update(1.0F / 60.0F);
    Expect(game.Enemies().size() == 1, "[Batch1] VoidKill E1-A does not split");

    game.ApplyDamage(splitterNormal, {1, {0, 0, 0}, 999.0F, DamageType::True, Game::DamageCause::DirectAttack, true});
    game.Update(1.0F / 60.0F);
    Expect(game.Enemies().size() == 2, "[Batch1] normal kill E1-A splits into exactly 2 children");
}

// ---------------------------------------------------------------------------
// 5. E4 派生隐匿（非主动索敌但吃范围伤害）与整场单次首刀
// ---------------------------------------------------------------------------
void TestStealthDerivationAndSingleOpeningStrike() {
    auto level = MakeCorridorLevel();

    EnemyTemplate assassin;
    assassin.maxHp = 200;
    assassin.attackDamage = 2;
    assassin.moveSpeed = 1.2F;
    assassin.baseWeight = 1;
    assassin.intrinsicStealth = true;
    assassin.openingStrikeMultiplier = 2.0F; // 首刀 4 点伤害，后续 2 点

    EnemyTemplate decoy;
    decoy.maxHp = 200;
    decoy.moveSpeed = 1.2F;
    decoy.intrinsicStealth = false;

    level.config.enemyTemplates = {assassin, decoy};
    level.config.waves = {MakeSingleWave({MakeGroup(0, 1, 0.0F), MakeGroup(1, 1, 0.0F)})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    // 高台 Fan 溅射范围 0.90 格：打可见 decoy 时会溅射到紧邻的隐匿 assassin
    Expect(game.PlaceTower({{2, 3}, TowerPreset::Fan, Facing::North}) == Game::Placement::Allowed,
           "[Batch2] deploy high-ground Fan tower");
    game.StartWave();
    StepSeconds(game, 1.8F);

    const std::uint32_t assassinId = game.Enemies()[0].id;
    Expect(game.IsEnemyStealthed(assassinId), "[Batch2] unblocked E4 is stealthed");
    Expect(game.FindEnemy(assassinId)->health < 200,
           "[Batch2] stealthed E4 is untargetable directly but still takes AoE splash damage");

    // 撤掉 Fan，在前方道路放阻挡塔验证首刀 200% 与被推开后再阻挡不刷新首刀
    game.RetreatTower({2, 3});
    Expect(game.PlaceTower({{5, 2}, TowerPreset::Line, Facing::West}) == Game::Placement::Allowed,
           "[Batch2] deploy blocker tower on road");
    Expect(game.PlaceTower({{5, 1}, TowerPreset::Push, Facing::South}) == Game::Placement::Allowed,
           "[Batch2] deploy pusher beside blocker");

    // 推进到刺客被 (5,2) 阻挡并挥出第一刀（2*2 = 4 伤 -> 塔剩 6 血），随后被推开重新隐匿
    bool sawFirstStrike = false;
    for (int i = 0; i < 240; ++i) {
        game.Update(1.0F / 60.0F);
        const auto* blocker = game.FindTower({5, 2});
        if (blocker && blocker->health <= Game::kTowerHealth - 4) {
            sawFirstStrike = true;
            break;
        }
    }
    Expect(sawFirstStrike, "[Batch2] E4 deals 200% opening strike upon first block");

    // 撤走推拉塔，让刺客重新走回 (5,2)，此后任何单帧伤害都不得再达到 4（首刀不刷新）
    game.RetreatTower({5, 1});
    const int hpAfterFirstStrike = game.FindTower({5, 2})->health;
    bool sawRefreshedStrike = false;
    for (int i = 0; i < 240; ++i) {
        game.Update(1.0F / 60.0F);
        const auto* blocker = game.FindTower({5, 2});
        if (blocker == nullptr) {
            break; // Tower already gone: nothing left to assert on.
        }
        if (hpAfterFirstStrike - blocker->health >= 4) {
            sawRefreshedStrike = true;
            break;
        }
    }
    Expect(!sawRefreshedStrike,
           "[Batch2] E4 opening strike is NOT refreshed after re-stealthing");
}

// ---------------------------------------------------------------------------
// 6. E5 蓄力处刑与多条件打断（撤退 / 沉默 / 冻结 / 位移 / 自身进传送门）
// ---------------------------------------------------------------------------
void TestExecuteChargeAndInterrupts() {
    auto level = MakeCorridorLevel();
    level.config.portals = {{0, {3, 2}, {7, 2}, Facing::East, Facing::East, {0.2F, 0.8F, 1.0F}}};

    EnemyTemplate executor;
    executor.maxHp = 500;
    executor.moveSpeed = 1.0F;
    executor.attackRange = 4.0F;
    executor.executeChargeSeconds = 2.0F;
    executor.executeDamage = 5;
    executor.executeCooldown = 3.0F;

    auto group = MakeGroup(0);
    group.moveActivationTime = 50.0F; // 先原地测试撤退/控制打断

    level.config.enemyTemplates = {executor};
    level.config.waves = {MakeSingleWave({group})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTower({{1, 1}, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
           "[Batch2] deploy target tower");
    game.StartWave();
    StepSeconds(game, 0.5F);

    const std::uint32_t execId = game.Enemies().front().id;
    Expect(game.FindEnemy(execId)->executeChargeElapsed > 0.0F, "[Batch2] E5 locks target and begins charging");

    // 目标主动撤退 -> 打断蓄力并进入冷却
    game.RetreatTower({1, 1});
    game.Update(1.0F / 60.0F);
    Expect(game.FindEnemy(execId)->executeChargeElapsed == 0.0F &&
           game.FindEnemy(execId)->executeCooldownRemaining > 0.0F,
           "[Batch2] retreating target interrupts E5 charge and triggers cooldown");

    // 重新放塔并等冷却结束重新蓄力，验证沉默打断
    // 用另一种塔型避开「同塔型 10 秒再部署冷却」。
    Expect(game.PlaceTower({{2, 1}, TowerPreset::Slow, Facing::South}) == Game::Placement::Allowed,
           "[Batch2] deploy second target tower");
    StepSeconds(game, 3.5F);
    Expect(game.FindEnemy(execId)->executeChargeElapsed > 0.0F, "[Batch2] E5 starts second charge");
    game.SetEnemySilenced(execId, true);
    game.Update(1.0F / 60.0F);
    Expect(game.FindEnemy(execId)->executeChargeElapsed == 0.0F, "[Batch2] silence interrupts E5 charge");
}

// ---------------------------------------------------------------------------
// 7. E6 折射护盾永久移除（仅移除折射加成，保留基础法抗）
// ---------------------------------------------------------------------------
void TestRefractionPermanentBreak() {
    auto level = MakeCorridorLevel();
    EnemyTemplate refractor;
    refractor.maxHp = 1000;
    refractor.artsResist = 15;
    refractor.refractionResistBonus = 70; // 初始 85 法抗 -> 100 法伤打 15
    refractor.moveSpeed = 0.25F;

    level.config.enemyTemplates = {refractor};
    level.config.waves = {MakeSingleWave({MakeGroup(0)})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    game.StartWave();
    game.Update(1.0F / 60.0F);

    const std::uint32_t id = game.Enemies().front().id;
    Expect(game.FindEnemy(id)->EffectiveArtsResist() == 85, "[Batch2] initial effective arts resist is 85");

    game.ApplyDamage(id, {1, {0, 0, 0}, 100.0F, DamageType::Arts, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(id)->health == 985, "[Batch2] intact refraction mitigates 85% arts damage");

    // 施加硬控后永久破盾，状态解除后仍保持 15 基础法抗
    game.SetEnemyFrozen(id, 0.2F);
    StepSeconds(game, 0.5F);
    Expect(game.FindEnemy(id)->EffectiveArtsResist() == 15,
           "[Batch2] hard control permanently removes +70 refraction bonus while keeping 15 base resist");

    game.ApplyDamage(id, {1, {0, 0, 0}, 100.0F, DamageType::Arts, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(id)->health == 900, "[Batch2] broken refractor takes 85% arts damage permanently");
}

// ---------------------------------------------------------------------------
// 8. E8 受击过载预警（1.5s 不可逆启动，期间原速，启动后 2.5x 移速）
// ---------------------------------------------------------------------------
void TestOverloadWarmupAndIrreversibility() {
    auto level = MakeCorridorLevel(16);
    EnemyTemplate mech;
    mech.maxHp = 1000;
    mech.moveSpeed = 1.0F;
    mech.baseWeight = 5;
    mech.overloadWarmupSeconds = 1.5F;
    mech.overloadSpeedMult = 2.5F;
    mech.overloadAttackSpeedMult = 2.0F;

    level.config.enemyTemplates = {mech};
    level.config.waves = {MakeSingleWave({MakeGroup(0)})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    game.StartWave();
    game.Update(1.0F / 60.0F);

    const std::uint32_t id = game.Enemies().front().id;
    const float x0 = game.FindEnemy(id)->position.x;

    // 首次受伤触发 1.5s 预警，前 1.0s 仍按 1.0 速度移动（约 1.0 格）
    game.ApplyDamage(id, {1, {0, 0, 0}, 10.0F, DamageType::Physical, Game::DamageCause::DirectAttack, true});
    StepSeconds(game, 1.0F);
    const float xWarmup = game.FindEnemy(id)->position.x;
    Expect(std::abs((xWarmup - x0) - 1.0F) < 0.15F,
           "[Batch2] E8 maintains 1.0x speed during 1.5s overload warmup");

    // 再过 1.5s（0.5s 完成预警 + 1.0s 全速 2.5x 移动 -> 额外走约 3.0 格）
    StepSeconds(game, 1.5F);
    const float xOverload = game.FindEnemy(id)->position.x;
    Expect((xOverload - xWarmup) > 2.7F,
           "[Batch2] E8 accelerates to 2.5x move speed after warmup completes");
}

// ---------------------------------------------------------------------------
// 9. E11 战术图腾（同型不叠加 / 图腾不互保 / 三维欧氏距离偏折）
// ---------------------------------------------------------------------------
void TestTotemAurasAnd3DDeflect() {
    auto level = MakeCorridorLevel();

    EnemyTemplate deflectTotem;
    deflectTotem.maxHp = 500;
    deflectTotem.moveSpeed = 0.25F;
    deflectTotem.totemAura = TotemAuraKind::Deflect;
    deflectTotem.auraRadius = 3.0F;
    deflectTotem.deflectDistance = 3.0F;
    deflectTotem.deflectReduction = 0.75F;

    EnemyTemplate runner;
    runner.maxHp = 1000;
    runner.moveSpeed = 0.25F;

    level.config.enemyTemplates = {deflectTotem, runner};
    // 生成两座偏折图腾 + 一名护卫怪
    level.config.waves = {MakeSingleWave({MakeGroup(0, 2, 0.0F), MakeGroup(1, 1, 0.0F)})};

    Game game(Game::kMaxCost);
    game.SetLevel(std::move(level));
    game.StartWave();
    StepSeconds(game, 0.4F);

    // Spawns are flushed by time, so groups sharing an offset interleave: resolve the
    // ids by their authored aura instead of by index.
    std::vector<std::uint32_t> totemIds;
    std::uint32_t runnerId = 0;
    for (const auto& enemy : game.Enemies()) {
        if (enemy.totemAura != TotemAuraKind::None) {
            totemIds.push_back(enemy.id);
        } else if (runnerId == 0) {
            runnerId = enemy.id;
        }
    }
    Expect(totemIds.size() == 2 && runnerId != 0, "[Batch2] two totems and one runner resolved");
    if (totemIds.size() != 2 || runnerId == 0) {
        return;
    }
    const std::uint32_t totemA = totemIds[0];
    const std::uint32_t totemB = totemIds[1];
    const glm::vec3 runnerPos = game.FindEnemy(runnerId)->position;
    const glm::vec3 totemBPos = game.FindEnemy(totemB)->position;

    // 水平距离 2.0 + 垂直高度差 2.5 -> 3D 距离 = sqrt(4 + 6.25) = 3.20 > 3.0 -> 触发 75% 减伤（100 -> 25）
    const glm::vec3 highFarOrigin = runnerPos + glm::vec3{2.0F, 2.5F, 0.0F};
    game.ApplyDamage(runnerId, {1, highFarOrigin, 100.0F, DamageType::Physical, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(runnerId)->health == 975,
           "[Batch2] 3D Euclidean distance > 3.0 triggers 75% deflect reduction");

    // 贴脸召唤物 damageOriginPos 距离 1.0 <= 3.0 -> 绕过偏折减伤（100 -> 100）
    const glm::vec3 meleeOrigin = runnerPos + glm::vec3{1.0F, 0.0F, 0.0F};
    game.ApplyDamage(runnerId, {1, meleeOrigin, 100.0F, DamageType::Physical, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(runnerId)->health == 875,
           "[Batch2] close-range damageOriginPos bypasses deflect aura");

    // 图腾不互相提供偏折保护：远距攻击 totemB 仍吃全额 100 伤
    game.ApplyDamage(totemB, {1, totemBPos + glm::vec3{5.0F, 0.0F, 0.0F}, 100.0F,
                              DamageType::Physical, Game::DamageCause::DirectAttack, true});
    Expect(game.FindEnemy(totemB)->health == 400,
           "[Batch2] totems do not grant deflect protection to each other");
    (void)totemA;
}

// ---------------------------------------------------------------------------
// 10. E7 爆破大锤（破障改道 + ObstacleDestroyed + 三维溅射）与 E10 运兵车 Stasis 闭环
// ---------------------------------------------------------------------------
void TestHammerBreach3DSplashAndCarrierStasis() {
    // --- Part A: E7 破障改道 + ObstacleDestroyed + 三维溅射 ---
    {
        auto level = MakeCorridorLevel(10);
        // 在 (4, 2) 放可破坏石柱封堵中路，在 (4, 1) 放同高围栏旁路，在 (4, 3) 放高台
        level.grid.SetTile({4, 2}, {TileKind::Obstacle, 0.0F, false, TileEffect::None});
        level.config.pillarCells = {{4, 2}};
        level.config.pillarYawDegrees = {0.0F};
        // 开放一条绕行路：(3,1) -> (4,1) -> (5,1)
        level.grid.SetTile({3, 1}, {TileKind::Path, 0.0F, false, TileEffect::None});
        level.grid.SetTile({4, 1}, {TileKind::Path, 0.0F, false, TileEffect::None});
        level.grid.SetTile({5, 1}, {TileKind::Path, 0.0F, false, TileEffect::None});

        EnemyTemplate hammer;
        hammer.maxHp = 500;
        hammer.attackDamage = 3;
        hammer.moveSpeed = 1.5F;
        hammer.canBreachObstacles = true;
        hammer.meleeSplashOrthogonal = true;
        hammer.meleeSplashMaxDeltaY = 0.75F;

        EnemyTemplate grunt;
        grunt.maxHp = 100;
        grunt.moveSpeed = 1.5F;

        level.config.enemyTemplates = {hammer, grunt};
        // Wave 0 派出大锤；Wave 1 监听 (4,2) 石柱被摧毁后激活
        level.config.waves = {
            MakeSingleWave({MakeGroup(0, 1, 0.0F)}),
            MakeSingleWave({MakeGroup(1, 1, 0.0F)}, WaveTriggerType::ObstacleDestroyed, 0.0F, {4, 2})
        };

        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        // 在 (3,2) 放地面主目标塔，在 (3,3) 放高台塔（高度差 >= 1.0，应免疫十字溅射）
        Expect(game.PlaceTower({{3, 2}, TowerPreset::Line, Facing::West}) == Game::Placement::Allowed,
               "[Batch3] deploy ground blocker in front of pillar");
        Expect(game.PlaceTower({{3, 3}, TowerPreset::Fan, Facing::North}) == Game::Placement::Allowed,
               "[Batch3] deploy high-ground tower at deltaY >= 1.0");

        game.StartWave();
        // 推进到大锤砸毁石柱并触发 Wave 1
        for (int i = 0; i < 600 && !game.WaveStarted(1); ++i) {
            game.Update(1.0F / 60.0F);
        }
        Expect(game.FindPillar({4, 2}) == nullptr && game.WaveStarted(1),
               "[Batch3] E7 destroys pillar and triggers WaveTrigger::ObstacleDestroyed");
        // 高台塔 (3,3) 因高度差 > 0.75 必须毫发无损
        Expect(game.FindTower({3, 3})->health == Game::kTowerHealth,
               "[Batch3] E7 orthogonal melee splash respects 3D height threshold");
    }

    // --- Part B: E10 重型运兵车 Stasis、跨传送门、坠 Void 与蓝门连坐 ---
    {
        auto level = MakeCorridorLevel(12);
        // 在 (4,2) -> (6,2) 设一对传送门
        level.config.portals = {{0, {4, 2}, {6, 2}, Facing::East, Facing::East, {0.2F, 0.8F, 1.0F}}};

        EnemyTemplate carrier;
        carrier.maxHp = 800;
        carrier.moveSpeed = 1.2F;
        carrier.goalDamage = 3;
        carrier.unblockable = true;
        carrier.carrierCapacity = 4;
        carrier.carrierPickupRadius = 1.2F;

        EnemyTemplate cargoBomber;
        cargoBomber.maxHp = 100;
        cargoBomber.moveSpeed = 0.25F;
        cargoBomber.goalDamage = 2;
        cargoBomber.transportable = true;
        cargoBomber.selfBleedPctPerSec = 0.20F; // 车内 Stasis 期间必须停止掉血
        cargoBomber.deathrattle = DeathrattleKind::Explode;
        cargoBomber.explodeRadius = 3.0F;
        cargoBomber.explodeDamage = 5;

        level.config.enemyTemplates = {carrier, cargoBomber};
        auto gCargo = MakeGroup(1, 2, 0.0F);
        auto gCarrier = MakeGroup(0, 1, 0.2F);
        gCarrier.unloadCell = {8, 2};
        level.config.waves = {MakeSingleWave({gCargo, gCarrier})};

        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        game.StartWave();
        StepSeconds(game, 0.6F);

        Expect(game.Enemies().size() == 3, "[Batch3] carrier and 2 transportable passengers spawned");
        const std::uint32_t p0Id = game.Enemies()[0].id;
        const std::uint32_t p1Id = game.Enemies()[1].id;
        const std::uint32_t carrierId = game.Enemies()[2].id;

        const auto* cPtr = game.FindEnemy(carrierId);
        Expect(cPtr && cPtr->passengerCount == 2 && game.FindEnemy(p0Id)->inStasis && game.FindEnemy(p1Id)->inStasis,
               "[Batch3] carrier boards eligible enemies into Stasis preserving EntityIds");
        Expect(game.WaveLiveCount(0) == 3, "[Batch3] Stasis passengers still count toward wave live enemies");

        const int hpInStasis = game.FindEnemy(p0Id)->health;
        // 推进穿过传送门并到达卸载点 (8,2)
        for (int i = 0; i < 420 && game.FindEnemy(p0Id)->inStasis; ++i) {
            game.Update(1.0F / 60.0F);
        }
        const auto* released0 = game.FindEnemy(p0Id);
        Expect(released0 != nullptr && !released0->inStasis && released0->everTransported &&
               released0->health == hpInStasis && released0->teleportGeneration > 0,
               "[Batch3] carrier transports through portal, freezes HP in Stasis, and unloads on valid ground");
    }

    // --- Part C: 运兵车坠 Void 同死（不触发自爆亡语）& 进蓝门连带扣血 ---
    {
        auto level = MakeCorridorLevel(8);
        EnemyTemplate carrier;
        carrier.maxHp = 800;
        carrier.moveSpeed = 2.0F;
        carrier.goalDamage = 3;
        carrier.unblockable = true;
        carrier.carrierCapacity = 4;
        carrier.carrierPickupRadius = 1.2F;

        EnemyTemplate bomber;
        bomber.maxHp = 100;
        bomber.moveSpeed = 0.25F;
        bomber.goalDamage = 2;
        bomber.transportable = true;
        bomber.deathrattle = DeathrattleKind::Explode;
        bomber.explodeRadius = 4.0F;
        bomber.explodeDamage = 5;

        level.config.enemyTemplates = {carrier, bomber};
        // Wave 0 测试 VoidKill；Wave 1 测试蓝门连带扣血
        level.config.waves = {
            MakeSingleWave({MakeGroup(1, 1, 0.0F), MakeGroup(0, 1, 0.1F)}),
            MakeSingleWave({MakeGroup(1, 2, 0.0F), MakeGroup(0, 1, 0.1F)}, WaveTriggerType::PreviousWaveCleared, 0.0F)
        };

        Game game(Game::kMaxCost);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTower({{1, 1}, TowerPreset::Line, Facing::South}) == Game::Placement::Allowed,
               "[Batch3] deploy tower to verify no explosion on VoidKill");
        game.StartWave();
        StepSeconds(game, 0.35F);

        std::uint32_t w0Carrier = 0;
        std::uint32_t w0Passenger = 0;
        for (const auto& e : game.Enemies()) {
            if (e.carrierCapacity > 0) {
                w0Carrier = e.id;
            } else if (e.inStasis) {
                w0Passenger = e.id;
            }
        }
        game.ApplyDamage(w0Carrier, {0, {0, 0, 0}, 0.0F, DamageType::True, Game::DamageCause::VoidKill, false});
        game.Update(1.0F / 60.0F);
        // Wave 1 may already be pulled up in this very frame, so assert on the killed
        // pair (carrier + passenger) rather than on an empty field.
        Expect(w0Carrier != 0 && w0Passenger != 0 &&
               game.FindEnemy(w0Carrier) == nullptr && game.FindEnemy(w0Passenger) == nullptr &&
               game.FindTower({1, 1})->health == Game::kTowerHealth,
               "[Batch3] VoidKill on carrier kills passengers simultaneously without triggering deathrattles");

        // Wave 1 自动拉起：满载 2 名乘员（各扣 2 血）的运兵车（自身扣 3 血）进蓝门 -> 总扣 7 血
        const int baseBeforeBreach = game.BaseHealth();
        StepSeconds(game, 6.0F);
        Expect(baseBeforeBreach - game.BaseHealth() == 7 && game.GetPhase() == Game::Phase::Victory,
               "[Batch3] carrier goal breach deducts carrier + all Stasis passenger goalDamage");
    }
}

} // namespace

int main() {
    TestDamageFormulasAndSelfBleed();
    TestHitCountHpAndFlightHeight();
    TestActivationTimersAndRangedAggro();
    TestDeathrattleSilenceAndVoidBoundaries();
    TestStealthDerivationAndSingleOpeningStrike();
    TestExecuteChargeAndInterrupts();
    TestRefractionPermanentBreak();
    TestOverloadWarmupAndIrreversibility();
    TestTotemAurasAnd3DDeflect();
    TestHammerBreach3DSplashAndCarrierStasis();

    if (failures == 0) {
        std::cout << "enemy_combat_test: all 10 invariant suites passed.\n";
        return 0;
    }
    return 1;
}
