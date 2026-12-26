#pragma once

class Game;
class Camera;
class SceneRenderer;
class GuidePreview;

class FieldGuide {
public:
    bool Draw(GuidePreview& preview, const SceneRenderer& scene, float time);
private:
    // Non-negative values use td::TowerClass. -2 = boss, -3..-6 = enemy variants.
    int SelectedClass() const;
    bool m_dragging = false;
    float m_angle = 0.f, m_zoom = 1.f;
    bool m_enemies = false;
    int m_operator = 0;
    int m_enemy = 0;
    bool m_flying = false;
    int m_bossStage = 0;
};

void DrawBossHud(const Game& game, const Camera& camera, int width, int height);
