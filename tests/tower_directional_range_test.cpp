// Phase 2B 无头朝向格阵专项验收：8 职业 x 四向旋转 x 模式/技能切换 x 高度差 x 越界/Void x 零分配。
#include "Game.h"
#include "TowerRange.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

bool g_trackAlloc = false;
unsigned g_allocations = 0;

void* TrackedAlloc(std::size_t n, std::size_t alignment = 0) {
    if (g_trackAlloc) ++g_allocations;
    if (n == 0) n = 1;
#ifdef _MSC_VER
    void* p = alignment ? _aligned_malloc(n, alignment) : std::malloc(n);
#else
    void* p = alignment ? std::aligned_alloc(alignment, ((n + alignment - 1) / alignment) * alignment)
                        : std::malloc(n);
#endif
    if (!p) throw std::bad_alloc();
    return p;
}

} // namespace

void* operator new(std::size_t n) { return TrackedAlloc(n); }
void* operator new[](std::size_t n) { return TrackedAlloc(n); }
void* operator new(std::size_t n, std::align_val_t a) { return TrackedAlloc(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return TrackedAlloc(n, static_cast<std::size_t>(a)); }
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
void operator delete[](void* p, std::size_t, std::align_val_t a) noexcept { ::operator delete[](p, a); }

namespace {

int g_checks = 0;
int g_failures = 0;

void CheckImpl(bool ok, const char* expr, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL tower_directional_range_test:%d: %s\n", line, expr);
    }
}

#define CHECK(expr) CheckImpl(static_cast<bool>(expr), #expr, __LINE__)

void StepSeconds(Game& game, float seconds, float dt = 1.0F / 60.0F) {
    const int steps = std::max(1, static_cast<int>(std::lround(seconds / dt)));
    for (int i = 0; i < steps; ++i) {
        game.Update(dt);
    }
}

bool ContainsCell(const TileCoord* cells, std::size_t count, TileCoord target) {
    for (std::size_t i = 0; i < count; ++i) {
        if (cells[i] == target) return true;
    }
    return false;
}

LevelData MakeOpenLevel(int cols = 16, int rows = 12) {
    LevelData level{LevelConfig{}, MapGrid{cols, rows, 1.0F}};
    auto& cfg = level.config;
    cfg.id = LevelId::Custom;
    cfg.customId = "dir_range_test";
    cfg.name = "DirRangeTest";
    cfg.initialCost = Game::kMaxCost;
    cfg.initialBaseHp = 50;
    cfg.groundSpawns = {{0, rows / 2}};
    cfg.airSpawns = {{0, rows / 2}};
    cfg.goals = {{cols - 1, rows / 2}};
    cfg.entryCell = cfg.groundSpawns.front();
    cfg.goalCell = cfg.goals.front();
    cfg.defaultAtmosphere.environment = EnvironmentState::Normal;
    for (int z = 0; z < rows; ++z) {
        for (int x = 0; x < cols; ++x) {
            level.grid.SetTile({x, z}, {TileKind::Path, 0.0F, false, TileEffect::None});
        }
    }
    level.grid.SetTile(cfg.entryCell, {TileKind::Start, 0.0F, false, TileEffect::None});
    level.grid.SetTile(cfg.goalCell, {TileKind::Goal, 0.0F, false, TileEffect::None});
    return level;
}

Wave MakeParkedWave(int templateId, int count = 1, bool air = false) {
    WaveSpawnGroup group;
    group.count = count;
    group.intervalSeconds = 0.05F;
    group.enemyTemplateId = templateId;
    group.moveActivationTime = 1000.0F;
    group.spawnType = air ? SpawnSourceType::Air : SpawnSourceType::Ground;
    Wave wave;
    wave.name = "W1";
    wave.trigger.type = WaveTriggerType::AfterTime;
    wave.groups = {group};
    return wave;
}

// ---------------------------------------------------------------------------
// 1. 四向 90° 局部 <-> 世界唯一换算往返校验
// ---------------------------------------------------------------------------
void TestCoordinateTransforms() {
    const TileCoord origin{7, 6};
    // North=(0,-1), right=(+1,0)
    CHECK((td::LocalToWorldCell(origin, Facing::North, {2, 1}) == TileCoord{8, 4}));
    // East=(+1,0), right=(0,+1)
    CHECK((td::LocalToWorldCell(origin, Facing::East, {2, 1}) == TileCoord{9, 7}));
    // South=(0,+1), right=(-1,0)
    CHECK((td::LocalToWorldCell(origin, Facing::South, {2, 1}) == TileCoord{6, 8}));
    // West=(-1,0), right=(0,-1)
    CHECK((td::LocalToWorldCell(origin, Facing::West, {2, 1}) == TileCoord{5, 5}));

    for (const Facing facing : kFacings) {
        for (int f = -3; f <= 8; ++f) {
            for (int r = -3; r <= 3; ++r) {
                const td::LocalTileOffset off{static_cast<std::int8_t>(f), static_cast<std::int8_t>(r)};
                const TileCoord world = td::LocalToWorldCell(origin, facing, off);
                const td::LocalTileOffset back = td::WorldDeltaToLocal(origin, facing, world);
                CHECK(back.forward == off.forward && back.right == off.right);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 2. 八职业 x 四向旋转 x 模式/技能格阵精确验证
// ---------------------------------------------------------------------------
void TestEightClassGridsAllFacings() {
    const MapGrid grid(20, 20, 1.0F);
    const TileCoord origin{10, 10};
    std::array<TileCoord, td::kMaxTowerRangeCells> buf{};

    for (const Facing facing : kFacings) {
        const auto cellAt = [&](int f, int r) {
            return td::LocalToWorldCell(origin, facing, {static_cast<std::int8_t>(f), static_cast<std::int8_t>(r)});
        };

        // #01 Sniper Precision: 3x4 (12 cells), f in [0,3], r in [-1,1]
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Sniper, td::TowerMode::Sniper_Precision, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 12);
            CHECK(ContainsCell(buf.data(), n, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(3, -1)));
            CHECK(ContainsCell(buf.data(), n, cellAt(3, 1)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(-1, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(4, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(2, 2)));
        }

        // #01 Sniper Fan: f in [0,1]: r in [-1,1]; f=2: r in [-2,2] (11 cells)
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Sniper, td::TowerMode::Sniper_Fan, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 11);
            CHECK(ContainsCell(buf.data(), n, cellAt(0, -1)));
            CHECK(ContainsCell(buf.data(), n, cellAt(1, 1)));
            CHECK(ContainsCell(buf.data(), n, cellAt(2, -2)));
            CHECK(ContainsCell(buf.data(), n, cellAt(2, 2)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(1, 2)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(3, 0)));
        }

        // #01 Sniper Pierce: normal f in [0,5], r=0 (6 cells); overload f in [0,8], r=0 (9 cells)
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 6);
            CHECK(ContainsCell(buf.data(), n, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(5, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(6, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(2, 1)));

            const std::size_t nSkill = td::FillTowerRangeCells(
                td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, origin, facing, true, &grid, buf.data(), buf.size());
            CHECK(nSkill == 9);
            CHECK(ContainsCell(buf.data(), nSkill, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), nSkill, cellAt(8, 0)));
            CHECK(!ContainsCell(buf.data(), nSkill, cellAt(9, 0)));
        }

        // #02 Caster: 3x4 (12 cells)
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Caster, td::TowerMode::Caster_Disperse, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 12);
            CHECK(ContainsCell(buf.data(), n, cellAt(3, -1)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(-1, 0)));
        }

        // #03 Guard: dormant & active both output 3x3 liberator f in [0,2], r in [-1,1] (9 cells)
        for (const bool skill : {false, true}) {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Guard, td::TowerMode::Default, origin, facing, skill, &grid, buf.data(), buf.size());
            CHECK(n == 9);
            CHECK(ContainsCell(buf.data(), n, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(2, 1)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(-1, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(3, 0)));
        }

        // #04 Defender: normal f in [0,1], r=0 (2 cells); skill centered 3x3 (9 cells)
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Defender, td::TowerMode::Default, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 2);
            CHECK(ContainsCell(buf.data(), n, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(1, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(-1, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(0, 1)));

            const std::size_t nSkill = td::FillTowerRangeCells(
                td::TowerClass::Defender, td::TowerMode::Default, origin, facing, true, &grid, buf.data(), buf.size());
            CHECK(nSkill == 9);
            CHECK(ContainsCell(buf.data(), nSkill, cellAt(-1, -1)));
            CHECK(ContainsCell(buf.data(), nSkill, cellAt(1, 1)));
        }

        // #05 Vanguard: normal f in [0,1], r=0 (2 cells)
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Vanguard, td::TowerMode::Default, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 2);
            CHECK(ContainsCell(buf.data(), n, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(1, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(2, 0)));
        }

        // #06 Medic: f in [-1,2], r in [-1,1] (12 cells)
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Medic, td::TowerMode::Default, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 12);
            CHECK(ContainsCell(buf.data(), n, cellAt(-1, -1)));
            CHECK(ContainsCell(buf.data(), n, cellAt(2, 1)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(-2, 0)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(3, 0)));
        }

        // #07 Supporter: 13-cell diamond |f|+|r| <= 2; skill sets isGlobal
        {
            const std::size_t n = td::FillTowerRangeCells(
                td::TowerClass::Supporter, td::TowerMode::Supporter_Silence, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(n == 13);
            CHECK(ContainsCell(buf.data(), n, cellAt(2, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(-2, 0)));
            CHECK(ContainsCell(buf.data(), n, cellAt(0, 2)));
            CHECK(ContainsCell(buf.data(), n, cellAt(1, 1)));
            CHECK(!ContainsCell(buf.data(), n, cellAt(2, 1)));
            CHECK(!td::GetTowerRangeSpec(td::TowerClass::Supporter, td::TowerMode::Supporter_Silence, false).isGlobal);
            CHECK(td::GetTowerRangeSpec(td::TowerClass::Supporter, td::TowerMode::Supporter_Silence, true).isGlobal);
        }

        // #08 Specialist: Push 3 cells f in [0,2], r=0; Pull 4 cells f in [0,3], r=0; Skill 3x3 (9 cells)
        {
            const std::size_t nPush = td::FillTowerRangeCells(
                td::TowerClass::Specialist, td::TowerMode::Specialist_Push, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(nPush == 3);
            CHECK(ContainsCell(buf.data(), nPush, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), nPush, cellAt(2, 0)));
            CHECK(!ContainsCell(buf.data(), nPush, cellAt(3, 0)));
            CHECK(!ContainsCell(buf.data(), nPush, cellAt(1, 1)));

            const std::size_t nPull = td::FillTowerRangeCells(
                td::TowerClass::Specialist, td::TowerMode::Specialist_Pull, origin, facing, false, &grid, buf.data(), buf.size());
            CHECK(nPull == 4);
            CHECK(ContainsCell(buf.data(), nPull, cellAt(0, 0)));
            CHECK(ContainsCell(buf.data(), nPull, cellAt(3, 0)));
            CHECK(!ContainsCell(buf.data(), nPull, cellAt(4, 0)));
            CHECK(!ContainsCell(buf.data(), nPull, cellAt(1, 1)));

            const std::size_t nSkill = td::FillTowerRangeCells(
                td::TowerClass::Specialist, td::TowerMode::Specialist_Push, origin, facing, true, &grid, buf.data(), buf.size());
            CHECK(nSkill == 9);
            CHECK(ContainsCell(buf.data(), nSkill, cellAt(-1, -1)));
            CHECK(ContainsCell(buf.data(), nSkill, cellAt(1, 1)));
        }
    }
}

