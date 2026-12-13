#include "Primitives.h"

#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <utility>
#include <vector>

namespace {

void AddQuad(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
             const std::array<glm::vec3, 4>& corners, const glm::vec3& color) {
    const glm::vec3 normal = glm::normalize(glm::cross(corners[1] - corners[0],
                                                       corners[2] - corners[0]));
    const auto base = static_cast<std::uint32_t>(vertices.size());
    const auto tangent = glm::normalize(corners[3] - corners[0]);
    const float sign = glm::dot(glm::cross(normal, tangent), corners[1] - corners[0]) < 0.0F ? -1.0F : 1.0F;
    constexpr std::array<glm::vec2, 4> uvs{{{0, 0}, {0, 1}, {1, 1}, {1, 0}}};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const auto& corner = corners[i];
        vertices.push_back({{corner.x, corner.y, corner.z},
                            {color.x, color.y, color.z},
                            {normal.x, normal.y, normal.z},
                            {uvs[i].x, uvs[i].y}, {tangent.x, tangent.y, tangent.z, sign}});
    }
    indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

void AddTriangle(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                 const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                 const glm::vec3& color) {
    const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
    for (const glm::vec3& p : {a, b, c}) {
        indices.push_back(static_cast<std::uint32_t>(vertices.size()));
        vertices.push_back({{p.x, p.y, p.z}, {color.r, color.g, color.b},
                            {normal.x, normal.y, normal.z}});
    }
}

void AddBox(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
            const glm::vec3& min, const glm::vec3& max, const glm::vec3& color) {
    const glm::vec3 a{min.x, min.y, min.z};
    const glm::vec3 b{max.x, min.y, min.z};
    const glm::vec3 c{max.x, min.y, max.z};
    const glm::vec3 d{min.x, min.y, max.z};
    const glm::vec3 e{min.x, max.y, min.z};
    const glm::vec3 f{max.x, max.y, min.z};
    const glm::vec3 g{max.x, max.y, max.z};
    const glm::vec3 h{min.x, max.y, max.z};

    AddQuad(vertices, indices, {e, h, g, f}, color);
    AddQuad(vertices, indices, {a, b, c, d}, color);
    AddQuad(vertices, indices, {b, a, e, f}, color);
    AddQuad(vertices, indices, {d, c, g, h}, color);
    AddQuad(vertices, indices, {a, d, h, e}, color);
    AddQuad(vertices, indices, {c, b, f, g}, color);
}

glm::vec3 TileColor(const Tile& tile) {
    switch (tile.effect) {
        case TileEffect::Originium:
            return tile.kind == TileKind::Goal ? glm::vec3{0.44F, 0.59F, 0.33F}
                                               : glm::vec3{0.52F, 0.25F, 0.49F};
        case TileEffect::Heal: return {0.27F, 0.63F, 0.40F};
        case TileEffect::Haste: return {0.24F, 0.53F, 0.73F};
        case TileEffect::None: break;
    }
    switch (tile.kind) {
        case TileKind::Ground: return {0.19F, 0.24F, 0.30F};
        case TileKind::Build: return tile.height > 0.0F
            ? glm::vec3{0.29F, 0.43F, 0.64F} : glm::vec3{0.22F, 0.39F, 0.42F};
        case TileKind::Path: return tile.boxAllowed ? glm::vec3{0.57F, 0.46F, 0.29F}
                                                   : glm::vec3{0.53F, 0.40F, 0.27F};
        case TileKind::Start: return {0.76F, 0.28F, 0.19F};
        case TileKind::Goal: return {0.28F, 0.66F, 0.44F};
        case TileKind::Obstacle: return {0.37F, 0.33F, 0.40F};
        case TileKind::Pit: return {0.10F, 0.13F, 0.24F};
        case TileKind::Void: return {0.0F, 0.0F, 0.0F};
        case TileKind::Fence: return {0.30F, 0.52F, 0.38F};
        case TileKind::NoDeployGround: return {0.14F, 0.16F, 0.18F};
        case TileKind::NoDeployHighGround: return {0.16F, 0.19F, 0.24F};
    }
    return glm::vec3{1.0F};
}

// Low industrial railing: 0.34-unit gunmetal posts + two amber warning rails per
// exposed cell edge. Shared edges between equal-height fence cells are skipped so a
// painted run merges into one continuous outer contour.
constexpr float kFencePostHeight = 0.34F;

void AddFenceRails(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                   const MapGrid& grid, TileCoord cell, const Tile& tile) {
    const glm::vec3 center = grid.CellCenter(cell);
    const float half = grid.TileSize() * 0.5F;
    const float top = tile.height;
    constexpr glm::vec3 kPostColor{0.10F, 0.12F, 0.15F};
    constexpr glm::vec3 kRailColor{0.72F, 0.42F, 0.10F};
    constexpr float kRailHalfThickness = 0.022F;
    constexpr float kRailHalfHeight = 0.018F;
    constexpr float kPostHalf = 0.045F;
    constexpr float kRailLowY = 0.115F;
    constexpr float kRailHighY = 0.285F;
    constexpr std::array<TileCoord, 4> kSides{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    for (const TileCoord side : kSides) {
        const TileCoord neighbor{cell.x + side.x, cell.z + side.z};
        if (grid.Contains(neighbor)) {
            const Tile& next = grid.At(neighbor);
            if (next.kind == TileKind::Fence && std::abs(next.height - tile.height) < 1e-3F) {
                continue; // interior shared edge: let the run read as one continuous fence
            }
        }
        const bool alongZ = side.x != 0;
        const float edge = alongZ ? center.x + static_cast<float>(side.x) * (half - 0.035F)
                                  : center.z + static_cast<float>(side.z) * (half - 0.035F);
        const auto rail = [&](float railY) {
            if (alongZ) {
                AddBox(vertices, indices,
                       {edge - kRailHalfThickness, top + railY - kRailHalfHeight, center.z - half},
                       {edge + kRailHalfThickness, top + railY + kRailHalfHeight, center.z + half},
                       kRailColor);
            } else {
                AddBox(vertices, indices,
                       {center.x - half, top + railY - kRailHalfHeight, edge - kRailHalfThickness},
                       {center.x + half, top + railY + kRailHalfHeight, edge + kRailHalfThickness},
                       kRailColor);
            }
        };
        rail(kRailLowY);
        rail(kRailHighY);
        if (alongZ) {
            AddBox(vertices, indices, {edge - kPostHalf, top - 0.02F, center.z - kPostHalf},
                   {edge + kPostHalf, top + kFencePostHeight, center.z + kPostHalf}, kPostColor);
        } else {
            AddBox(vertices, indices, {center.x - kPostHalf, top - 0.02F, edge - kPostHalf},
                   {center.x + kPostHalf, top + kFencePostHeight, edge + kPostHalf}, kPostColor);
        }
    }
}

} // namespace

Mesh CreateScenePropMesh(ScenePropKind kind) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const auto box = [&](glm::vec3 center, glm::vec3 size, glm::vec3 color) {
        AddBox(vertices, indices, center - size * 0.5F, center + size * 0.5F, color);
    };
    const auto beam = [&](glm::vec3 a, glm::vec3 b, float width, glm::vec3 color) {
        const glm::vec3 axis = glm::normalize(b - a);
        const glm::vec3 reference = std::abs(axis.x) < 0.9F ? glm::vec3{1, 0, 0} : glm::vec3{0, 0, 1};
        const glm::vec3 u = glm::normalize(glm::cross(axis, reference));
        const glm::vec3 v = glm::cross(u, axis);
        const std::size_t first = vertices.size();
        const float half = width * 0.5F;
        AddBox(vertices, indices, {-half, 0, -half}, {half, glm::length(b - a), half}, color);
        const glm::mat3 frame{u, axis, v};
        for (std::size_t i = first; i < vertices.size(); ++i) {
            auto& vertex = vertices[i];
            const glm::vec3 p = a + frame * glm::vec3{vertex.position[0], vertex.position[1], vertex.position[2]};
            const glm::vec3 n = frame * glm::vec3{vertex.normal[0], vertex.normal[1], vertex.normal[2]};
            const glm::vec3 t = frame * glm::vec3{vertex.tangent[0], vertex.tangent[1], vertex.tangent[2]};
            for (int j = 0; j < 3; ++j) {
                vertex.position[j] = p[j];
                vertex.normal[j] = n[j];
                vertex.tangent[j] = t[j];
            }
        }
    };
    const auto faceted = [&](glm::vec3 center, glm::vec2 radius, float height, float taper,
                             glm::vec2 lean, int sides, glm::vec3 color, bool crystal) {
        const glm::vec3 tip = center + glm::vec3{lean.x, height, lean.y};
        const auto ring = [&](int i, bool upper) {
            const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
            const float irregular = crystal ? 1.0F : 0.83F + 0.15F * std::cos(angle * 3.0F + 0.7F);
            const glm::vec3 p{std::sin(angle) * radius.x * irregular, 0.0F,
                              std::cos(angle) * radius.y * irregular};
            return upper ? center + p * taper + (tip - center) * (crystal ? 0.70F : 0.83F) : center + p;
        };
        for (int i = 0; i < sides; ++i) {
            const auto low = ring(i, false), nextLow = ring(i + 1, false);
            const auto high = ring(i, true), nextHigh = ring(i + 1, true);
            const glm::vec3 face = color * (0.84F + 0.055F * static_cast<float>(i % 4));
            AddQuad(vertices, indices, {low, nextLow, nextHigh, high}, face);
            AddTriangle(vertices, indices, high, nextHigh, tip, color);
            AddTriangle(vertices, indices, nextLow, low, center, face);
        }
    };
    constexpr glm::vec3 gunmetal{0.23F, 0.26F, 0.28F};
    constexpr glm::vec3 amber{0.76F, 0.45F, 0.15F};
    switch (kind) {
        case ScenePropKind::Searchlight: {
            box({0, 0.05F, 0}, {0.44F, 0.10F, 0.40F}, gunmetal);
            box({0, 0.48F, 0}, {0.13F, 0.82F, 0.13F}, gunmetal * 1.20F);
            box({0, 0.91F, 0}, {0.36F, 0.09F, 0.18F}, gunmetal);
            for (const float x : {-0.14F, 0.14F}) {
                box({x, 0.98F, 0}, {0.055F, 0.18F, 0.15F}, gunmetal);
            }
            const auto lensBack = kSearchlightHead - kSearchlightDirection * 0.055F;
            beam(kSearchlightHead - kSearchlightDirection * 0.31F, lensBack, 0.29F, gunmetal);
            beam(lensBack, kSearchlightHead, 0.24F, {0.86F, 0.79F, 0.55F});
            break;
        }
        case ScenePropKind::Container:
            box({0, 0.28F, 0}, {0.89F, 0.51F, 0.60F}, {0.33F, 0.47F, 0.45F});
            for (const float z : {-0.31F, 0.31F}) {
                for (const float x : {-0.38F, -0.19F, 0.0F, 0.19F, 0.38F}) {
                    box({x, 0.28F, z}, {0.045F, 0.48F, 0.034F}, {0.42F, 0.54F, 0.51F});
                }
            }
            for (const float y : {0.045F, 0.52F}) {
                box({0, y, 0}, {0.93F, 0.08F, 0.65F}, gunmetal);
            }
            box({-0.20F, 0.34F, 0.337F}, {0.16F, 0.09F, 0.025F}, {0.73F, 0.68F, 0.52F});
            break;
        case ScenePropKind::Barricade: {
            constexpr glm::vec3 concrete{0.54F, 0.51F, 0.46F};
            box({0, 0.06F, 0}, {0.92F, 0.12F, 0.53F}, concrete * 0.82F);
            const glm::vec3 a{-0.43F, 0.12F, 0.24F}, b{0.43F, 0.12F, 0.24F};
            const glm::vec3 c{0.40F, 0.42F, 0.095F}, d{-0.40F, 0.42F, 0.095F};
            const auto back = [](glm::vec3 p) { return glm::vec3{p.x, p.y, -p.z}; };
            AddQuad(vertices, indices, {a, b, c, d}, concrete);
            AddQuad(vertices, indices, {back(b), back(a), back(d), back(c)}, concrete);
            AddQuad(vertices, indices, {back(a), a, d, back(d)}, concrete * 0.91F);
            AddQuad(vertices, indices, {b, back(b), back(c), c}, concrete * 0.91F);
            box({0, 0.418F, 0}, {0.80F, 0.047F, 0.197F}, gunmetal);
            for (const float x : {-0.29F, -0.10F, 0.10F, 0.29F}) {
                box({x, 0.42F, 0}, {0.086F, 0.052F, 0.199F}, amber);
            }
            break;
        }
        case ScenePropKind::OriginiumCrystal:
        case ScenePropKind::IceCrystal: {
            const bool ice = kind == ScenePropKind::IceCrystal;
            const glm::vec3 color = ice ? glm::vec3{0.47F, 0.76F, 0.86F} : glm::vec3{0.79F, 0.30F, 0.12F};
            faceted({0.035F, 0, -0.04F}, {0.18F, 0.16F}, 0.91F, 0.74F, {0.08F, -0.04F}, 6, color, true);
            faceted({-0.18F, 0, 0.10F}, {0.12F, 0.13F}, 0.59F, 0.67F, {-0.14F, 0.04F}, 5, color * 0.81F, true);
            faceted({0.19F, 0, 0.12F}, {0.11F, 0.12F}, 0.48F, 0.66F, {0.11F, 0.12F}, 5, color * 0.94F, true);
            break;
        }
        case ScenePropKind::BoulderCluster:
            faceted({-0.09F, 0, -0.10F}, {0.34F, 0.30F}, 0.58F, 0.59F, {-0.09F, 0.06F}, 7,
                    {0.41F, 0.39F, 0.34F}, false);
            faceted({0.25F, 0, 0.14F}, {0.18F, 0.17F}, 0.25F, 0.50F, {0.02F, 0.02F}, 6,
                    {0.51F, 0.47F, 0.39F}, false);
            faceted({-0.25F, 0, 0.22F}, {0.13F, 0.15F}, 0.19F, 0.52F, {0.02F, -0.02F}, 5,
                    {0.45F, 0.42F, 0.36F}, false);
            break;
        case ScenePropKind::BeaconTower: {
            box({0, 0.045F, 0}, {0.47F, 0.09F, 0.47F}, gunmetal);
            constexpr glm::vec2 corners[]{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            const auto point = [&](int i, float y) {
                const auto offset = corners[i % 4] * (0.18F - 0.06F * y);
                return glm::vec3{offset.x, y, offset.y};
            };
            for (int i = 0; i < 4; ++i) {
                beam(point(i, 0.07F), point(i, 1.04F), 0.042F, gunmetal);
                beam(point(i, 0.10F), point(i + 1, 0.52F), 0.026F, gunmetal * 1.15F);
                beam(point(i + 1, 0.52F), point(i, 1.04F), 0.026F, gunmetal * 1.15F);
            }
            box({0, 1.06F, 0}, {0.31F, 0.09F, 0.31F}, gunmetal);
            box({0, 1.15F, 0}, {0.13F, 0.11F, 0.13F}, amber);
            box({0.08F, 1.30F, 0.08F}, {0.025F, 0.43F, 0.025F}, gunmetal);
            break;
        }
        case ScenePropKind::Count:
            break;
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateTileMapMesh(const MapGrid& grid) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const auto tileCount = static_cast<std::size_t>(grid.CellsX()) *
                           static_cast<std::size_t>(grid.CellsZ());
    vertices.reserve((tileCount + 1) * 24);
    indices.reserve((tileCount + 1) * 36);

    // Fill every non-Void 1x1 tile seamlessly (full tileSize x tileSize) with zero physical gaps
    // so SceneDepthCopy, SSAO, ShadowPass, and WaterPass never see cracks between solid tiles,
    // while Void tiles emit zero geometry to support carved non-rectangular islands & broken bridges.
    const float fullHalf = grid.TileSize() * 0.5F;
    bool hasVoid = false;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const Tile& tile = grid.At(cell);
            if (tile.kind == TileKind::Void) {
                hasVoid = true;
                continue;
            }
            const TileBounds bounds = grid.BoundsOf(cell);
            const glm::vec3 center = grid.CellCenter(cell);
            const glm::vec3 seamlessMin{center.x - fullHalf, bounds.min.y, center.z - fullHalf};
            const glm::vec3 seamlessMax{center.x + fullHalf, bounds.max.y, center.z + fullHalf};
            AddBox(vertices, indices, seamlessMin, seamlessMax, TileColor(tile));
            if (tile.kind == TileKind::Fence) {
                AddFenceRails(vertices, indices, grid, cell, tile);
            }
        }
    }

