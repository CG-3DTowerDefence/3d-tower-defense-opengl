#pragma once

#include "TowerSystem.h"

#include <optional>

inline constexpr float kBottomBarHeight = 120.0F;

struct UiOutput {
    std::optional<TowerType> pressedCard;
};

namespace GameUi {

// 从 Windows 字体目录加载中文字体；失败时返回 false，界面会退回默认字体。
bool LoadChineseFont();

void ApplyStyle();

// 绘制底部卡栏。draggingType 用于高亮正在拖动的卡片。
UiOutput Draw(const TowerSystem& towers,
              std::optional<TowerType> draggingType);

} // namespace GameUi
