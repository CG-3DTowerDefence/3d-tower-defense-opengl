// 第三步验收：M1 8 职业最小实战闭环的四条跨系统链路（全程零 GL）。
#include "Game.h"
#include "TowerRangePreview.h"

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

// 水平直道：z=2 为走廊，z=1 为平地部署带，z=3 为高台部署带。
LevelData MakeCorridorLevel(int cols = 12) {
    const MapGrid classic = CreateLevelMap(LevelId::Classic);
    const Tile highSample = classic.At({2, 4});
    const Tile flatSample = classic.At({1, 4});

    LevelData level{GetLevelConfig(LevelId::Classic), MapGrid{cols, 5, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;

    cfg.id = LevelId::Custom;
    cfg.customId = "tower_m1_unit";
    cfg.name = "TowerM1Unit";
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

EnemyTemplate MakeDummy(float maxHp, float speed, int attack = 1) {
    EnemyTemplate tpl;
    tpl.maxHp = static_cast<int>(maxHp);
    tpl.moveSpeed = speed;
    tpl.attackDamage = attack;
    return tpl;
}

// ---------------------------------------------------------------------------
// 1. 近卫收刀解绑：0 阻挡 -> 开大 2 阻挡 -> 10s 收刀后归 0 且敌人恢复寻路
// ---------------------------------------------------------------------------
void TestGuardBlockRelease() {
    auto level = MakeCorridorLevel(12);
    // 0.4 格/s：约 7.5s 抵达 (3,2)，把"被阻挡 -> 收刀"窗口压到 3s 以内，
    // 避免 2 名近战在 10s 技能期内把 10 血的近卫打死（测试关注阻挡而非坦克能力）。
    level.config.enemyTemplates = {MakeDummy(1000.0F, 0.4F)};
    WaveSpawnGroup group;
    group.count = 2;
    group.intervalSeconds = 0.2F;
    group.enemyTemplateId = 0;
    Wave wave;
    wave.name = "Guard";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.trigger.delaySeconds = 0.0F;
    wave.groups = {group};
    level.config.waves = {wave};

    Game game(30);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Guard, Facing::South) == Game::Placement::Allowed,
           "[M1] guard deploys on a ground path tile");

    const Game::Tower* guard = game.FindTower({3, 2});
    Expect(guard != nullptr && Game::IsTowerM1(*guard), "[M1] guard tower is on the M1 combat path");
    Expect(game.TowerBlockCapacity(*guard) == 0, "[M1] guard blocks nothing outside its skill");

    game.StartWave();
    StepSeconds(game, 0.1F);
    Expect(game.SetTowerSp({3, 2}, 100.0F) && game.ActivateTowerSkillM1({3, 2}),
           "[M1] guard skill activates with full sword intent");
    StepSeconds(game, 0.5F);
    Expect(game.FindTower({3, 2})->combat.skillActive, "[M1] guard skill becomes active after the 10f cast");
    Expect(game.TowerBlockCapacity(*game.FindTower({3, 2})) == 2,
           "[M1] active guard skill raises ground blocking from 0 to 2");

    // 敌人 0.4 格/s 从 (0,2) 出发，约 7.5s 抵达 (3,2)
    StepSeconds(game, 8.2F);
    Expect(game.BlockedCount({3, 2}) == 2, "[M1] guard blocks both enemies while the skill is up");

    // 10s 技能结束 -> 收刀立刻解绑阻挡
    StepSeconds(game, 2.6F);
    const Game::Tower* after = game.FindTower({3, 2});
    Expect(after != nullptr && !after->combat.skillActive, "[M1] guard skill expires after 10s");
    if (after != nullptr) {
        Expect(game.TowerBlockCapacity(*after) == 0, "[M1] guard blocking drops back to 0");
    }
    Expect(game.BlockedCount({3, 2}) == 0, "[M1] sheathing the blade releases both blocked enemies");

    std::vector<glm::vec3> before;
    for (const Game::Enemy& enemy : game.Enemies()) {
        before.push_back(enemy.position);
    }
    StepSeconds(game, 1.0F);
    Expect(game.Enemies().size() == before.size(), "[M1] released enemies stay alive");
    float moved = 0.0F;
    for (std::size_t i = 0; i < before.size() && i < game.Enemies().size(); ++i) {
        moved = std::max(moved, std::abs(game.Enemies()[i].position.x - before[i].x));
    }
    Expect(moved > 0.2F, "[M1] released enemies resume pathing immediately");
}

// ---------------------------------------------------------------------------
// 2. 医疗白名单 + 17f 复核：只奶友方塔，且结算帧转向最低 HP%
// ---------------------------------------------------------------------------
void TestMedicWhitelistAndRecheck() {
    auto level = MakeCorridorLevel(12);
    level.config.enemyTemplates = {MakeDummy(1000.0F, 0.25F, 1)};
    WaveSpawnGroup group;
    group.count = 1;
    group.enemyTemplateId = 0;
    Wave wave;
    wave.name = "Medic";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.groups = {group};
    level.config.waves = {wave};

    Game game(40);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({3, 3}, td::TowerClass::Medic, Facing::South) == Game::Placement::Allowed,
           "[M1] medic deploys on high ground");
    Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Defender, Facing::South) == Game::Placement::Allowed,
           "[M1] defender deploys on the corridor");
    Expect(game.PlaceTowerM1({4, 2}, td::TowerClass::Vanguard, Facing::South) == Game::Placement::Allowed,
           "[M1] vanguard deploys on the corridor");

    game.SetTowerHealth({3, 2}, 3);  // 30%
    game.SetTowerHealth({4, 2}, 4);  // 40%
    game.StartWave();
    StepSeconds(game, 0.9F);         // 17f 触发帧 0.567s

    Expect(game.FindTower({3, 2})->health == 6,
           "[M1] medic heals the lowest-HP% friendly tower at the 17f resolve frame");
    Expect(game.FindTower({4, 2})->health == 4,
           "[M1] other damaged towers are untouched by a single-target heal");
    Expect(game.FindTower({3, 3})->health == Game::kTowerHealth,
           "[M1] medic never heals itself for free");

    // 复核：把重装奶满后，下一次结算必须自动转向次低血量的先锋
    game.SetTowerHealth({3, 2}, Game::kTowerHealth);
    // 医疗自身节奏是"1.4s 攻击轨 + 1.4s 冷却"，等到下一次 17f 结算帧。
    for (int i = 0; i < 300 && game.FindTower({4, 2})->health == 4; ++i) {
        game.Update(1.0F / 60.0F);
    }
    Expect(game.FindTower({4, 2})->health > 4,
           "[M1] 17f recheck retargets the next lowest-HP friendly tower");

    // 白名单：治疗只会抬升友方塔血量，任何敌人血量都不会因医疗而上升
    bool enemyHealthRose = false;
    std::vector<int> lastHealth;
    for (const Game::Enemy& enemy : game.Enemies()) {
        lastHealth.push_back(enemy.health);
    }
    for (int i = 0; i < 180; ++i) {
        game.Update(1.0F / 60.0F);
        const auto& enemies = game.Enemies();
        if (enemies.size() != lastHealth.size()) {
            lastHealth.clear();
            for (const Game::Enemy& enemy : enemies) {
                lastHealth.push_back(enemy.health);
            }
            continue;
        }
        for (std::size_t k = 0; k < enemies.size(); ++k) {
            if (enemies[k].health > lastHealth[k]) {
                enemyHealthRose = true;
            }
            lastHealth[k] = enemies[k].health;
        }
    }
    Expect(!enemyHealthRose, "[M1] medic whitelist never heals enemies");
}

