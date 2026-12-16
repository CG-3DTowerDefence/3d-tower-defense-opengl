#include "Camera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace {

constexpr float kFovY = 45.0F;
constexpr float kNearPlane = 0.1F;
constexpr float kFarPlane = 500.0F;
constexpr float kScreenFill = 0.9F;
constexpr float kFocusDistance = 8.5F;
constexpr float kTransitionSeconds = 0.35F;
constexpr float kOrbitalPitch = 46.0F;
constexpr float kMinPitch = 28.0F;
constexpr float kMaxPitch = 82.0F;
constexpr float kMinDistance = 4.0F;
constexpr float kDegreesPerPixel = 0.28F;
const glm::vec3 kWorldUp{0.0F, 1.0F, 0.0F};

} // namespace

void Camera::SetViewport(int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    if (aspect == m_aspect) {
        return;
    }
    m_aspect = aspect;
    if (m_mode == Mode::Overview) {
        m_pose = OverviewPose();
    } else if (m_mode == Mode::Returning) {
        m_endPose.distance = FitDistance();
    }
}

void Camera::SetBounds(const glm::vec3& min, const glm::vec3& max, bool orbital) {
    m_orbital = orbital;
    m_boundsMin = min;
    m_boundsMax = max;
    m_pose.target.x = std::clamp(m_pose.target.x, m_boundsMin.x, m_boundsMax.x);
    m_pose.target.z = std::clamp(m_pose.target.z, m_boundsMin.z, m_boundsMax.z);
    if (m_mode == Mode::Overview) {
        m_pose = OverviewPose();
    } else if (m_mode == Mode::Returning) {
        m_endPose = OverviewPose();
    }
}

void Camera::FocusOn(const glm::vec3& target) {
    m_startFocusWeight = FocusWeight();
    m_focusAnchor = target;
    m_startPose = m_pose;
    m_endPose = m_pose;
    m_endPose.target = target;
    m_endPose.distance = kFocusDistance;
    m_elapsed = 0.0F;
    m_mode = Mode::Focusing;
}

void Camera::ReturnToOverview() {
    if (m_mode == Mode::Overview || m_mode == Mode::Returning) {
        return;
    }
    m_startFocusWeight = FocusWeight();
    m_startPose = m_pose;
    m_endPose = OverviewPose();
    m_endPose.yaw = m_startPose.yaw + std::remainder(
        m_endPose.yaw - m_startPose.yaw, 360.0F);
    m_elapsed = 0.0F;
    m_mode = Mode::Returning;
}

void Camera::Update(float deltaSeconds) {
    if (!IsAnimating() || deltaSeconds <= 0.0F) {
        return;
    }
    m_elapsed += deltaSeconds;
    const float t = std::min(m_elapsed / kTransitionSeconds, 1.0F);
    const float smooth = t * t * (3.0F - 2.0F * t);
    m_pose.target = glm::mix(m_startPose.target, m_endPose.target, smooth);
    m_pose.distance = glm::mix(m_startPose.distance, m_endPose.distance, smooth);
    m_pose.yaw = glm::mix(m_startPose.yaw, m_endPose.yaw, smooth);
    m_pose.pitch = glm::mix(m_startPose.pitch, m_endPose.pitch, smooth);
    if (t >= 1.0F) {
        m_mode = (m_mode == Mode::Focusing) ? Mode::Focused : Mode::Overview;
        m_pose = (m_mode == Mode::Overview) ? OverviewPose() : m_endPose;
    }
}

void Camera::Pan(float right, float forward, float deltaSeconds) {
    glm::vec2 input{right, forward};
    const float length = glm::length(input);
    if (length == 0.0F || deltaSeconds <= 0.0F) {
        return;
    }
    m_mode = Mode::Manual;
    input /= std::max(1.0F, length);
    const float yaw = glm::radians(m_pose.yaw);
    const glm::vec3 rightAxis{std::cos(yaw), 0.0F, -std::sin(yaw)};
    const glm::vec3 forwardAxis{-std::sin(yaw), 0.0F, -std::cos(yaw)};
    const float speed = std::clamp(m_pose.distance * 0.5F, 2.5F, 18.0F);
    m_pose.target += (rightAxis * input.x + forwardAxis * input.y) * speed * deltaSeconds;
    m_pose.target.x = std::clamp(m_pose.target.x, m_boundsMin.x, m_boundsMax.x);
    m_pose.target.z = std::clamp(m_pose.target.z, m_boundsMin.z, m_boundsMax.z);
}

