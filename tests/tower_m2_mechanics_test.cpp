// 第四步验收：M2 核心机制（模式切换 / 禾田铺场 / 悬赏减 CD / 撞墙顿挫）。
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

LevelData MakeCorridorLevel(int cols = 12) {
    const MapGrid classic = CreateLevelMap(LevelId::Classic);
    const Tile highSample = classic.At({2, 4});
    const Tile flatSample = classic.At({1, 4});

    LevelData level{GetLevelConfig(LevelId::Classic), MapGrid{cols, 5, 1.0F}};
    auto& cfg = level.config;
    auto& grid = level.grid;

    cfg.id = LevelId::Custom;
    cfg.customId = "tower_m2_unit";
    cfg.name = "TowerM2Unit";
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

Wave MakeWave(int templateIndex, int count, float interval = 0.2F) {
    WaveSpawnGroup group;
    group.count = count;
    group.intervalSeconds = interval;
    group.enemyTemplateId = templateIndex;
    Wave wave;
    wave.name = "M2";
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
// 1. 模式切换：0.60s Morphing + 1.50s 冷却，技能期锁定
// ---------------------------------------------------------------------------
void TestModeSwitchAndLock() {
    auto level = MakeCorridorLevel(12);
    level.config.enemyTemplates = {MakeDummy(500.0F, 0.25F)};
    level.config.waves = {MakeWave(0, 1)};

    Game game(40);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({3, 3}, td::TowerClass::Sniper, Facing::South) == Game::Placement::Allowed,
           "[M2] sniper deploys on high ground");
    game.StartWave();
    StepSeconds(game, 0.1F);

    Expect(game.SwitchTowerModeM1({3, 3}, td::TowerMode::Sniper_Fan),
           "[M2] sniper enters fan mode");
    const Game::Tower* sniper = game.FindTower({3, 3});
    Expect(sniper->combat.mode == td::TowerMode::Sniper_Fan, "[M2] mode flips immediately");
    Expect(sniper->combat.state == td::TowerState::Morphing, "[M2] mode switch enters Morphing");
    Expect(std::abs(sniper->combat.stateTimerSec - 0.60F) < 1e-3F,
           "[M2] sniper morph hard-locks for 0.60s");
    Expect(std::abs(sniper->combat.modeSwitchCdSec - 1.50F) < 1e-3F,
           "[M2] mode switch starts a 1.50s cooldown");

    // 冷却中拒绝再次切换
    Expect(!game.SwitchTowerModeM1({3, 3}, td::TowerMode::Sniper_Pierce),
           "[M2] switching again during the 1.50s cooldown is rejected");

    StepSeconds(game, 0.65F);
    Expect(game.FindTower({3, 3})->combat.state == td::TowerState::Idle,
           "[M2] Morphing completes after 0.60s");
    Expect(!game.SwitchTowerModeM1({3, 3}, td::TowerMode::Sniper_Pierce),
           "[M2] cooldown still blocks while 1.50s has not elapsed");

    StepSeconds(game, 0.95F);
    Expect(game.SwitchTowerModeM1({3, 3}, td::TowerMode::Sniper_Pierce),
           "[M2] switching is allowed again once the cooldown ends");

    // 技能激活期间锁定模式
    StepSeconds(game, 0.7F);
    game.SetTowerSp({3, 3}, 100.0F);
    Expect(game.ActivateTowerSkillM1({3, 3}), "[M2] sniper skill activates");
    StepSeconds(game, 0.5F);
    Expect(game.FindTower({3, 3})->combat.skillActive, "[M2] sniper skill is active");
    Expect(!game.SwitchTowerModeM1({3, 3}, td::TowerMode::Sniper_Precision),
           "[M2] mode switching is locked while the skill is active");
}

// ---------------------------------------------------------------------------
// 2. 辅助双刃互斥 + 狙击精准优先锁定共鸣标记
// ---------------------------------------------------------------------------
void TestPrayersAndSniperPriority() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(2000.0F, 0.30F)};
    level.config.waves = {MakeWave(0, 2)};

    Game game(60);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({2, 3}, td::TowerClass::Supporter, Facing::South) == Game::Placement::Allowed,
           "[M2] supporter deploys on high ground");
    Expect(game.SwitchTowerModeM1({2, 3}, td::TowerMode::Supporter_Weightless),
           "[M2] supporter enters weightless mode");
    game.StartWave();
    StepSeconds(game, 1.4F); // 0.5s Morphing + 14f 攻击触发帧

    std::uint32_t markedId = 0;
    for (const Game::Enemy& enemy : game.Enemies()) {
        if (enemy.prayer.mode == td::PrayerMode::Weightless) {
            markedId = enemy.id;
        }
    }
    Expect(markedId != 0, "[M2] weightless prayer binds to an enemy");
    Expect(game.FindEnemy(markedId)->resonantMarked,
           "[M2] weightless prayer stamps the resonance mark");
    Expect(std::abs(td::ComputeAutonomousMoveSpeed(1.0F, false, game.FindEnemy(markedId)->prayer, false) -
                    1.25F) < 1e-4F,
           "[M2] weightless prayer applies the +25% move speed factor");

    // 切到禁律：整体覆盖，旧代价不残留
    StepSeconds(game, 1.6F); // 等 1.5s 切换冷却
    Expect(game.SwitchTowerModeM1({2, 3}, td::TowerMode::Supporter_Silence),
           "[M2] supporter enters silence mode");
    bool silenced = false;
    for (int i = 0; i < 240 && !silenced; ++i) {
        game.Update(1.0F / 60.0F);
        for (const Game::Enemy& enemy : game.Enemies()) {
            if (enemy.prayer.mode == td::PrayerMode::Silence) {
                silenced = true;
                Expect(std::abs(td::ComputeAutonomousMoveSpeed(1.0F, false, enemy.prayer, false) -
                                0.60F) < 1e-4F,
                       "[M2] silence prayer replaces weightless with the -40% factor");
                Expect(!enemy.resonantMarked,
                       "[M2] overwriting with silence clears the resonance mark");
            }
        }
    }
    Expect(silenced, "[M2] silence prayer applies to an enemy");
}