// ---------------------------------------------------------------------------
// 3. 越界裁剪、Void 格（战斗不裁/渲染裁）与碰撞半径 0.23F 边缘判定（不隔行误伤）
// ---------------------------------------------------------------------------
void TestClippingVoidAndCollisionRadius() {
    MapGrid grid(8, 8, 1.0F);
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 8; ++x) {
            grid.SetTile({x, z}, {TileKind::Path, 0.0F});
        }
    }
    grid.SetTile({2, 2}, {TileKind::Void, 0.0F});
    grid.SetTile({0, 2}, {TileKind::Build, 0.9F});

    std::array<TileCoord, td::kMaxTowerRangeCells> buf{};
    // 地图边缘 {0,0} 面北：前方全部越界，只保留地图内合法格
    const std::size_t cornerCount = td::FillTowerRangeCells(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Precision, {0, 0}, Facing::North, false, &grid, buf.data(), buf.size(), false);
    CHECK(cornerCount == 2); // 仅 {0,0} 与 {1,0}
    CHECK(ContainsCell(buf.data(), cornerCount, {0, 0}));
    CHECK(ContainsCell(buf.data(), cornerCount, {1, 0}));

    // Void 格：渲染传 clipVoid=true 跳过 {2,2}；战斗传 clipVoid=false 保留 {2,2}，飞行单位可被命中
    const std::size_t renderN = td::FillTowerRangeCells(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, {0, 2}, Facing::East, false, &grid, buf.data(), buf.size(), true);
    const std::size_t combatN = td::FillTowerRangeCells(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, {0, 2}, Facing::East, false, &grid, buf.data(), buf.size(), false);
    CHECK(combatN == 6 && renderN == 5);
    CHECK(!ContainsCell(buf.data(), renderN, {2, 2}) || combatN == renderN + 1);
    const glm::vec3 towerBase = grid.CellCenter({0, 2});
    const glm::vec3 flyerOverVoid = grid.CellCenter({2, 2}) + glm::vec3{0.0F, 0.95F, 0.0F};
    CHECK(td::IsTargetInTowerRange(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, {0, 2}, Facing::East, false,
        grid, towerBase, flyerOverVoid, Game::kEnemyHalfWidth, true));

    // 碰撞半径 0.23F 边缘命中与不隔行误伤：
    // 贯穿直线 {0,2} 面东覆盖 z=2 行 x in [0..5]，最右格 {5,2} 右边沿在 CellCenter({5,2}).x + 0.5F
    const glm::vec3 edgeCellCenter = grid.CellCenter({5, 2});
    const glm::vec3 barelyIn{edgeCellCenter.x + 0.5F + 0.22F, 0.0F, edgeCellCenter.z};
    const glm::vec3 barelyOut{edgeCellCenter.x + 0.5F + 0.24F, 0.0F, edgeCellCenter.z};
    const glm::vec3 adjacentLane = grid.CellCenter({2, 3}); // 邻道中心，距 z=2 边沿 0.50F > 0.23F
    CHECK(td::IsTargetInTowerRange(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, {0, 2}, Facing::East, false,
        grid, towerBase, barelyIn, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, {0, 2}, Facing::East, false,
        grid, towerBase, barelyOut, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(
        td::TowerClass::Sniper, td::TowerMode::Sniper_Pierce, {0, 2}, Facing::East, false,
        grid, towerBase, adjacentLane, Game::kEnemyHalfWidth, false));
}

