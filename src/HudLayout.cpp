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

HudLayout MakeHudLayout(int width, int height) {
    const float s = std::min({width / 1100.0F, height / 680.0F, 1.60F});
    const float center = width * 0.5F;
    const float cardTop = height - 112.0F * s;
    const auto card = [center, cardTop, s](int index) {
        return HudRect{center + (-415.0F + 120.0F * index) * s, cardTop, 110.0F * s, 98.0F * s};
    };
    const HudRect panel{18.0F * s, 24.0F * s, 320.0F * s, 282.0F * s};
    return {
        s,
        {{card(0), card(1), card(2), card(3), card(4)}},
        card(5),
        card(6),
        {center - 415.0F * s, cardTop - 47.0F * s, 830.0F * s, 37.0F * s},
        panel,
        {panel.x + 14.0F * s, panel.y + 236.0F * s, panel.width - 28.0F * s, 33.0F * s}
    };
}