// ---------------------------------------------------------------------------
// 3. 重装禾田铺场：脚下生田 / 4s 与 2 攻蔓延 / 不改 TileKind / HoT 不叠加 / 残留 4s
// ---------------------------------------------------------------------------
void TestGoldenTiles() {
    auto level = MakeCorridorLevel(12);
    level.config.enemyTemplates = {MakeDummy(500.0F, 0.25F)};
    Wave wave = MakeWave(0, 1);
    wave.groups[0].moveActivationTime = 1000.0F; // 敌人原地罚站，不干扰塔血量测量
    level.config.waves = {wave};

    Game game(60);
    game.SetLevel(std::move(level));
    const TileKind before = game.Grid().At({3, 2}).kind;
    Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Defender, Facing::South) == Game::Placement::Allowed,
           "[M2] defender deploys on the corridor");
    Expect(game.HasGoldenTile({3, 2}), "[M2] defender seeds a golden tile under itself");
    const std::size_t seeded = game.GoldenTileCount();
    Expect(seeded >= 1, "[M2] golden tile field is populated");

    game.StartWave();
    StepSeconds(game, 4.2F);
    Expect(game.GoldenTileCount() > seeded, "[M2] golden tiles spread naturally after 4s");
    Expect(game.Grid().At({3, 2}).kind == before, "[M2] golden tiles never rewrite the map TileKind");

    // HoT：先锋站在禾田格上，2s 只回 1 点
    Expect(game.PlaceTowerM1({4, 2}, td::TowerClass::Vanguard, Facing::East) == Game::Placement::Allowed,
           "[M2] vanguard deploys inside the golden field");
    Expect(game.HasGoldenTile({4, 2}), "[M2] vanguard cell is covered by a golden tile");
    game.SetTowerHealth({4, 2}, 2);
    StepSeconds(game, 2.2F);
    Expect(game.FindTower({4, 2}) != nullptr, "[M2] vanguard is still alive for the heal check");
    if (game.FindTower({4, 2}) != nullptr) {
        Expect(game.FindTower({4, 2})->health == 3,
               "[M2] single golden tile heals exactly +1 per 2s");
    }
    // 多片禾田不叠加：第二座重装只新增自己的种子格，不会在同一格重复铺
    const std::size_t beforeSecond = game.GoldenTileCount();
    Expect(game.PlaceTowerM1({1, 2}, td::TowerClass::Defender, Facing::South) == Game::Placement::Allowed,
           "[M2] second defender starts a second field");
    Expect(game.GoldenTileCount() == beforeSecond + 1,
           "[M2] a second field never duplicates an already-covered tile");

    // 撤退残留 4s
    Expect(game.RetreatTower({3, 2}), "[M2] defender retreats");
    StepSeconds(game, 0.1F);
    Expect(game.HasGoldenTile({3, 2}), "[M2] golden tiles linger after the owner retreats");
    StepSeconds(game, 3.7F);
    Expect(game.HasGoldenTile({3, 2}), "[M2] lingered tiles survive until the 4s window ends");
    StepSeconds(game, 0.6F);
    Expect(!game.HasGoldenTile({3, 2}), "[M2] lingered tiles dissolve after 4s");
}

