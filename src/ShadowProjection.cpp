#include "ShadowProjection.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float kFrustumMargin = 0.25F;
constexpr float kRadiusStepsPerUnit = 16.0F;

struct Bounds {
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{-std::numeric_limits<float>::max()};

    void Add(const glm::vec3& point) {
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
};

ShadowVolume Volume(const glm::mat4& lightView, const Bounds& bounds, const Bounds& casters) {
    // Every layer uses the light-space depth of the complete map and its structures.
    const float nearPlane = -casters.high.z;
    const float farPlane = -casters.low.z;
    return {glm::ortho(bounds.low.x, bounds.high.x, bounds.low.y, bounds.high.y,
                       nearPlane, farPlane) * lightView,
            glm::vec2(bounds.high - bounds.low), farPlane - nearPlane};
}

Bounds FitSlice(float nearPlane, float farPlane, const glm::mat4& projection,
                const glm::mat4& cameraToLight, int resolution, bool stabilize, float filterMargin) {
    const glm::vec2 slope{1.0F / projection[0][0], 1.0F / projection[1][1]};
    std::array<glm::vec3, 8> corners{};
    glm::vec3 center{0.0F};
    std::size_t i = 0;
    for (const float depth : {nearPlane, farPlane}) {
        for (const float x : {-1.0F, 1.0F}) {
            for (const float y : {-1.0F, 1.0F}) {
                corners[i] = {x * slope.x * depth, y * slope.y * depth, -depth};
                center += corners[i++];
            }
        }
    }
    center /= static_cast<float>(corners.size());

    Bounds bounds;
    if (stabilize) {
        // The camera's rigid transform preserves distances. Fit the sphere in
        // view space so rotating the camera cannot change its measured radius.
        float radius = 0.0F;
        for (const auto& corner : corners) {
            radius = std::max(radius, glm::length(corner - center));
        }
        // Leave room for the widest filter and the displacement from snapping.
        radius = std::ceil((radius + filterMargin) * kRadiusStepsPerUnit) / kRadiusStepsPerUnit;
        radius *= static_cast<float>(resolution) / static_cast<float>(resolution - 2);
        const float texel = 2.0F * radius / static_cast<float>(resolution);
        glm::vec3 lightCenter{cameraToLight * glm::vec4(center, 1.0F)};
        lightCenter.x = std::round(lightCenter.x / texel) * texel;
        lightCenter.y = std::round(lightCenter.y / texel) * texel;
        bounds.low = lightCenter - glm::vec3{radius};
        bounds.high = lightCenter + glm::vec3{radius};
    } else {
        for (const auto& corner : corners) {
            bounds.Add(glm::vec3{cameraToLight * glm::vec4(corner, 1.0F)});
        }
        bounds.low -= glm::vec3{filterMargin};
        bounds.high += glm::vec3{filterMargin};
    }
    return bounds;
}

} // namespace

ShadowLayout FitShadows(const glm::vec3& sceneMin, const glm::vec3& sceneMax,
                        const glm::vec3& lightDirection, const glm::mat4& view,
                        const glm::mat4& projection, const CascadeSettings& settings,
                        bool useCascades, int resolution, float filterMargin) {
    // The light view has a fixed world anchor. Moving it with the camera would
    // also move the texel grid we are trying to stabilize.
    const glm::vec3 center = (sceneMin + sceneMax) * 0.5F;
    const auto lightView = glm::lookAt(center + lightDirection * glm::length(sceneMax - sceneMin),
                                      center, {0.0F, 1.0F, 0.0F});
    Bounds scene;
    for (const float x : {sceneMin.x, sceneMax.x}) {
        for (const float y : {sceneMin.y, sceneMax.y}) {
            for (const float z : {sceneMin.z, sceneMax.z}) {
                scene.Add(glm::vec3{lightView * glm::vec4{x, y, z, 1.0F}});
            }
        }
    }
    scene.low -= glm::vec3{kFrustumMargin};
    scene.high += glm::vec3{kFrustumMargin};

    ShadowLayout layout;
    layout.single = Volume(lightView, scene, scene);
    if (!useCascades) {
        return layout;
    }

    // Read positive near/far distances from the OpenGL perspective matrix.
    const float nearPlane = projection[3][2] / (projection[2][2] - 1.0F);
    const float farPlane = std::min(settings.maxDistance, projection[3][2] / (projection[2][2] + 1.0F));
    layout.cameraNear = nearPlane;
    const glm::mat4 cameraToLight = lightView * glm::inverse(view);
    float previousStart = nearPlane;
    float start = nearPlane;
    for (int i = 0; i < kCascadeCount; ++i) {
        const float fraction = static_cast<float>(i + 1) / static_cast<float>(kCascadeCount);
        const float linear = glm::mix(nearPlane, farPlane, fraction);
        const float logarithmic = nearPlane * std::pow(farPlane / nearPlane, fraction);
        const float end = glm::mix(linear, logarithmic, settings.lambda);
        const float overlap = settings.blend ? (start - previousStart) * kCascadeBlendFraction : 0.0F;
        const auto bounds = FitSlice(start - overlap, end, projection, cameraToLight,
                                     resolution, settings.stabilize, filterMargin);
        layout.splits[i] = end;
        layout.cascades[i] = Volume(lightView, bounds, scene);
        previousStart = start;
        start = end;
    }
    return layout;
}
