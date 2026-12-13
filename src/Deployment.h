#pragma once

#include "Game.h"

#include <array>
#include <optional>

enum class DeploymentStage { Idle, HoverGhost, ChoosingDirection, InspectingTower,
                             BoxHover, InspectingBox, PadHover, InspectingPad,
                             InspectingPillar, InspectingRock, InspectingEnemy, InspectingFloor };

class Deployment {
public:
    DeploymentStage Stage() const;
    std::optional<TowerPreset> Preset() const { return m_preset; }
    std::optional<td::TowerClass> Class() const { return m_class; }
    std::optional<TowerPlacement> Locked() const { return m_locked; }

    std::optional<TileCoord> InspectedCell() const { return m_inspected; }
    std::optional<std::uint32_t> InspectedEnemy() const { return m_inspectedEnemy; }

    Game::Placement Select(const Game& game, TowerPreset preset);
    Game::Placement SelectClass(const Game& game, td::TowerClass cls);
    Game::Placement SelectBox(const Game& game);
    Game::Placement ConfirmBox(Game& game, TileCoord cell);
    Game::Placement SelectPad(const Game& game);
    Game::Placement ConfirmPad(Game& game, TileCoord cell);
    void Inspect(const Game& game, std::optional<TileCoord> cell);
    void InspectEnemy(const Game& game, std::uint32_t id);
    void ValidateInspection(const Game& game);
    bool Retreat(Game& game);
    Game::Placement Lock(const Game& game, TileCoord cell);
    void Aim(Facing facing);
    Game::Placement Confirm(Game& game);
    void Back();
    void Cancel();

private:
    std::optional<TowerPreset> m_preset;
    std::optional<td::TowerClass> m_class;
    std::optional<TowerPlacement> m_locked;
    std::optional<TileCoord> m_inspected;
    std::optional<std::uint32_t> m_inspectedEnemy;
    bool m_boxSelected = false;
    bool m_padSelected = false;
    DeploymentStage m_inspectedStage = DeploymentStage::Idle;
};

// 将世界水平向量 (x, z) 吸附为四向之一（循环对称 90° 半开扇区）。
Facing FacingFromHorizontalVector(glm::vec2 worldXZ);

// 将屏幕位移 (dx, dy) 经摄像机水平右/前基底投影后吸附为四向。
Facing FacingFromCameraDrag(const glm::mat4& view, glm::vec2 screenDelta);

// A projected center must be visible. Near the center, retain the current facing
// and report *inDeadZone = true when requested.
std::optional<Facing> FacingAtCursor(const glm::mat4& viewProjection,
    const glm::vec3& center, float tileSize, glm::vec2 cursor,
    int width, int height, Facing current, bool* inDeadZone = nullptr);
