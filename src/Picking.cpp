#include "Picking.h"

#include <cmath>

Ray BuildRayFromScreen(const Camera& camera, float mouseX, float mouseY,
                       int windowWidth, int windowHeight,
                       int framebufferWidth, int framebufferHeight) {
    if (windowWidth <= 0 || windowHeight <= 0 ||
        framebufferWidth <= 0 || framebufferHeight <= 0) {
        return Ray{};
    }

    // 窗口逻辑坐标 → 帧缓冲像素（高 DPI 时两者不同）→ NDC。
    const float pixelX = mouseX * static_cast<float>(framebufferWidth) /
                         static_cast<float>(windowWidth);
    const float pixelY = mouseY * static_cast<float>(framebufferHeight) /
                         static_cast<float>(windowHeight);
    const float ndcX = 2.0F * pixelX / static_cast<float>(framebufferWidth) - 1.0F;
    const float ndcY = 1.0F - 2.0F * pixelY / static_cast<float>(framebufferHeight);

    const glm::mat4 inverseViewProjection =
        glm::inverse(camera.Projection() * camera.View());

    glm::vec4 nearPoint =
        inverseViewProjection * glm::vec4(ndcX, ndcY, -1.0F, 1.0F);
    glm::vec4 farPoint =
        inverseViewProjection * glm::vec4(ndcX, ndcY, 1.0F, 1.0F);
    if (nearPoint.w == 0.0F || farPoint.w == 0.0F) {
        return Ray{};
    }

    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;

    Ray ray;
    ray.origin = glm::vec3(nearPoint.x, nearPoint.y, nearPoint.z);
    const glm::vec3 toFar =
        glm::vec3(farPoint.x, farPoint.y, farPoint.z) - ray.origin;
    const float length = glm::length(toFar);
    if (length <= 1.0e-6F) {
        return Ray{};
    }
    ray.direction = toFar / length;
    return ray;
}

std::optional<glm::vec3> IntersectGroundPlane(const Ray& ray, float groundY) {
    if (std::abs(ray.direction.y) < 1.0e-6F) {
        return std::nullopt;
    }

    const float distance = (groundY - ray.origin.y) / ray.direction.y;
    if (distance <= 0.0F) {
        return std::nullopt;
    }

    return ray.origin + ray.direction * distance;
}
