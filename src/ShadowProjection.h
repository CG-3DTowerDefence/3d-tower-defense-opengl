#pragma once

#include <glm/glm.hpp>

#include <array>

inline constexpr int kCascadeCount = 4;
inline constexpr float kCascadeBlendFraction = 0.10F;

struct ShadowVolume {
    glm::mat4 matrix{1.0F};
    glm::vec2 extent{1.0F};
    float depthSpan = 1.0F;
};

struct CascadeSettings {
    float lambda = 0.6F;
    float maxDistance = 40.0F;
    bool stabilize = true;
    bool blend = true;
    bool visualize = false;
};

struct ShadowLayout {
    ShadowVolume single;
    std::array<ShadowVolume, kCascadeCount> cascades{};
    glm::vec4 splits{0.0F};
    float cameraNear = 0.0F;
};

ShadowLayout FitShadows(const glm::vec3& sceneMin, const glm::vec3& sceneMax,
                        const glm::vec3& lightDirection, const glm::mat4& view,
                        const glm::mat4& projection, const CascadeSettings& settings,
                        bool useCascades, int resolution, float filterMargin);
