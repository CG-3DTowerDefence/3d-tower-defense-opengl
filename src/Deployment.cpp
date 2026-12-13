#include "Deployment.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float kAimDeadZone = 16.0F;

std::optional<glm::vec2> Project(const glm::mat4& viewProjection,
                                 const glm::vec3& world, glm::vec2 size) {
    const glm::vec4 clip = viewProjection * glm::vec4{world, 1.0F};
    if (clip.w <= 0.0F || clip.z < -clip.w || clip.z > clip.w) {
        return std::nullopt;
    }
    return glm::vec2{0.5F + 0.5F * clip.x / clip.w,
                     0.5F - 0.5F * clip.y / clip.w} * size;
}

std::optional<glm::vec3> IntersectHorizontalPlane(const glm::mat4& invViewProjection,
                                                  glm::vec2 screen, glm::vec2 size, float planeY) {
    const float ndcX = (2.0F * screen.x) / size.x - 1.0F;
    const float ndcY = 1.0F - (2.0F * screen.y) / size.y;
    const glm::vec4 nearH = invViewProjection * glm::vec4{ndcX, ndcY, -1.0F, 1.0F};
    const glm::vec4 farH = invViewProjection * glm::vec4{ndcX, ndcY, 1.0F, 1.0F};
    if (std::abs(nearH.w) < 1e-6F || std::abs(farH.w) < 1e-6F) {
        return std::nullopt;
    }
    const glm::vec3 origin = glm::vec3(nearH) / nearH.w;
    const glm::vec3 dir = glm::vec3(farH) / farH.w - origin;
    if (std::abs(dir.y) < 1e-5F) {
        return std::nullopt;
    }
    const float t = (planeY - origin.y) / dir.y;
    if (t <= 0.0F) {
        return std::nullopt;
    }
    return origin + dir * t;
}

} // namespace

DeploymentStage Deployment::Stage() const {
    if (m_inspectedEnemy) {
        return DeploymentStage::InspectingEnemy;
    }
    if (m_inspected) {
        return m_inspectedStage;
    }
    if (m_boxSelected) {
        return DeploymentStage::BoxHover;
    }
    if (m_padSelected) {
        return DeploymentStage::PadHover;
    }
    if (m_locked) {
        return DeploymentStage::ChoosingDirection;
    }
    return (m_preset || m_class) ? DeploymentStage::HoverGhost : DeploymentStage::Idle;
}

Game::Placement Deployment::Select(const Game& game, TowerPreset preset) {
    if (m_preset == preset) {
        Cancel();
        return Game::Placement::Allowed;
    }
    const auto result = game.CardAvailability(preset);
    if (result == Game::Placement::Allowed) {
        Cancel();
        m_preset = preset;
    }
    return result;
}

Game::Placement Deployment::SelectClass(const Game& game, td::TowerClass cls) {
    if (m_class == cls) {
        Cancel();
        return Game::Placement::Allowed;
    }
    const td::ClassRedeploySnapshot snapshot = game.GetRedeploySnapshotM1(cls);
    if (game.GetPhase() == Game::Phase::Victory || game.GetPhase() == Game::Phase::Defeat) {
        return Game::Placement::GameOver;
    }
    if (snapshot.remainingSec > 0.0F) {
        return Game::Placement::Redeploying;
    }
    if (game.Cost() < snapshot.deployCost) {
        return Game::Placement::InsufficientCost;
    }
    Cancel();
    m_class = cls;
    return Game::Placement::Allowed;
}

Game::Placement Deployment::SelectBox(const Game& game) {
    if (m_boxSelected) {
        Cancel();
        return Game::Placement::Allowed;
    }
    const auto result = game.BoxAvailability();
    if (result == Game::Placement::Allowed) {
        Cancel();
        m_boxSelected = true;
    }
    return result;
}

Game::Placement Deployment::ConfirmBox(Game& game, TileCoord cell) {
    if (!m_boxSelected) {
        return Game::Placement::NoSelection;
    }
    const auto result = game.PlaceBox(cell);
    if (result == Game::Placement::Allowed) {
        Cancel();
    }
    return result;
}