// ---------------------------------------------------------------------------
// 4. 高度差 |Δy| 与术士圆柱牵引（水平外扩 1.5 格、|Δy| <= 3.0F）
// ---------------------------------------------------------------------------
void TestVerticalLimitsAndCasterTether() {
    MapGrid grid(12, 12, 1.0F);
    for (int z = 0; z < 12; ++z) {
        for (int x = 0; x < 12; ++x) {
            grid.SetTile({x, z}, {TileKind::Path, 0.0F});
        }
    }
    const TileCoord origin{3, 5};
    const glm::vec3 base = grid.CellCenter(origin);
    const glm::vec3 front1 = grid.CellCenter({4, 5});

    // 近卫 |Δy| <= 1.2F
    CHECK(td::IsTargetInTowerRange(td::TowerClass::Guard, td::TowerMode::Default, origin, Facing::East, true,
        grid, base, front1 + glm::vec3{0, 1.19F, 0}, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(td::TowerClass::Guard, td::TowerMode::Default, origin, Facing::East, true,
        grid, base, front1 + glm::vec3{0, 1.21F, 0}, Game::kEnemyHalfWidth, false));

    // 重装普攻 |Δy| <= 1.2F，技能 |Δy| <= 1.0F
    CHECK(td::IsTargetInTowerRange(td::TowerClass::Defender, td::TowerMode::Default, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 1.15F, 0}, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(td::TowerClass::Defender, td::TowerMode::Default, origin, Facing::East, true,
        grid, base, front1 + glm::vec3{0, 1.05F, 0}, Game::kEnemyHalfWidth, false));
    CHECK(td::IsTargetInTowerRange(td::TowerClass::Defender, td::TowerMode::Default, origin, Facing::East, true,
        grid, base, front1 + glm::vec3{0, 0.99F, 0}, Game::kEnemyHalfWidth, false));

    // 特种 |Δy| <= 1.5F（且地面专属）
    CHECK(td::IsTargetInTowerRange(td::TowerClass::Specialist, td::TowerMode::Specialist_Push, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 1.49F, 0}, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(td::TowerClass::Specialist, td::TowerMode::Specialist_Push, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 1.51F, 0}, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(td::TowerClass::Specialist, td::TowerMode::Specialist_Push, origin, Facing::East, false,
        grid, base, front1, Game::kEnemyHalfWidth, true));

    // 医疗 / 辅助 |Δy| <= 3.0F
    CHECK(td::IsTargetInTowerRange(td::TowerClass::Medic, td::TowerMode::Default, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 2.99F, 0}, 0.0F, false));
    CHECK(!td::IsTargetInTowerRange(td::TowerClass::Medic, td::TowerMode::Default, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 3.01F, 0}, 0.0F, false));
    CHECK(td::IsTargetInTowerRange(td::TowerClass::Supporter, td::TowerMode::Supporter_Silence, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 2.99F, 0}, Game::kEnemyHalfWidth, false));
    CHECK(!td::IsTargetInTowerRange(td::TowerClass::Supporter, td::TowerMode::Supporter_Silence, origin, Facing::East, false,
        grid, base, front1 + glm::vec3{0, 3.01F, 0}, Game::kEnemyHalfWidth, false));

    // 术士独立猫圆柱牵引：在 3x4 (f in [0,3], r in [-1,1]) 基础上水平外扩 1.5 格，|Δy| <= 3.0F
    const glm::vec3 farEdge = grid.CellCenter({6, 5}); // f=3, r=0，右边沿在 +0.5F
    CHECK(td::IsPointInCasterTetherCylinder(origin, Facing::East, grid, base,
        farEdge + glm::vec3{0.5F + 1.49F, 2.99F, 0.0F}, 0.0F));
    CHECK(!td::IsPointInCasterTetherCylinder(origin, Facing::East, grid, base,
        farEdge + glm::vec3{0.5F + 1.51F, 0.0F, 0.0F}, 0.0F));
    CHECK(!td::IsPointInCasterTetherCylinder(origin, Facing::East, grid, base,
        farEdge + glm::vec3{0.0F, 3.01F, 0.0F}, 0.0F));
}

