#pragma once

#include "TowerCombatTypes.h"
#include "TowerPattern.h"

#include <array>
#include <optional>

// Both the HUD and GLFW cursor use logical pixels with top-left origin.
struct HudRect {
    float x;
    float y;
    float width;
    float height;

    bool Contains(glm::vec2 cursor) const;
};

struct HudLayout {
    float scale;
    std::array<HudRect, kTowerPresets.size()> cards;
    HudRect box;
    HudRect pad;
    HudRect cost;
    HudRect panel;
    HudRect retreat;
    HudRect classMode;
    HudRect classSkill;
    HudRect classRetreat;
    // 8 职业部署栏（仅 Classes8 规则集有效，否则整排挪出屏幕避免误命中）
    std::array<HudRect, static_cast<std::size_t>(td::TowerClass::Count)> classCards;

    std::optional<TowerPreset> HitCard(glm::vec2 cursor) const;
    std::optional<td::TowerClass> HitClassCard(glm::vec2 cursor) const;
};

HudLayout MakeHudLayout(int width, int height, bool classes8 = false);