Game::Placement Deployment::SelectPad(const Game& game) {
    if (m_padSelected) {
        Cancel();
        return Game::Placement::Allowed;
    }
    const auto result = game.PadAvailability();
    if (result == Game::Placement::Allowed) {
        Cancel();
        m_padSelected = true;
    }
    return result;
}

Game::Placement Deployment::ConfirmPad(Game& game, TileCoord cell) {
    if (!m_padSelected) {
        return Game::Placement::NoSelection;
    }
    const auto result = game.PlacePad(cell);
    if (result == Game::Placement::Allowed) {
        Cancel();
    }
    return result;
}

void Deployment::Inspect(const Game& game, std::optional<TileCoord> cell) {
    if (m_preset || m_class || m_boxSelected || m_padSelected) {
        return;
    }
    m_inspected.reset();
    m_inspectedEnemy.reset();
    m_inspectedStage = DeploymentStage::Idle;
    if (!cell) {
        return;
    }
    if (game.FindTower(*cell)) {
        m_inspectedStage = DeploymentStage::InspectingTower;
    } else if (game.HasBox(*cell)) {
        m_inspectedStage = DeploymentStage::InspectingBox;
    } else if (game.HasRock(*cell)) {
        m_inspectedStage = DeploymentStage::InspectingRock;
    } else if (game.HasPad(*cell)) {
        m_inspectedStage = DeploymentStage::InspectingPad;
    } else if (game.FindPillar(*cell)) {
        m_inspectedStage = DeploymentStage::InspectingPillar;
    } else if (game.Grid().Contains(*cell) &&
               (game.HasResonance(*cell) || game.Grid().At(*cell).kind == TileKind::Pit ||
                game.Grid().At(*cell).effect != TileEffect::None)) {
        m_inspectedStage = DeploymentStage::InspectingFloor;
    } else {
        return;
    }
    m_inspected = cell;
}

void Deployment::InspectEnemy(const Game& game, std::uint32_t id) {
    if (!m_preset && !m_class && !m_boxSelected && !m_padSelected) {
        Cancel();
        if (game.FindEnemy(id)) {
            m_inspectedEnemy = id;
        }
    }
}

void Deployment::ValidateInspection(const Game& game) {
    if (m_inspectedEnemy && !game.FindEnemy(*m_inspectedEnemy)) {
        Cancel();
    }
    if (m_inspected) {
        const auto previous = m_inspectedStage;
        Inspect(game, m_inspected);
        if (m_inspectedStage != previous) {
            Cancel();
        }
    }
}

bool Deployment::Retreat(Game& game) {
    if (!m_inspected) {
        return false;
    }
    bool removed = false;
    switch (m_inspectedStage) {
        case DeploymentStage::InspectingTower: removed = game.RetreatTower(*m_inspected); break;
        case DeploymentStage::InspectingBox: removed = game.RetreatBox(*m_inspected); break;
        case DeploymentStage::InspectingRock: removed = game.RemoveRock(*m_inspected); break;
        default: break;
    }
    if (removed) {
        Cancel();
    }
    return removed;
}

Game::Placement Deployment::Lock(const Game& game, TileCoord cell) {
    if (Stage() != DeploymentStage::HoverGhost) {
        return Game::Placement::NoSelection;
    }
    if (m_class) {
        const auto result = game.CheckPlacementM1(cell, *m_class);
        if (result == Game::Placement::Allowed) {
            m_locked = TowerPlacement{cell, TowerPreset::Line, Facing::North};
        }
        return result;
    }
    const auto result = game.CheckPlacement(cell, *m_preset);
    if (result == Game::Placement::Allowed) {
        m_locked = TowerPlacement{cell, *m_preset, Facing::North};
    }
    return result;
}

void Deployment::Aim(Facing facing) {
    if (m_locked) {
        m_locked->facing = facing;
    }
}

Game::Placement Deployment::Confirm(Game& game) {
    if (!m_locked) {
        return Game::Placement::NoSelection;
    }
    const auto result = m_class ? game.PlaceTowerM1(m_locked->cell, *m_class, m_locked->facing)
                                : game.PlaceTower(*m_locked);
    if (result == Game::Placement::Allowed) {
        Cancel();
    } else {
        Back();
    }
    return result;
}

void Deployment::Back() {
    if (m_locked) {
        m_locked.reset();
    } else {
        Cancel();
    }
}