// ---------------------------------------------------------------------------
// 5. 先锋千骑沿路规则：直行 / 顺弯 / T 字优先右手 / 悬崖与墙安全终止
// ---------------------------------------------------------------------------
void TestVanguardStampedeRoadFollowing() {
    MapGrid grid(12, 10, 1.0F);
    for (int z = 0; z < 10; ++z) {
        for (int x = 0; x < 12; ++x) {
            grid.SetTile({x, z}, {TileKind::Obstacle, 0.0F});
        }
    }
    // 构造 L 型弯道 + T 型分叉：
    // (1,4) -> (2,4) -> (3,4) -> 右转(南) (3,5) -> (3,6) -> 左转(东) (4,6) -> (5,6) -> (6,6)
    // 同时在 (3,3) 放北侧道路形成 T 字口，验证面对东走到 (3,4) 尽头时左右均通优先右手侧(南 (3,5))！
    const TileCoord road[] = {
        {1, 4}, {2, 4}, {3, 4}, {3, 3}, {3, 2}, {3, 5}, {3, 6}, {4, 6}, {5, 6}, {6, 6}, {7, 6}
    };
    for (TileCoord c : road) {
        grid.SetTile(c, {TileKind::Path, 0.0F});
    }
    // 围栏上部署的先锋在 (1,3) 面南切入 (1,4)
    grid.SetTile({1, 3}, {TileKind::Fence, 0.0F});

    std::array<TileCoord, td::kMaxVanguardStampedeCells> path{};
    const std::size_t n = td::FillVanguardStampedeCells({1, 4}, Facing::East, grid, path.data(), path.size());
    CHECK(n == 8);
    CHECK((path[0] == TileCoord{2, 4}));
    CHECK((path[1] == TileCoord{3, 4}));
    CHECK((path[2] == TileCoord{3, 5})); // T 字口左右均通优先右手侧(南)
    CHECK((path[3] == TileCoord{3, 6}));
    CHECK((path[4] == TileCoord{4, 6})); // 遇底墙只能左转(东)
    CHECK((path[5] == TileCoord{5, 6}));
    CHECK((path[6] == TileCoord{6, 6}));
    CHECK((path[7] == TileCoord{7, 6}));

    // 围栏 (1,3) 面南切入道路 (1,4) 并拐弯
    const std::size_t fenceN = td::FillVanguardStampedeCells({1, 3}, Facing::South, grid, path.data(), path.size());
    CHECK(fenceN == 8 && (path[0] == TileCoord{1, 4}) && (path[1] == TileCoord{2, 4}));

    // 面朝悬崖/高差 > 0.35F / 障碍 / 地图边缘：安全返回 0
    grid.SetTile({1, 5}, {TileKind::Path, 0.60F}); // 高差 0.60 > 0.35
    CHECK(td::FillVanguardStampedeCells({1, 4}, Facing::South, grid, path.data(), path.size()) == 0);
    CHECK(td::FillVanguardStampedeCells({1, 4}, Facing::West, grid, path.data(), path.size()) == 0); // 障碍
    grid.SetTile({0, 4}, {TileKind::Void, 0.0F});
    CHECK(td::FillVanguardStampedeCells({1, 4}, Facing::West, grid, path.data(), path.size()) == 0); // Void
    grid.SetTile({0, 0}, {TileKind::Path, 0.0F});
    CHECK(td::FillVanguardStampedeCells({0, 0}, Facing::North, grid, path.data(), path.size()) == 0); // 越界

    // 实战集成：面朝障碍开大不崩、+3 费且无越界/穿墙战马
    auto level = MakeOpenLevel(10, 6);
    level.grid.SetTile({5, 3}, {TileKind::Obstacle, 0.0F});
    level.config.enemyTemplates = {EnemyTemplate{}};
    level.config.waves = {MakeParkedWave(0, 1)};
    Game game(30);
    game.SetTowerRuleset(Game::TowerRuleset::Classes8);
    game.SetLevel(std::move(level));
    CHECK(game.PlaceTowerM1({4, 3}, td::TowerClass::Vanguard, Facing::East) == Game::Placement::Allowed);
    game.StartWave();
    StepSeconds(game, 0.1F);
    const int costBefore = game.Cost();
    CHECK(game.SetTowerSp({4, 3}, 100.0F) && game.ActivateTowerSkillM1({4, 3}));
    StepSeconds(game, 1.0F);
    CHECK(game.Cost() - costBefore >= 3);
    std::vector<td::PhantomSteedSnapshot> steeds;
    game.CollectPhantomSteedSnapshots(steeds);
    CHECK(steeds.empty());
}