// ---------------------------------------------------------------------------
// 3. 先锋悬赏闭环：标记 -> 狙击击杀 -> 费用 +2
// ---------------------------------------------------------------------------
void TestVanguardBounty() {
    auto level = MakeCorridorLevel(12);
    level.config.enemyTemplates = {MakeDummy(1000.0F, 0.5F, 1)};
    WaveSpawnGroup group;
    group.count = 1;
    group.enemyTemplateId = 0;
    Wave wave;
    wave.name = "Bounty";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.groups = {group};
    level.config.waves = {wave};

    Game game(30);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({1, 2}, td::TowerClass::Vanguard, Facing::West) == Game::Placement::Allowed,
           "[M1] vanguard deploys on the corridor");
    game.StartWave();

    std::uint32_t targetId = 0;
    for (int i = 0; i < 120 && targetId == 0; ++i) {
        game.Update(1.0F / 60.0F);
        for (const Game::Enemy& enemy : game.Enemies()) {
            if (enemy.HasBounty()) targetId = enemy.id;
        }
    }
    Expect(targetId != 0, "[M1] vanguard slam marks a target with the phantom-horse bounty");

    // 悬赏结算窗口内不应跨过费用自然回复的整数边界（progress 停在 ~0.5s）
    const int costBefore = game.Cost();
    game.ApplyDamage(targetId, {0, {0, 0, 0}, 9999.0F, DamageType::True,
                                Game::DamageCause::DirectAttack, true});
    game.Update(1.0F / 60.0F);
    Expect(game.FindEnemy(targetId) == nullptr, "[M1] marked target is dead");
    Expect(game.Cost() - costBefore == 2, "[M1] killing a marked enemy refunds exactly +2 cost");
}

