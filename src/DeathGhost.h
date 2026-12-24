#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace td {

enum class DeathGhostTier : std::uint8_t { Normal, Elite, Boss };

struct DeathGhostFrame {
    glm::vec3 scale{1.0F};
    float tiltRadians = 0.0F;
    float shift = 0.0F;
    float sink = 0.0F;
    float dissolve = 0.0F;
    float hitFlash = 0.0F;
};

inline float DeathGhostDuration(float eventDuration, DeathGhostTier tier) {
    const float base = std::max(eventDuration, 0.05F);
    switch (tier) {
        case DeathGhostTier::Elite: return std::max(base, 0.85F);
        case DeathGhostTier::Boss: return std::max(base, 1.45F);
        case DeathGhostTier::Normal: return base;
    }
    return base;
}

// Pure presentation timeline: logic death has already settled before this is evaluated.
inline DeathGhostFrame EvaluateDeathGhostFrame(float ageSeconds, float durationSeconds, int style) {
    const float duration = std::max(durationSeconds, 0.05F);
    const float age = std::clamp(ageSeconds, 0.0F, duration);
    constexpr float kImpactEnd = 0.050F;
    const float collapseEnd = std::min(duration, kImpactEnd + std::clamp(duration * 0.36F, 0.20F, 0.48F));
    const float dissolveStart = std::max(kImpactEnd, collapseEnd - 0.030F);

    const float impact = std::clamp(age / kImpactEnd, 0.0F, 1.0F);
    const float impactEase = impact * impact * (3.0F - 2.0F * impact);
    const float collapse = std::clamp((age - kImpactEnd) / std::max(collapseEnd - kImpactEnd, 1.0e-4F), 0.0F, 1.0F);
    const float collapseEase = 1.0F - std::pow(1.0F - collapse, 3.0F);
    const float dissolve = std::clamp((age - dissolveStart) / std::max(duration - dissolveStart, 1.0e-4F), 0.0F, 1.0F);
    const float dissolveEase = dissolve * dissolve * (3.0F - 2.0F * dissolve);

    DeathGhostFrame frame{};
    const float impactXZ = 1.0F + 0.08F * (1.0F - impactEase);
    const float impactY = 1.0F - 0.16F * (1.0F - impactEase);
    const float shrink = 1.0F - 0.22F * dissolveEase;
    frame.scale.x = impactXZ * (1.0F + 0.06F * collapseEase) * shrink;
    frame.scale.z = frame.scale.x;
    frame.scale.y = impactY * (1.0F - 0.50F * collapseEase) * shrink;

    const float tiltDegrees = style == 2 ? 28.0F : (style == 1 ? 52.0F : (style == 3 ? 34.0F : 78.0F));
    frame.tiltRadians = glm::radians(tiltDegrees) * collapseEase;
    frame.shift = 0.10F * collapseEase;
    const float collapseSink = style == 2 ? 0.38F : (style == 3 ? 0.10F : 0.0F);
    frame.sink = collapseSink * collapseEase + 0.20F * dissolveEase;
    frame.dissolve = dissolveEase;
    frame.hitFlash = age < kImpactEnd ? 0.92F * (1.0F - age / kImpactEnd) : 0.0F;
    return frame;
}

inline glm::mat4 ApplyDeathGhostFrame(const glm::mat4& baseModel, const glm::vec3& hitDirection,
                                      const DeathGhostFrame& frame) {
    glm::vec3 direction{hitDirection.x, 0.0F, hitDirection.z};
    if (glm::dot(direction, direction) < 1.0e-8F) direction = {0.0F, 0.0F, 1.0F};
    direction = glm::normalize(direction);
    const glm::vec3 up{0.0F, 1.0F, 0.0F};
    const glm::vec3 axis = glm::normalize(glm::cross(up, direction));
    const glm::vec3 pivot{baseModel[3]};
    const glm::vec3 offset = direction * frame.shift - up * frame.sink;
    return glm::translate(glm::mat4{1.0F}, pivot + offset) *
           glm::rotate(glm::mat4{1.0F}, frame.tiltRadians, axis) *
           glm::scale(glm::mat4{1.0F}, frame.scale) *
           glm::translate(glm::mat4{1.0F}, -pivot) * baseModel;
}

} // namespace td