// ---------------------------------------------------------------------------
// 6. 实战联调：近卫蛰伏隔离 + 重装 3x3 大盾群奶 + 围栏重装普攻 + 辅助全图大招 + E11 偏折
// ---------------------------------------------------------------------------
void TestCombatIntegrationGuardsAndHealing() {
    auto level = MakeOpenLevel(14, 7);
    level.grid.SetTile({2, 3}, {TileKind::Fence, 0.0F});      // 围栏重装位
    level.grid.SetTile({1, 3}, {TileKind::Path, 0.0F});       // 正前 1 格走廊敌
    level.grid.SetTile({3, 2}, {TileKind::Build, 0.9F});      // 高台友塔（|Δy|=0.9 <= 1.0）
    level.grid.SetTile({3, 4}, {TileKind::Build, 1.5F});      // 过高友塔（|Δy|=1.5 > 1.0）
    level.grid.SetTile({6, 3}, {TileKind::Build, 0.9F});      // 远距狙击位
    EnemyTemplate dummy;
    dummy.maxHp = 500;
    dummy.moveSpeed = 0.25F;
    level.config.enemyTemplates = {dummy};
    level.config.waves = {MakeParkedWave(0, 1)};

    Game game(Game::kMaxCost);
    game.SetTowerRuleset(Game::TowerRuleset::Classes8);
    game.SetLevel(std::move(level));
    // 近卫放在 {1,3} 面西覆盖 {0,3} 罚站敌，验证蛰伏期绝不攻击
    CHECK(game.PlaceTowerM1({1, 3}, td::TowerClass::Guard, Facing::West) == Game::Placement::Allowed);
    // 重装放在围栏 {2,3} 面西，普攻覆盖正前 {1,3}，大招 3x3 覆盖 {1,3}、{3,2}(h=0.9)，不覆盖 {3,4}(h=1.5) 和 {6,3}
    CHECK(game.PlaceTowerM1({2, 3}, td::TowerClass::Defender, Facing::West) == Game::Placement::Allowed);
    CHECK(game.PlaceTowerM1({3, 2}, td::TowerClass::Caster, Facing::East) == Game::Placement::Allowed);
    CHECK(game.PlaceTowerM1({3, 4}, td::TowerClass::Caster, Facing::East) == Game::Placement::Allowed);
    CHECK(game.PlaceTowerM1({6, 3}, td::TowerClass::Supporter, Facing::East) == Game::Placement::Allowed);

    game.StartWave();
    StepSeconds(game, 2.1F);
    CHECK(game.Enemies().size() == 1);
    // 近卫蛰伏期未造成伤害，且辅助 {6,3} 距 {0,3} 曼哈顿 6 > 2 不空挥
    CHECK(game.Enemies().front().health == 500);
    CHECK(game.FindTower({6, 3})->combat.state == td::TowerState::Idle);

    // 重装大盾 16f 群奶校验（用 Caster/Supporter 替代 Medic 避免 17f 普攻奶干扰精确 +3 断言）
    game.SetTowerHealth({1, 3}, 4);
    game.SetTowerHealth({2, 3}, 4);
    game.SetTowerHealth({3, 2}, 4);
    game.SetTowerHealth({3, 4}, 4);
    game.SetTowerHealth({6, 3}, 4);
    CHECK(game.SetTowerSp({2, 3}, 100.0F) && game.ActivateTowerSkillM1({2, 3}));
    StepSeconds(game, 0.7F); // 16f = 0.533s
    CHECK(game.FindTower({1, 3})->health == 7); // 3x3 内同高 +3
    CHECK(game.FindTower({2, 3})->health == 7); // 自身 +3
    CHECK(game.FindTower({3, 2})->health == 7); // 3x3 内 |Δy|=0.9 <= 1.0 -> +3
    CHECK(game.FindTower({3, 4})->health == 4); // |Δy|=1.5 > 1.0 -> 不奶
    CHECK(game.FindTower({6, 3})->health == 4); // 3x3 外 -> 不奶

    // 辅助在 {6,3} 面东开大：全图凛冬覆盖远在 {0,3} 的敌人（伤害 + 冻结）
    CHECK(game.SetTowerSp({6, 3}, 100.0F) && game.ActivateTowerSkillM1({6, 3}));
    StepSeconds(game, 0.7F); // 16f = 0.533s
    CHECK(game.Enemies().front().health < 500);
    CHECK(game.Enemies().front().IsFrozen());
}

