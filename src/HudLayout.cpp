#include "HudLayout.h"

#include <algorithm>

bool HudRect::Contains(glm::vec2 cursor) const {
    return cursor.x >= x && cursor.x < x + width && cursor.y >= y && cursor.y < y + height;
}

std::optional<TowerPreset> HudLayout::HitCard(glm::vec2 cursor) const {
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (cards[i].Contains(cursor)) {
            return kTowerPresets[i];
        }
    }
    return std::nullopt;
}

std::optional<td::TowerClass> HudLayout::HitClassCard(glm::vec2 cursor) const {
    for (std::size_t i = 0; i < classCards.size(); ++i) {
        if (classCards[i].Contains(cursor)) {
            return static_cast<td::TowerClass>(i);
        }
    }
    return std::nullopt;
}

HudLayout MakeHudLayout(int width, int height, bool classes8) {
    const float s = std::min({width / 1100.0F, height / 680.0F, 1.60F});
    const float center = width * 0.5F;
    const float cardTop = height - 112.0F * s;
    const auto card = [center, cardTop, s](int index) {
        return HudRect{center + (-415.0F + 120.0F * index) * s, cardTop, 110.0F * s, 98.0F * s};
    };
    // 8 职业：整条底栏均分 8 张卡（104 × 98，间距 16）
    const auto classCard = [center, cardTop, s](int index) {
        return HudRect{center + (-472.0F + 120.0F * index) * s, cardTop, 104.0F * s, 98.0F * s};
    };
    const HudRect offscreen{-10000.0F, -10000.0F, 1.0F, 1.0F};
    const HudRect panel{18.0F * s, (classes8 ? 60.0F : 24.0F) * s, 320.0F * s, 282.0F * s};
    HudLayout layout{};
    layout.scale = s;
    layout.panel = panel;
    layout.retreat = {panel.x + 14.0F * s, panel.y + 236.0F * s, panel.width - 28.0F * s, 33.0F * s};
    layout.classMode = {panel.x + 14.0F * s, panel.y + 240.0F * s, 92.0F * s, 28.0F * s};
    layout.classSkill = {panel.x + 114.0F * s, panel.y + 240.0F * s, 92.0F * s, 28.0F * s};
    layout.classRetreat = {panel.x + 214.0F * s, panel.y + 240.0F * s, 92.0F * s, 28.0F * s};
    layout.cost = {center - 415.0F * s, cardTop - 47.0F * s, 830.0F * s, 37.0F * s};
    layout.cards = {{card(0), card(1), card(2), card(3), card(4)}};
    layout.box = card(5);
    layout.pad = card(6);
    if (classes8) {
        layout.cards.fill(offscreen);
        layout.cost = {center - 350.0F * s, cardTop - 47.0F * s, 700.0F * s, 37.0F * s};
        layout.box = {center - 472.0F * s, layout.cost.y, 110.0F * s, layout.cost.height};
        layout.pad = {center + 362.0F * s, layout.cost.y, 110.0F * s, layout.cost.height};
    }
    for (std::size_t i = 0; i < layout.classCards.size(); ++i) {
        layout.classCards[i] = classes8 ? classCard(static_cast<int>(i)) : offscreen;
    }
    return layout;
}