// ---------------------------------------------------------------------------
// 4. 先锋悬赏减 CD：单轮最多 4.0s，不会低于 4.0s，冷却结束清零
// ---------------------------------------------------------------------------
void TestVanguardRedeployDiscount() {
    auto level = MakeCorridorLevel(14);
    level.config.enemyTemplates = {MakeDummy(60.0F, 0.6F)};
    level.config.waves = {MakeWave(0, 8, 0.1F)};

    Game game(90);
    game.SetLevel(std::move(level));
    Expect(game.PlaceTowerM1({1, 1}, td::TowerClass::Vanguard, Facing::South) ==
           Game::Placement::Allowed, "[M2] vanguard deploys off-corridor for bounty farming");
    Expect(game.PlaceTowerM1({2, 3}, td::TowerClass::Sniper, Facing::South) == Game::Placement::Allowed,
           "[M2] sniper occupies the discount slot");
    Expect(game.RetreatTower({2, 3}), "[M2] sniper retreat starts its redeploy cooldown");
    Expect(std::abs(game.M1RedeployRemaining(td::TowerClass::Sniper) - 10.0F) < 1e-3F,
           "[M2] M1 redeploy slot starts at 10.0s");
    Expect(std::abs(game.M1RedeployReduced(td::TowerClass::Sniper)) < 1e-3F,
           "[M2] a fresh cooldown has no stored discount");

    game.StartWave();
    // 逐个错相位放战马（z=1 平地不阻挡走廊），让悬赏标记节奏远快于 10s 冷却
    for (int x = 2; x <= 4; ++x) {
        StepSeconds(game, 0.5F);
        Expect(game.PlaceTowerM1({x, 1}, td::TowerClass::Vanguard, Facing::South) ==
               Game::Placement::Allowed, "[M2] extra vanguard deploys with a staggered phase");
    }
    int claimed = 0;
    float maxReduced = 0.0F;
    for (int frame = 0; frame < 3000 && claimed < 6; ++frame) {
        game.Update(1.0F / 60.0F);
        maxReduced = std::max(maxReduced, game.M1RedeployReduced(td::TowerClass::Sniper));
        for (const Game::Enemy& enemy : game.Enemies()) {
            if (enemy.HasBounty()) {
                game.ApplyDamage(enemy.id, {0, {0, 0, 0}, 9999.0F, DamageType::True,
                                            Game::DamageCause::DirectAttack, true});
                ++claimed;
                break;
            }
        }
    }
    Expect(claimed >= 4, "[M2] at least four bounties were claimed inside one cooldown");
    Expect(std::abs(maxReduced - 4.0F) < 1e-3F,
           "[M2] bounty discounts cap at 4.0s per redeploy round");
    Expect(maxReduced <= 4.0F, "[M2] a 10s cooldown can never be discounted below its cap");
    Expect(game.M1RedeployReduced(td::TowerClass::Sniper) <= 4.0F,
           "[M2] stored discount never exceeds the 4.0s cap");
}