// ---------------------------------------------------------------------------
// 7. 零动态分配严格验证
// ---------------------------------------------------------------------------
void TestZeroAllocations() {
    MapGrid grid(16, 12, 1.0F);
    for (int z = 0; z < 12; ++z) {
        for (int x = 0; x < 16; ++x) {
            grid.SetTile({x, z}, {TileKind::Path, 0.0F});
        }
    }
    const TileCoord origin{7, 5};
    const glm::vec3 base = grid.CellCenter(origin);
    const glm::vec3 target = grid.CellCenter({9, 5});
    std::array<TileCoord, td::kMaxTowerRangeCells> cells{};
    std::array<TileCoord, td::kMaxVanguardStampedeCells> road{};

    g_allocations = 0;
    g_trackAlloc = true;
    volatile std::size_t sink = 0;
    for (int c = 0; c < static_cast<int>(td::TowerClass::Count); ++c) {
        const auto cls = static_cast<td::TowerClass>(c);
        for (const Facing facing : kFacings) {
            for (const bool skill : {false, true}) {
                const td::TowerMode mode = td::EffectiveTowerMode(cls, td::TowerMode::Default);
                sink += td::GetTowerRangeSpec(cls, mode, skill).count;
                sink += td::FillTowerRangeCells(cls, mode, origin, facing, skill, &grid, cells.data(), cells.size(), true);
                sink += td::FillTowerRangeCells(cls, mode, origin, facing, skill, &grid, cells.data(), cells.size(), false);
                sink += td::IsCellInTowerRange(cls, mode, origin, facing, skill, grid, {8, 5}) ? 1 : 0;
                sink += td::IsTargetInTowerRange(cls, mode, origin, facing, skill, grid, base, target, Game::kEnemyHalfWidth, false) ? 1 : 0;
            }
            sink += td::FillVanguardStampedeCells(origin, facing, grid, road.data(), road.size());
            sink += td::IsPointInCasterTetherCylinder(origin, facing, grid, base, target, Game::kEnemyHalfWidth) ? 1 : 0;
        }
    }
    g_trackAlloc = false;
    (void)sink;
    CHECK(g_allocations == 0);
}

} // namespace

int main() {
    try {
        TestCoordinateTransforms();
        TestEightClassGridsAllFacings();
        TestClippingVoidAndCollisionRadius();
        TestVerticalLimitsAndCasterTether();
        TestVanguardStampedeRoadFollowing();
        TestCombatIntegrationGuardsAndHealing();
        TestZeroAllocations();
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "EXCEPTION in tower_directional_range_test: %s\n", ex.what());
        return 1;
    }

    std::printf("tower_directional_range_test: %d checks, %d failures.\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