// ---------------------------------------------------------------------------
// 4. 特种轴向推离 + Void 地形杀（飞行单位不触发坠落杀）
// ---------------------------------------------------------------------------
void TestSpecialistPushIntoVoid() {
    auto level = MakeCorridorLevel(10);
    // 特种正北一格挖空成 Void：被阻挡的敌人会被沿部署轴推进去。
    level.grid.SetTile({4, 1}, {TileKind::Void, 0.0F, false, TileEffect::None});

    EnemyTemplate walker = MakeDummy(500.0F, 1.0F, 1);
    EnemyTemplate flyer = MakeDummy(500.0F, 1.0F, 1);
    flyer.isFlying = true;
    level.config.enemyTemplates = {walker, flyer};

    WaveSpawnGroup ground;
    ground.count = 2;
    ground.intervalSeconds = 0.2F;
    ground.enemyTemplateId = 0;
    WaveSpawnGroup air;
    air.count = 1;
    air.enemyTemplateId = 1;
    air.spawnType = SpawnSourceType::Air;
    Wave wave;
    wave.name = "Specialist";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.groups = {ground, air};
    level.config.waves = {wave};

    Game game(30);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({4, 2}, td::TowerClass::Specialist, Facing::North) == Game::Placement::Allowed,
           "[M1] specialist deploys on the corridor");

    game.StartWave();
    StepSeconds(game, 2.0F);
    Expect(game.Enemies().size() == 3, "[M1] two walkers and one flyer spawned");

    // 步行单位被阻挡后沿轴向推进 Void 并被地形杀；飞行单位免疫坠坑。
    StepSeconds(game, 6.0F);
    int walkersLeft = 0;
    int flyersLeft = 0;
    for (const Game::Enemy& enemy : game.Enemies()) {
        if (enemy.isFlying) {
            ++flyersLeft;
        } else {
            ++walkersLeft;
        }
    }
    Expect(walkersLeft == 0, "[M1] specialist push knocks both walkers into the Void");
    Expect(flyersLeft == 1, "[M1] flying units are never knocked into the Void");
}

