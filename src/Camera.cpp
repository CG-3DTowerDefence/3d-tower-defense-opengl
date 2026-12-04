#include "Camera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace {

constexpr float kFovYDegrees = 45.0F;
constexpr float kNearPlane = 0.1F;
constexpr float kFarPlane = 500.0F;
constexpr float kPitchDegrees = 60.0F;
constexpr float kYawDegrees = 0.0F;
// 全景时地图在“受限方向”上占窗口的比例。0.9 表示两侧各留约 5% 边距。
constexpr float kScreenFill = 0.9F;
// 聚焦姿态下相机到目标格的距离。
constexpr float kFocusDistance = 6.0F;
// 全景与聚焦之间的过渡时长。
constexpr float kTransitionSeconds = 0.35F;

const glm::vec3 kWorldUp{0.0F, 1.0F, 0.0F};

float SmoothStep(float t) {
    return t * t * (3.0F - 2.0F * t);
}

} // namespace

void Camera::SetViewport(int width, int height) {
    m_aspect = (width > 0 && height > 0)
                   ? static_cast<float>(width) / static_cast<float>(height)
                   : 1.0F;

    if (m_mode == Mode::Overview) {
        m_pose = OverviewPose();
    } else if (m_mode == Mode::Returning) {
        // 退回过程中改变窗口尺寸时，更新终点，避免回到旧宽高比下的距离。
        m_endPose = OverviewPose();
    }
}

void Camera::SetBounds(const glm::vec3& min, const glm::vec3& max) {
    m_boundsMin = min;
    m_boundsMax = max;
    if (m_mode == Mode::Overview) {
        m_pose = OverviewPose();
    }
}

void Camera::FocusOn(const glm::vec3& target) {
    m_startPose = m_pose;
    m_endPose.target = target;
    m_endPose.distance = kFocusDistance;
    m_elapsed = 0.0F;
    m_mode = Mode::Focusing;
}

void Camera::ReturnToOverview() {
    if (m_mode == Mode::Overview || m_mode == Mode::Returning) {
        return;
    }

    m_startPose = m_pose;
    m_endPose = OverviewPose();
    m_elapsed = 0.0F;
    m_mode = Mode::Returning;
}

void Camera::MoveFocusTarget(const glm::vec3& delta) {
    if (m_mode == Mode::Focused) {
        m_pose.target += delta;
        m_pose.target.x =
            std::clamp(m_pose.target.x, m_boundsMin.x, m_boundsMax.x);
        m_pose.target.z =
            std::clamp(m_pose.target.z, m_boundsMin.z, m_boundsMax.z);
        m_endPose.target = m_pose.target;
    } else if (m_mode == Mode::Focusing) {
        m_endPose.target += delta;
        m_endPose.target.x =
            std::clamp(m_endPose.target.x, m_boundsMin.x, m_boundsMax.x);
        m_endPose.target.z =
            std::clamp(m_endPose.target.z, m_boundsMin.z, m_boundsMax.z);
    }
}

void Camera::Update(float deltaSeconds) {
    if (m_mode != Mode::Focusing && m_mode != Mode::Returning) {
        return;
    }
    if (deltaSeconds <= 0.0F) {
        return;
    }

    m_elapsed += deltaSeconds;
    const float t = std::min(m_elapsed / kTransitionSeconds, 1.0F);
    const float smooth = SmoothStep(t);

    m_pose.target = glm::mix(m_startPose.target, m_endPose.target, smooth);
    m_pose.distance = glm::mix(m_startPose.distance, m_endPose.distance, smooth);

    if (t >= 1.0F) {
        m_pose = m_endPose;
        m_mode = (m_mode == Mode::Focusing) ? Mode::Focused : Mode::Overview;
    }
}

glm::vec3 Camera::BackDirection() const {
    // 从目标点指向相机。yaw = 0 时相机位于目标点的 +Z 方向，朝 -Z 看。
    const float pitch = glm::radians(kPitchDegrees);
    const float yaw = glm::radians(kYawDegrees);
    return glm::vec3(std::cos(pitch) * std::sin(yaw),
                     std::sin(pitch),
                     std::cos(pitch) * std::cos(yaw));
}

glm::vec3 Camera::Position() const {
    return m_pose.target + BackDirection() * m_pose.distance;
}

glm::mat4 Camera::View() const {
    return glm::lookAt(Position(), m_pose.target, kWorldUp);
}

glm::mat4 Camera::Projection() const {
    return glm::perspective(glm::radians(kFovYDegrees), m_aspect,
                            kNearPlane, kFarPlane);
}

Camera::Pose Camera::OverviewPose() const {
    Pose pose;
    pose.target = (m_boundsMin + m_boundsMax) * 0.5F;
    pose.distance = FitDistance();
    return pose;
}

float Camera::FitDistance() const {
    const glm::vec3 back = BackDirection();
    const glm::vec3 right = glm::normalize(glm::cross(kWorldUp, back));
    const glm::vec3 up = glm::cross(back, right);
    const glm::vec3 center = (m_boundsMin + m_boundsMax) * 0.5F;

    const float tanHalfFovY =
        std::tan(glm::radians(kFovYDegrees) * 0.5F) * kScreenFill;
    const float tanHalfFovX = tanHalfFovY * m_aspect;

    // 相机放在 center + back * d 处。对包围盒每个角点 p：
    // 沿视线方向的深度是 d - dot(p - center, back)，
    // 它到画面中心的偏移是 dot(p - center, right) 和 dot(..., up)。
    // 要求偏移 / 深度 <= fill * tan(fov/2)，解出 d 的下界，取所有角点的最大值。
    // 受限方向会正好占窗口 kScreenFill，另一个方向按地图长宽比自然变窄。
    float distance = 1.0F;
    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec3 point{
            (corner & 1) != 0 ? m_boundsMax.x : m_boundsMin.x,
            (corner & 2) != 0 ? m_boundsMax.y : m_boundsMin.y,
            (corner & 4) != 0 ? m_boundsMax.z : m_boundsMin.z,
        };
        const glm::vec3 offset = point - center;
        const float alongBack = glm::dot(offset, back);
        const float horizontal = std::abs(glm::dot(offset, right));
        const float vertical = std::abs(glm::dot(offset, up));

        distance = std::max(distance, alongBack + vertical / tanHalfFovY);
        distance = std::max(distance, alongBack + horizontal / tanHalfFovX);
    }

    return distance;
}
