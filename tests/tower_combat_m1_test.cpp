#include "TowerCombatTypes.h"

// 本测试的唯一检查手段是 assert，Release 构建默认定义 NDEBUG 会让它变成空跑，
// 这里先取消 NDEBUG 再引入 <cassert>，保证 Debug/Release 两种配置都真跑。
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <iostream>

using namespace td;

int main() {
    // 1. 部署与阻挡规则校验（围栏一律 0 阻挡，特种全地形）
    assert(CanDeployOn(TowerClass::Defender, TileKind::Fence));
    assert(GetEffectiveBlock(TowerClass::Defender, TileKind::Ground, false) == 3);
    assert(GetEffectiveBlock(TowerClass::Defender, TileKind::Fence, false)  == 0);
    assert(GetEffectiveBlock(TowerClass::Guard, TileKind::Ground, false)    == 0);
    assert(GetEffectiveBlock(TowerClass::Guard, TileKind::Ground, true)     == 2);
    assert(CanDeployOn(TowerClass::Specialist, TileKind::Ground) &&
           CanDeployOn(TowerClass::Specialist, TileKind::Fence) &&
           CanDeployOn(TowerClass::Specialist, TileKind::HighGround));

    // 2. 重装 RecallLimiter：连续 10s 最多 2 次、间隔 >= 3s
    RecallLimiter recall;
    assert(recall.CanRecall(1.0f));
    recall.RecordRecall(1.0f);
    assert(!recall.CanRecall(3.5f)); // 间隔 2.5s < 3.0s，拒绝
    assert(recall.CanRecall(4.0f));  // 间隔 3.0s，允许
    recall.RecordRecall(4.0f);
    assert(!recall.CanRecall(9.0f)); // 距首次 8.0s < 10.0s，拒绝
    assert(recall.CanRecall(11.1f)); // 距首次 10.1s，允许

    // 3. 辅助 FreezeLimiter：6s 固定窗上限 1.2s，已冻结不刷新
    FreezeLimiter freeze;
    assert(std::fabs(freeze.RequestFreezeDuration(0.0f, 0.6f, false) - 0.6f) < 1e-4f);
    assert(freeze.RequestFreezeDuration(0.2f, 0.6f, true) == 0.0f); // 已冻结拒绝延长
    assert(std::fabs(freeze.RequestFreezeDuration(0.73f, 0.6f, false) - 0.6f) < 1e-4f);
    assert(freeze.RequestFreezeDuration(2.0f, 0.6f, false) == 0.0f); // 预算耗尽
    assert(std::fabs(freeze.RequestFreezeDuration(6.1f, 0.6f, false) - 0.6f) < 1e-4f); // 新窗口

    // 4. 自主移速乘法叠加 + 20% 保底
    PrayerStatus silence{ PrayerMode::Silence, 4.0f, 1 };
    const float spd = ComputeAutonomousMoveSpeed(10.0f, true, silence, false);
    assert(std::fabs(spd - 3.9f) < 1e-4f); // 10 * 0.65 * 0.60 = 3.9
    assert(ComputeAutonomousMoveSpeed(10.0f, true, silence, true) == 0.0f);

    // 5. 医疗 12f (0.400s) 技能起势不受严寒 -20% 攻速影响
    TowerCombatState medic{};
    medic.cls = TowerClass::Medic;
    medic.sp  = 100.0f;
    assert(TryActivateSkill(medic));
    bool firedAt040 = false;
    for (int i = 0; i < 40; ++i) {
        auto ev = StepTower(medic, 0.01f, true, /*winterActive=*/true);
        if (ev.skillTriggered) firedAt040 = true;
    }
    assert(firedAt040 && medic.skillActive);

    std::cout << "[PASS] M1 headless tower combat skeleton tests passed.\n";
    return 0;
}