void Deployment::Cancel() {
    m_locked.reset();
    m_preset.reset();
    m_class.reset();
    m_inspected.reset();
    m_inspectedEnemy.reset();
    m_boxSelected = false;
    m_padSelected = false;
    m_inspectedStage = DeploymentStage::Idle;
}

Facing FacingFromHorizontalVector(glm::vec2 worldXZ) {
    // 施加极小顺时针偏置，使精确 45° 斜视角下的四向正交输入始终落在互不重合的四个扇区。
    constexpr float kQuarterPi = 0.25F * kFacingPi;
    float angle = std::atan2(worldXZ.y, worldXZ.x) + 1.0e-4F;
    if (angle > kFacingPi) {
        angle -= 2.0F * kFacingPi;
    }
    if (angle >= -kQuarterPi && angle < kQuarterPi) {
        return Facing::East;
    }
    if (angle >= kQuarterPi && angle < 3.0F * kQuarterPi) {
        return Facing::South;
    }
    if (angle >= -3.0F * kQuarterPi && angle < -kQuarterPi) {
        return Facing::North;
    }
    return Facing::West;
}

Facing FacingFromCameraDrag(const glm::mat4& view, glm::vec2 screenDelta) {
    // glm 列主序视图矩阵：第 0 行为摄像机右轴，第 2 行取负为摄像机前轴。
    glm::vec2 camRight{view[0][0], view[2][0]};
    const float rLen = glm::length(camRight);
    if (rLen > 1e-5F) {
        camRight /= rLen;
    } else {
        camRight = {1.0F, 0.0F};
    }
    // 俯视右手系：right=(+1,0) 时 forward=(0,-1)，即 (right.z, -right.x)
    const glm::vec2 camForward{camRight.y, -camRight.x};
    const glm::vec2 worldXZ = camRight * screenDelta.x + camForward * (-screenDelta.y);
    return FacingFromHorizontalVector(worldXZ);
}

std::optional<Facing> FacingAtCursor(const glm::mat4& viewProjection,
    const glm::vec3& center, float /*tileSize*/, glm::vec2 cursor,
    int width, int height, Facing current, bool* inDeadZone) {
    if (inDeadZone) {
        *inDeadZone = false;
    }
    const glm::vec2 size{static_cast<float>(width), static_cast<float>(height)};
    if (width <= 0 || height <= 0) {
        return std::nullopt;
    }
    const auto screenCenter = Project(viewProjection, center, size);
    if (!screenCenter || screenCenter->x < 0.0F || screenCenter->x >= size.x ||
        screenCenter->y < 0.0F || screenCenter->y >= size.y) {
        return std::nullopt;
    }

    const glm::vec2 delta = cursor - *screenCenter;
    if (glm::dot(delta, delta) < kAimDeadZone * kAimDeadZone) {
        if (inDeadZone) {
            *inDeadZone = true;
        }
        return current;
    }

    // 先由逆视图投影求出屏幕中心处的真实水平右/前正交基底，把拖拽位移映射到世界水平面。
    const glm::mat4 invVP = glm::inverse(viewProjection);
    const auto rightHit = IntersectHorizontalPlane(invVP, *screenCenter + glm::vec2{1.0F, 0.0F}, size, center.y);
    if (rightHit) {
        glm::vec2 camRight{rightHit->x - center.x, rightHit->z - center.z};
        const float rLen = glm::length(camRight);
        if (rLen > 1e-5F) {
            camRight /= rLen;
            const glm::vec2 camForward{camRight.y, -camRight.x};
            const glm::vec2 worldXZ = camRight * delta.x + camForward * (-delta.y);
            return FacingFromHorizontalVector(worldXZ);
        }
    }

    // 退化兜底：直接求光标射线与水平面 y = center.y 的交点。
    if (const auto hit = IntersectHorizontalPlane(invVP, cursor, size, center.y)) {
        const glm::vec2 worldXZ{hit->x - center.x, hit->z - center.z};
        if (glm::dot(worldXZ, worldXZ) > 1e-6F) {
            return FacingFromHorizontalVector(worldXZ);
        }
    }
    return FacingFromHorizontalVector({delta.x, delta.y});
}