    if (!hasVoid) {
        // Continuous solid foundation slab beneath rectangular maps to seal any sub-pixel seam.
        const glm::vec3 mapMin = grid.Min();
        const glm::vec3 mapMax = grid.Max();
        AddBox(vertices, indices,
               {mapMin.x, MapGrid::kBaseHeight - 0.14F, mapMin.z},
               {mapMax.x, MapGrid::kBaseHeight - 0.002F, mapMax.z},
               {0.08F, 0.11F, 0.16F});
    } else {
        // Per-tile foundation beneath non-Void tiles only so Void cutouts remain truly open.
        for (int z = 0; z < grid.CellsZ(); ++z) {
            for (int x = 0; x < grid.CellsX(); ++x) {
                const TileCoord cell{x, z};
                if (grid.At(cell).kind == TileKind::Void) continue;
                const glm::vec3 center = grid.CellCenter(cell);
                AddBox(vertices, indices,
                       {center.x - fullHalf, MapGrid::kBaseHeight - 0.14F, center.z - fullHalf},
                       {center.x + fullHalf, MapGrid::kBaseHeight - 0.002F, center.z + fullHalf},
                       {0.08F, 0.11F, 0.16F});
            }
        }
    }

    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateBoxMarkersMesh(const MapGrid& grid) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto& tile = grid.At(cell);
            if (tile.kind != TileKind::Void && tile.boxAllowed) {
                const auto center = grid.CellCenter(cell);
                const float size = grid.TileSize();
                for (const float side : {-1.0F, 1.0F}) {
                    const auto stripe = center + glm::vec3{0.0F, 0.004F, 0.36F * size * side};
                    const glm::vec3 dx{0.24F * size, 0.0F, 0.0F};
                    const glm::vec3 dz{0.0F, 0.0F, 0.035F * size};
                    AddQuad(vertices, indices, {stripe - dx - dz, stripe - dx + dz,
                                                stripe + dx + dz, stripe + dx - dz},
                            {0.85F, 0.77F, 0.46F});
                }
            }
        }
    }

    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateFloorMarkersMesh(const MapGrid& grid) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const float size = grid.TileSize();
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto& tile = grid.At(cell);
            const auto effect = tile.effect;
            if (tile.kind == TileKind::Void || effect == TileEffect::None) {
                continue;
            }
            const auto center = grid.CellCenter(cell) + glm::vec3{0.0F, 0.006F, 0.0F};
            const auto mark = [&](glm::vec3 at, float halfX, float halfZ, glm::vec3 color) {
                const glm::vec3 dx{halfX * size, 0.0F, 0.0F};
                const glm::vec3 dz{0.0F, 0.0F, halfZ * size};
                AddQuad(vertices, indices, {at - dx - dz, at - dx + dz, at + dx + dz, at + dx - dz}, color);
            };
            glm::vec3 color{0.57F, 0.91F, 1.0F};
            switch (effect) {
                case TileEffect::Heal:
                    color = {0.61F, 0.96F, 0.72F};
                    mark(center, 0.17F, 0.05F, color);
                    mark(center, 0.05F, 0.17F, color);
                    break;
                case TileEffect::Originium:
                    color = {0.92F, 0.59F, 0.86F};
                    mark(center, 0.12F, 0.12F, color);
                    break;
                case TileEffect::Haste: mark(center, 0.20F, 0.06F, color); break;
                case TileEffect::None: break;
            }
            for (const float side : {-1.0F, 1.0F}) {
                mark(center + glm::vec3{0.0F, 0.0F, side * 0.41F * size},
                     0.31F, 0.018F, color * 0.78F);
            }
        }
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateCubeMesh(float halfExtent) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    AddBox(vertices, indices, glm::vec3{-halfExtent}, glm::vec3{halfExtent}, glm::vec3{1.0F});
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateHollowCubeFrameMesh(float outerSize, float beamThickness) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const float h = outerSize * 0.5F;
    const float t = beamThickness * 0.5F;
    const glm::vec3 color{0.82F, 0.88F, 0.94F};
    // 12 load-bearing beams: 4 along X, 4 along Y, 4 along Z.
    for (int sy = -1; sy <= 1; sy += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            AddBox(vertices, indices, {-h, sy * h - t, sz * h - t},
                   {h, sy * h + t, sz * h + t}, color);
        }
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            AddBox(vertices, indices, {sx * h - t, -h, sz * h - t},
                   {sx * h + t, h, sz * h + t}, color);
        }
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            AddBox(vertices, indices, {sx * h - t, sy * h - t, -h},
                   {sx * h + t, sy * h + t, h}, color);
        }
    }
    // Restrained inner frame near the bottom: a smaller square + four short
    // corner posts, leaving the center open for passing units.
    const float inner = h * 0.54F;
    const float it = t * 0.52F;
    const float innerY = -h * 0.52F;
    for (int sz = -1; sz <= 1; sz += 2) {
        AddBox(vertices, indices, {-inner, innerY - it, sz * inner - it},
               {inner, innerY + it, sz * inner + it}, color);
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        AddBox(vertices, indices, {sx * inner - it, innerY - it, -inner},
               {sx * inner + it, innerY + it, inner}, color);
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            AddBox(vertices, indices, {sx * inner - it, innerY, sz * inner - it},
                   {sx * inner + it, innerY + h * 0.44F, sz * inner + it}, color);
        }
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateHollowCubeCoreMesh(float radius) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const glm::vec3 color{1.0F, 1.0F, 1.0F};
    const glm::vec3 top{0.0F, radius * 1.35F, 0.0F};
    const glm::vec3 bottom{0.0F, -radius * 1.35F, 0.0F};
    const std::array<glm::vec3, 4> ring{{
        {radius, 0.0F, 0.0F}, {0.0F, 0.0F, radius},
        {-radius, 0.0F, 0.0F}, {0.0F, 0.0F, -radius}}};
    for (int i = 0; i < 4; ++i) {
        const glm::vec3& a = ring[static_cast<std::size_t>(i)];
        const glm::vec3& b = ring[static_cast<std::size_t>((i + 1) % 4)];
        AddTriangle(vertices, indices, top, a, b, color);
        AddTriangle(vertices, indices, bottom, b, a, color);
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateCalibrationSphere() {
    constexpr std::uint32_t stacks = 24;
    constexpr std::uint32_t slices = 40;
    constexpr float pi = 3.14159265359F;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    for (std::uint32_t y = 0; y <= stacks; ++y) {
        const float v = static_cast<float>(y) / stacks;
        const float angle = pi * v;
        for (std::uint32_t x = 0; x <= slices; ++x) {
            const float u = static_cast<float>(x) / slices;
            const float longitude = 2.0F * pi * u;
            const float c = std::cos(longitude);
            const float s = std::sin(longitude);
            const glm::vec3 n{std::sin(angle) * c, std::cos(angle), std::sin(angle) * s};
            vertices.push_back({{n.x, n.y, n.z}, {1.0F, 1.0F, 1.0F}, {n.x, n.y, n.z},
                                {u, v}, {-s, 0.0F, c, 1.0F}});
            if (x < slices && y < stacks) {
                const auto a = y * (slices + 1) + x;
                const auto b = a + slices + 1;
                indices.insert(indices.end(), {a, a + 1, b, b, a + 1, b + 1});
            }
        }
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateCellHighlightMesh(float tileSize) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const float h = tileSize * 0.5F;
    AddQuad(vertices, indices,
            {glm::vec3{-h, 0.0F, -h}, glm::vec3{-h, 0.0F, h},
             glm::vec3{h, 0.0F, h}, glm::vec3{h, 0.0F, -h}},
            glm::vec3{1.0F});
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateWaterMesh(const MapGrid& grid) {
    constexpr int subdivisions = 8;
    const int columns = grid.CellsX() * subdivisions;
    const int rows = grid.CellsZ() * subdivisions;
    const float spacing = grid.TileSize() / subdivisions;
    const glm::vec3 origin = grid.Min();
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    for (int z = 0; z <= rows; ++z) {
        for (int x = 0; x <= columns; ++x) {
            vertices.push_back({{origin.x + x * spacing, 0.0F, origin.z + z * spacing},
                                {1.0F, 1.0F, 1.0F}, {0.0F, 1.0F, 0.0F}});
        }
    }
    const auto stride = static_cast<std::uint32_t>(columns + 1);
    for (int z = 0; z < rows; ++z) {
        for (int x = 0; x < columns; ++x) {
            const auto kind = grid.At({x / subdivisions, z / subdivisions}).kind;
            if (kind == TileKind::Void || kind == TileKind::Pit) continue;
            const auto a = z * stride + static_cast<std::uint32_t>(x);
            indices.insert(indices.end(), {a, a + stride, a + 1,
                                           a + 1, a + stride, a + stride + 1});
        }
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateIceShellMesh() {
    const std::array<glm::vec2, 8> outline{{
        {-0.32F, -0.48F}, {0.32F, -0.48F}, {0.48F, -0.32F}, {0.48F, 0.32F},
        {0.32F, 0.48F}, {-0.32F, 0.48F}, {-0.48F, 0.32F}, {-0.48F, -0.32F},
    }};
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const auto point = [](glm::vec2 xz, float y, float scale) {
        return glm::vec3{xz.x * scale, y, xz.y * scale};
    };
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const auto a = outline[i];
        const auto b = outline[(i + 1) % outline.size()];
        const auto shoulderA = point(a, 0.62F, 1.0F);
        const auto shoulderB = point(b, 0.62F, 1.0F);
        const auto capA = point(a, 0.96F, 0.50F);
        const auto capB = point(b, 0.96F, 0.50F);
        const float facet = i % 2 == 0 ? 0.72F : 0.96F;
        AddQuad(vertices, indices, {point(a, 0.02F, 0.90F), shoulderA, shoulderB,
                                    point(b, 0.02F, 0.90F)}, {facet, 0.93F, 1.0F});
        AddQuad(vertices, indices, {shoulderA, capA, capB, shoulderB}, {0.92F, facet, 1.0F});
        AddTriangle(vertices, indices, {0.0F, 1.03F, 0.0F}, capB, capA, {1.0F, 1.0F, 1.0F});
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateFlatPolygonMesh(int sides, bool filled) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const float inside = filled ? 0.85F : 0.90F;
    for (int i = 0; i < sides; ++i) {
        const auto point = [sides](int corner) {
            const float angle = 6.28318530718F * static_cast<float>(corner) / static_cast<float>(sides);
            return glm::vec3{std::cos(angle), 0.0F, std::sin(angle)};
        };
        const glm::vec3 a = point(i);
        const glm::vec3 b = point(i + 1);
        AddQuad(vertices, indices, {a, a * inside, b * inside, b}, glm::vec3{1.0F});
        if (filled) AddTriangle(vertices, indices, glm::vec3{0.0F}, b * inside, a * inside, glm::vec3{0.36F});
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateFlatRingMesh(int sides, float arcRadians) {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const auto point = [sides, arcRadians](int i) {
        const float angle = arcRadians * (static_cast<float>(i) / static_cast<float>(sides) - 0.5F);
        return glm::vec3{std::cos(angle), 0.0F, std::sin(angle)};
    };
    for (int i = 0; i < sides; ++i) {
        const auto a = point(i);
        const auto b = point(i + 1);
        AddQuad(vertices, indices, {a, a * 0.88F, b * 0.88F, b}, glm::vec3{1.0F});
    }
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateWindArrowMesh() {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    AddBox(vertices, indices, {-0.06F, 0.0F, -0.46F}, {0.06F, 0.045F, 0.12F},
           glm::vec3{0.80F});
    const glm::vec3 left{-0.18F, 0.045F, 0.12F};
    const glm::vec3 right{0.18F, 0.045F, 0.12F};
    const glm::vec3 tip{0.0F, 0.045F, 0.50F};
    const glm::vec3 down{0.0F, 0.045F, 0.0F};
    AddTriangle(vertices, indices, left, tip, right, glm::vec3{1.0F});
    AddQuad(vertices, indices, {left, left - down, tip - down, tip}, glm::vec3{0.75F});
    AddQuad(vertices, indices, {tip, tip - down, right - down, right}, glm::vec3{0.75F});
    AddQuad(vertices, indices, {right, right - down, left - down, left}, glm::vec3{0.75F});
    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}