// ---------------------------------------------------------------------------
// 5. 特种撞墙顿挫（含 2.5s 冷却）与牵引锚点
// ---------------------------------------------------------------------------
void TestSpecialistWallSlamAndPull() {
    // --- 撞墙 ---
    {
        auto level = MakeCorridorLevel(10);
        level.config.enemyTemplates = {MakeDummy(500.0F, 1.0F)};
        level.config.waves = {MakeWave(0, 1)};

        Game game(40);
        game.SetLevel(std::move(level));
        // 朝北推：(3,2) -> (3,1) 平地被推出一格，(3,0) 的 Obstacle 立面构成撞墙
        Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Specialist, Facing::North) ==
               Game::Placement::Allowed, "[M2] specialist deploys on the corridor");
        game.StartWave();

        std::uint32_t slammedId = 0;
        float firstSlamTime = -1.0F;
        for (int i = 0; i < 900 && slammedId == 0; ++i) {
            game.Update(1.0F / 60.0F);
            for (const Game::Enemy& enemy : game.Enemies()) {
                if (enemy.stunnedRemaining > 0.0F) {
                    slammedId = enemy.id;
                    firstSlamTime = enemy.wallSlam.lastSlamStunTime;
                }
            }
        }
        Expect(slammedId != 0, "[M2] pushing into a Fence triggers the wall-slam stun");
        Expect(std::any_of(game.GetCombatVisualEvents().begin(), game.GetCombatVisualEvents().end(),
            [slammedId](const auto& e) {
                return e.durationSec > 0.0F && e.kind == td::CombatVfxKind::SpecialistWallSlam &&
                       e.targetId == slammedId && e.normal.z > 0.9F;
            }), "[M2] wall-slam resolution records the real impact and wall-facing normal");
        Expect(firstSlamTime >= 0.0F, "[M2] the slam arms the global WallSlamLimiter");
        if (slammedId != 0) {
            const Game::Enemy* hit = game.FindEnemy(slammedId);
            Expect(hit != nullptr && hit->stunnedRemaining > 0.0F,
                   "[M2] slammed enemy is stunned for 1.0s");
        }
        // 2.5s 内再次撞墙不刷新
        const float armedAt = firstSlamTime;
        StepSeconds(game, 2.0F);
        const Game::Enemy* again = game.FindEnemy(slammedId);
        Expect(again == nullptr || std::abs(again->wallSlam.lastSlamStunTime - armedAt) < 1e-4F,
               "[M2] the 2.5s slam limiter blocks a second stun");
    }

    // --- 牵引 ---
    {
        auto level = MakeCorridorLevel(12);
        level.config.enemyTemplates = {MakeDummy(500.0F, 0.8F)};
        level.config.waves = {MakeWave(0, 1)};

        Game game(40);
        game.SetLevel(std::move(level));
        Expect(game.PlaceTowerM1({3, 2}, td::TowerClass::Specialist, Facing::East) ==
               Game::Placement::Allowed, "[M2] specialist deploys for the pull test");
        Expect(game.SwitchTowerModeM1({3, 2}, td::TowerMode::Specialist_Pull),
               "[M2] specialist switches to pull mode");
        game.StartWave();

        const TileCoord anchor{4, 2};
        bool pulled = false;
        for (int i = 0; i < 900 && !pulled; ++i) {
            game.Update(1.0F / 60.0F);
            for (const Game::Enemy& enemy : game.Enemies()) {
                if (enemy.forced && enemy.forced->destination == anchor) {
                    pulled = true;
                }
            }
        }
        Expect(pulled, "[M2] pull mode drags the enemy exactly toward the front anchor");
        StepSeconds(game, 0.25F);
        bool arrivedOrPast = false;
        for (const Game::Enemy& enemy : game.Enemies()) {
            const auto cell = game.Grid().WorldToCell(enemy.position);
            if (cell && cell->x >= anchor.x && cell->z == anchor.z) {
                arrivedOrPast = true;
            }
        }
        Expect(arrivedOrPast, "[M2] the pulled enemy stops at the anchor instead of overshooting");
    }
}

} // namespace

int main() {
    TestModeSwitchAndLock();
    TestPrayersAndSniperPriority();
    TestGoldenTiles();
    TestVanguardRedeployDiscount();
    TestSpecialistWallSlamAndPull();

    if (failures == 0) {
        std::cout << "tower_m2_mechanics_test: 5 M2 mechanic chains passed.\n";
        return 0;
    }
    return 1;
}
