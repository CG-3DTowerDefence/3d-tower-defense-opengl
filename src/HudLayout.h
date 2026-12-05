#pragma once

#include "TowerPattern.h"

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

    std::optional<TowerPreset> HitCard(glm::vec2 cursor) const;
};

HudLayout MakeHudLayout(int width, int height);
