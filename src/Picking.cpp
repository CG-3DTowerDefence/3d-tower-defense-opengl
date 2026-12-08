#include "Picking.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

std::optional<float> IntersectBox(const Ray& ray, const glm::vec3& min,
                                 const glm::vec3& max) {
    float entry = 0.0F;
    float exit = std::numeric_limits<float>::infinity();
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(ray.direction[axis]) < 1.0e-6F) {
            if (ray.origin[axis] < min[axis] || ray.origin[axis] > max[axis]) {
                return std::nullopt;
            }
            continue;
        }
        const float a = (min[axis] - ray.origin[axis]) / ray.direction[axis];
        const float b = (max[axis] - ray.origin[axis]) / ray.direction[axis];
        entry = std::max(entry, std::min(a, b));
        exit = std::min(exit, std::max(a, b));
        if (entry > exit) {
            return std::nullopt;
        }
    }
    return entry;
}

struct TerrainHit {
    float distance = std::numeric_limits<float>::infinity();
    std::optional<TileCoord> cell;
};

TerrainHit PickTerrain(const Ray& ray, const MapGrid& grid, bool includeVoid = false) {
    TerrainHit hit;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            if (grid.At(cell).kind == TileKind::Void) {
                continue;
            }
            const TileBounds bounds = grid.BoundsOf(cell);
            const auto distance = IntersectBox(ray, bounds.min, bounds.max);
            if (distance && *distance < hit.distance) {
                hit = {*distance, cell};
            }
        }
    }
    if (includeVoid && std::abs(ray.direction.y) >= 1.0e-6F) {
        const float planeDist = (0.0F - ray.origin.y) / ray.direction.y;
        if (planeDist > 0.0F && planeDist < hit.distance) {
            const glm::vec3 planePoint = ray.origin + ray.direction * planeDist;
            if (const auto voidCell = grid.WorldToCell(planePoint);
                voidCell && grid.At(*voidCell).kind == TileKind::Void) {
                hit = {planeDist, *voidCell};
            }
        }
    }
    return hit;
}

} // namespace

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

std::optional<TileCoord> PickTile(const Ray& ray, const MapGrid& grid, bool includeVoid) {
    return PickTerrain(ray, grid, includeVoid).cell;
}

namespace {

std::optional<TileCoord> PickTowers(const Ray& ray, const Game& game, float closest) {
    std::optional<TileCoord> hit;
    for (const auto& tower : game.Towers()) {
        const auto& placement = tower.placement;
        const auto step = ForwardStep(placement.facing);
        const glm::vec3 forward{step.x, 0.0F, step.z};
        const glm::vec3 right{step.z, 0.0F, -step.x};
        const auto toLocal = [&](glm::vec3 world) {
            return glm::vec3{glm::dot(world, right), world.y, glm::dot(world, forward)};
        };
        const Ray local{toLocal(ray.origin - game.TowerBase(placement.cell)),
                        toLocal(ray.direction)};
        for (const TowerPart& part : kTowerParts) {
            const glm::vec3 half = part.size * 0.5F;
            const auto distance = IntersectBox(local, part.center - half, part.center + half);
            if (distance && *distance < closest) {
                closest = *distance;
                hit = placement.cell;
            }
        }
    }
    return hit;
}

std::optional<TileCoord> PickTerrainObjects(const Ray& ray, const Game& game, float closest) {
    std::optional<TileCoord> hit;
    const auto tryGeometry = [&](TileCoord cell, glm::vec3 origin, float radius, float height) {
        const glm::vec3 min = origin + glm::vec3{-radius, 0.0F, -radius};
        const glm::vec3 max = origin + glm::vec3{radius, height, radius};
        const auto distance = IntersectBox(ray, min, max);
        if (distance && *distance < closest) {
            closest = *distance;
            hit = cell;
        }
    };
    for (const auto cell : game.Boxes()) {
        tryGeometry(cell, game.Grid().CellCenter(cell), Game::kBoxHalfWidth, Game::kBoxHeight);
    }
    for (const auto cell : game.Pads()) {
        tryGeometry(cell, game.TowerBase(cell) - glm::vec3{0.0F, 0.12F, 0.0F},
                    Game::kPadHalfWidth, 0.12F);
    }
    for (const auto cell : game.Rocks()) {
        tryGeometry(cell, game.Grid().CellCenter(cell), Game::kRockHalfWidth, Game::kRockHeight);
    }
    for (const auto& pillar : game.Pillars()) {
        if (!pillar.collapsed && !pillar.fallStep) {
            tryGeometry(pillar.cell, game.Grid().CellCenter(pillar.cell),
                        Game::kPillarRadius, Game::kPillarHeight);
        }
    }
    return hit;
}

} // namespace

std::optional<TileCoord> PickStructure(const Ray& ray, const Game& game) {
    const auto terrain = PickTerrain(ray, game.Grid());
    const auto tower = PickTowers(ray, game, terrain.distance);
    return tower ? tower : PickTerrainObjects(ray, game, terrain.distance);
}

InspectionHit PickInspection(const Ray& ray, const Game& game) {
    const auto terrain = PickTerrain(ray, game.Grid());
    if (const auto tower = PickTowers(ray, game, terrain.distance)) {
        return {tower, std::nullopt};
    }
    float closest = terrain.distance;
    std::optional<std::uint32_t> enemyId;
    constexpr float halfWidth = Game::kEnemyHalfWidth;
    for (const auto& enemy : game.Enemies()) {
        const auto base = game.EnemyDisplayPosition(enemy);
        const float hw = halfWidth * enemy.visualScale;
        const float hh = Game::kEnemyCenterHeight * 2.0F * enemy.visualScale;
        const auto distance = IntersectBox(ray, base + glm::vec3{-hw, 0.0F, -hw},
            base + glm::vec3{hw, hh, hw});
        if (enemy.health > 0 && distance && *distance < closest) {
            closest = *distance;
            enemyId = enemy.id;
        }
    }
    if (enemyId) {
        return {std::nullopt, enemyId};
    }
    if (const auto object = PickTerrainObjects(ray, game, terrain.distance)) {
        return {object, std::nullopt};
    }
    return {terrain.cell, std::nullopt};
}