void Camera::Zoom(float amount) {
    if (amount == 0.0F) {
        return;
    }
    m_mode = Mode::Manual;
    const float maxDistance = std::max(36.0F, FitDistance() * 1.45F);
    m_pose.distance = std::clamp(m_pose.distance * std::exp(-amount),
                                 kMinDistance, maxDistance);
}

void Camera::Orbit(float deltaX, float deltaY) {
    if (deltaX == 0.0F && deltaY == 0.0F) {
        return;
    }
    m_mode = Mode::Manual;
    m_pose.yaw = std::remainder(m_pose.yaw - deltaX * kDegreesPerPixel, 360.0F);
    m_pose.pitch = std::clamp(m_pose.pitch + deltaY * kDegreesPerPixel,
                              kMinPitch, kMaxPitch);
}

glm::vec3 Camera::BackDirection(const Pose& pose) {
    const float pitch = glm::radians(pose.pitch);
    const float yaw = glm::radians(pose.yaw);
    return {std::cos(pitch) * std::sin(yaw), std::sin(pitch),
            std::cos(pitch) * std::cos(yaw)};
}

void Camera::SetCinematicPose(const glm::vec3& eye, const glm::vec3& target, float focus) {
    const glm::vec3 offset = eye - target;
    const float distance = glm::length(offset);
    if (distance < 0.10F) return;
    const glm::vec3 back = offset / distance;
    m_pose = {target, distance, glm::degrees(std::atan2(back.x, back.z)),
              glm::degrees(std::asin(std::clamp(back.y, -0.998F, 0.998F)))};
    m_mode = Mode::Manual;
    m_cinematicFocus = focus;
}

glm::vec3 Camera::Position() const {
    return m_pose.target + BackDirection(m_pose) * m_pose.distance;
}

float Camera::FocusDistance() const {
    if (m_mode == Mode::Focusing || m_mode == Mode::Focused || m_mode == Mode::Returning) {
        return std::max(glm::dot(Position() - m_focusAnchor, BackDirection(m_pose)), 0.5F);
    }
    return m_pose.distance;
}

float Camera::FocusWeight() const {
    const float t = std::clamp(m_elapsed / kTransitionSeconds, 0.0F, 1.0F);
    const float smooth = t * t * (3.0F - 2.0F * t);
    switch (m_mode) {
        case Mode::Focused: return 1.0F;
        case Mode::Focusing: return glm::mix(m_startFocusWeight, 1.0F, smooth);
        case Mode::Returning: return glm::mix(m_startFocusWeight, 0.0F, smooth);
        case Mode::Overview: return 0.0F;
        case Mode::Manual: return m_cinematicFocus;
    }
    return 0.0F;
}

glm::mat4 Camera::View() const {
    return glm::lookAt(Position(), m_pose.target, kWorldUp);
}

glm::mat4 Camera::Projection() const {
    return glm::perspective(glm::radians(kFovY), m_aspect, kNearPlane, kFarPlane);
}

Camera::Pose Camera::OverviewPose() const {
    Pose pose;
    pose.target = (m_boundsMin + m_boundsMax) * 0.5F;
    if (m_orbital) pose.pitch = kOrbitalPitch;
    pose.distance = FitDistance();
    return pose;
}

float Camera::FitDistance() const {
    Pose overview;
    if (m_orbital) overview.pitch = kOrbitalPitch;
    const glm::vec3 back = BackDirection(overview);
    const glm::vec3 right = glm::normalize(glm::cross(kWorldUp, back));
    const glm::vec3 up = glm::cross(back, right);
    const glm::vec3 center = (m_boundsMin + m_boundsMax) * 0.5F;
    const float tanHalfFovY = std::tan(glm::radians(kFovY) * 0.5F) * kScreenFill;
    const float tanHalfFovX = tanHalfFovY * m_aspect;

    // Fit all eight corners of the scene bounds into the perspective frustum.
    float distance = 1.0F;
    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec3 point{
            (corner & 1) != 0 ? m_boundsMax.x : m_boundsMin.x,
            (corner & 2) != 0 ? m_boundsMax.y : m_boundsMin.y,
            (corner & 4) != 0 ? m_boundsMax.z : m_boundsMin.z,
        };
        const glm::vec3 offset = point - center;
        const float depthOffset = glm::dot(offset, back);
        distance = std::max(distance, depthOffset + std::abs(glm::dot(offset, up)) / tanHalfFovY);
        distance = std::max(distance, depthOffset + std::abs(glm::dot(offset, right)) / tanHalfFovX);
    }
    return m_orbital ? std::max(22.5F, distance) : distance;
}
