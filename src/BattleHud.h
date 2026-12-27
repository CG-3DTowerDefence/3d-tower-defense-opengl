#pragma once

#include "Deployment.h"
#include "Game.h"
#include "TowerCombatTypes.h"

#include <array>
#include <optional>

// Phase 2C 底部选卡与 1-8 快捷键唯一只读排序（不改动 td::TowerClass 底层枚举值）：
// 1 先锋 / 2 近卫 / 3 重装 / 4 狙击 / 5 术士 / 6 医疗 / 7 辅助 / 8 特种
inline constexpr std::array<td::TowerClass, 8> kHudClassOrder{{
    td::TowerClass::Vanguard,
    td::TowerClass::Guard,
    td::TowerClass::Defender,
    td::TowerClass::Sniper,
    td::TowerClass::Caster,
    td::TowerClass::Medic,
    td::TowerClass::Supporter,
    td::TowerClass::Specialist,
}};

struct BattleHudActions {
    std::optional<td::TowerClass> selectClass;
    bool selectBox = false;
    bool selectPad = false;
    bool switchMode = false;
    bool activateSkill = false;
    bool retreat = false;
    bool hoveredAny = false;
};

class BattleHud {
public:
    enum class CheatAction { None, AddCost, FillSp, RestoreBaseHealth };
    CheatAction DrawCheatConsole(const Game& game, bool& open) const;

    // 只读读取 Game 与 Deployment，通过 ImGui 绘制 8 职业风格 A 中文底栏与点选详情卡。
    // dragAimLocked 为 true 时（按住拖拽选向过程中）抑制底栏输入捕获，防止拖过底栏边缘时卡死或误触选卡。
    BattleHudActions Draw(const Game& game, const Deployment& deployment,
                          int windowWidth, int windowHeight, bool dragAimLocked) const;
};