// ---------------------------------------------------------------------------
// 5. 实际水平射程投影到格心后的边界和朝向
// ---------------------------------------------------------------------------
void TestTowerRangeContract() {
    std::vector<TileCoord> primary;
    std::vector<TileCoord> secondary;
    const TileCoord origin{5, 5};
    const Facing facing = Facing::East;

    auto collect = [&](td::TowerClass cls, td::TowerMode mode) {
        CollectTowerRangeCells(cls, mode, origin, facing, primary, secondary);
    };
    const auto covers = [](const std::vector<TileCoord>& cells, TileCoord cell) {
        return std::find(cells.begin(), cells.end(), cell) != cells.end();
    };

    collect(td::TowerClass::Medic, td::TowerMode::Default);
    Expect(primary.size() == 12 && covers(primary, {4, 4}) && covers(primary, {7, 6}) &&
           !covers(primary, {3, 5}) && !covers(primary, {8, 5}),
           "[M1] medic projection uses the directional 3x4 (back 1 + self + front 2) grid");
    Expect(secondary.empty(), "[M1] medic has no secondary band");

    collect(td::TowerClass::Supporter, td::TowerMode::Supporter_Silence);
    Expect(primary.size() == 13 && covers(primary, {7, 5}) && covers(primary, {5, 3}) &&
           !covers(primary, {7, 6}),
           "[M1] supporter attacks use the fixed 13-cell diamond");

    collect(td::TowerClass::Specialist, td::TowerMode::Specialist_Push);
    Expect(primary.size() == 3 && covers(primary, {5, 5}) && covers(primary, {7, 5}) &&
           !covers(primary, {8, 5}) && !covers(primary, {6, 4}),
           "[M1] specialist push uses a 3-cell forward line");
    collect(td::TowerClass::Specialist, td::TowerMode::Specialist_Pull);
    Expect(primary.size() == 4 && covers(primary, {5, 5}) && covers(primary, {8, 5}) &&
           !covers(primary, {9, 5}) && !covers(primary, {6, 4}),
           "[M1] specialist pull uses a 4-cell forward line");
    CollectTowerRangeCells(td::TowerClass::Specialist, td::TowerMode::Specialist_Push,
                           origin, facing, primary, secondary, true);
    Expect(primary.size() == 9 && covers(primary, {4, 4}) && covers(primary, {6, 6}),
           "[M1] specialist skill expands to a centered 3x3 field");

    collect(td::TowerClass::Sniper, td::TowerMode::Sniper_Fan);
    Expect(primary.size() == 11 && covers(primary, {5, 4}) && covers(primary, {7, 3}) &&
           covers(primary, {7, 7}) && !covers(primary, {6, 3}) && !covers(primary, {8, 5}),
           "[M1] fan preview follows the near-wide fan grid");
    collect(td::TowerClass::Sniper, td::TowerMode::Sniper_Precision);
    Expect(primary.size() == 12 && covers(primary, {5, 5}) && covers(primary, {8, 4}) &&
           !covers(primary, {4, 5}) && !covers(primary, {9, 5}),
           "[M1] precision preview uses the forward 3x4 grid");
    collect(td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce);
    Expect(primary.size() == 6 && primary.front() == TileCoord{5, 5} && primary.back() == TileCoord{10, 5},
           "[M1] pierce preview covers self plus five cells along the deployment axis");
    CollectTowerRangeCells(td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce,
                           origin, Facing::North, primary, secondary, true);
    Expect(primary.size() == 9 && primary.front() == TileCoord{5, 5} && primary.back() == TileCoord{5, -3},
           "[M1] overloaded pierce extends the rotated axis to self plus eight cells");

    collect(td::TowerClass::Vanguard, td::TowerMode::Default);
    Expect(primary.size() == 2 && covers(primary, {5, 5}) && covers(primary, {6, 5}) &&
           !covers(primary, {7, 5}),
           "[M1] vanguard preview covers self and one tile ahead");

    collect(td::TowerClass::Defender, td::TowerMode::Default);
    Expect(primary.size() == 2 && covers(primary, {5, 5}) && covers(primary, {6, 5}),
           "[M1] defender normal preview covers self and one tile ahead");
    CollectTowerRangeCells(td::TowerClass::Defender, td::TowerMode::Default,
                           origin, facing, primary, secondary, true);
    Expect(primary.size() == 9, "[M1] defender skill preview is a 3x3 field around itself");

}

void TestClassTacticsDuringBuild() {
    Game game;
    game.SetLevel(MakeCorridorLevel());
    const TileCoord first{3, 1};
    const TileCoord second{4, 1};
    Expect(game.PlaceTowerM1(first, td::TowerClass::Specialist, Facing::East) == Game::Placement::Allowed &&
           game.PlaceTowerM1(second, td::TowerClass::Defender, Facing::East) == Game::Placement::Allowed,
           "[M1] deploy two adjacent classes in build phase");
    Expect(game.SwitchTowerModeM1(first, td::TowerMode::Specialist_Pull),
           "[M1] specialist switches mode during build");
    StepSeconds(game, 1.6F);
    const auto* tower = game.FindTower(first);
    Expect(tower && tower->combat.state == td::TowerState::Idle &&
           tower->combat.modeSwitchCdSec == 0.0F && tower->combat.sp == 0.0F,
           "[M1] build phase advances mode and cooldown without granting SP");
    Expect(game.RetreatTower(first), "[M1] retreat the first of two distinct classes");
    Expect(game.GetRedeploySnapshotM1(td::TowerClass::Specialist).remainingSec > 0.0F &&
           game.GetRedeploySnapshotM1(td::TowerClass::Defender).remainingSec == 0.0F,
           "[M1] erasing a tower must cool down its own class, not the next vector entry");
}

} // namespace

int main() {
    TestGuardBlockRelease();
    TestMedicWhitelistAndRecheck();
    TestVanguardBounty();
    TestSpecialistPushIntoVoid();
    TestTowerRangeContract();
    TestClassTacticsDuringBuild();

    if (failures == 0) {
        std::cout << "tower_m1_loop_test: 4 M1 integration chains passed.\n";
        return 0;
    }
    return 1;
}
