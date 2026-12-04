#include "Primitives.h"

#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace {

Vertex MakeVertex(const glm::vec3& position, const glm::vec3& color) {
    return {{position.x, position.y, position.z},
            {color.x, color.y, color.z}};
}

void AddLine(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
             const glm::vec3& start, const glm::vec3& end,
             const glm::vec3& color) {
    const auto base = static_cast<std::uint32_t>(vertices.size());
    vertices.push_back(MakeVertex(start, color));
    vertices.push_back(MakeVertex(end, color));
    indices.push_back(base);
    indices.push_back(base + 1);
}

void AddQuad(std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
             const std::array<glm::vec3, 4>& corners, const glm::vec3& color) {
    const auto base = static_cast<std::uint32_t>(vertices.size());
    for (const glm::vec3& corner : corners) {
        vertices.push_back(MakeVertex(corner, color));
    }
    indices.insert(indices.end(),
                   {base, base + 1, base + 2, base, base + 2, base + 3});
}

} // namespace

Mesh CreateGridMesh(int cellsX, int cellsZ, float tileSize) {
    const float halfX = static_cast<float>(cellsX) * tileSize * 0.5F;
    const float halfZ = static_cast<float>(cellsZ) * tileSize * 0.5F;

    const glm::vec3 axisColor{0.55F, 0.62F, 0.72F};
    const glm::vec3 majorColor{0.30F, 0.39F, 0.48F};
    const glm::vec3 minorColor{0.20F, 0.27F, 0.34F};

    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    const auto lineCount =
        static_cast<std::size_t>(cellsX + 1) + static_cast<std::size_t>(cellsZ + 1);
    vertices.reserve(lineCount * 2);
    indices.reserve(lineCount * 2);

    // 沿 Z 方向的线，x 从 -halfX 到 +halfX。
    for (int i = 0; i <= cellsX; ++i) {
        const float x = -halfX + static_cast<float>(i) * tileSize;

        glm::vec3 color = minorColor;
        if (i * 2 == cellsX) {
            color = axisColor;
        } else if (i % 4 == 0) {
            color = majorColor;
        }

        AddLine(vertices, indices, glm::vec3(x, 0.0F, -halfZ),
                glm::vec3(x, 0.0F, halfZ), color);
    }

    // 沿 X 方向的线，z 从 -halfZ 到 +halfZ。
    for (int j = 0; j <= cellsZ; ++j) {
        const float z = -halfZ + static_cast<float>(j) * tileSize;

        glm::vec3 color = minorColor;
        if (j * 2 == cellsZ) {
            color = axisColor;
        } else if (j % 4 == 0) {
            color = majorColor;
        }

        AddLine(vertices, indices, glm::vec3(-halfX, 0.0F, z),
                glm::vec3(halfX, 0.0F, z), color);
    }

    return Mesh(std::move(vertices), std::move(indices), GL_LINES);
}

Mesh CreateUnitCubeMesh() {
    constexpr float h = 0.5F;

    const glm::vec3 topColor{1.00F, 1.00F, 1.00F};
    const glm::vec3 bottomColor{0.35F, 0.35F, 0.35F};
    const glm::vec3 sideXPlus{0.80F, 0.80F, 0.80F};
    const glm::vec3 sideXMinus{0.65F, 0.65F, 0.65F};
    const glm::vec3 sideZPlus{0.90F, 0.90F, 0.90F};
    const glm::vec3 sideZMinus{0.70F, 0.70F, 0.70F};

    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    vertices.reserve(24);
    indices.reserve(36);

    AddQuad(vertices, indices,
            {glm::vec3(h, -h, -h), glm::vec3(h, -h, h),
             glm::vec3(h, h, h), glm::vec3(h, h, -h)},
            sideXPlus); // +X

    AddQuad(vertices, indices,
            {glm::vec3(-h, -h, h), glm::vec3(-h, -h, -h),
             glm::vec3(-h, h, -h), glm::vec3(-h, h, h)},
            sideXMinus); // -X

    AddQuad(vertices, indices,
            {glm::vec3(-h, h, -h), glm::vec3(-h, h, h),
             glm::vec3(h, h, h), glm::vec3(h, h, -h)},
            topColor); // +Y

    AddQuad(vertices, indices,
            {glm::vec3(-h, -h, h), glm::vec3(-h, -h, -h),
             glm::vec3(h, -h, -h), glm::vec3(h, -h, h)},
            bottomColor); // -Y

    AddQuad(vertices, indices,
            {glm::vec3(-h, -h, h), glm::vec3(h, -h, h),
             glm::vec3(h, h, h), glm::vec3(-h, h, h)},
            sideZPlus); // +Z

    AddQuad(vertices, indices,
            {glm::vec3(h, -h, -h), glm::vec3(-h, -h, -h),
             glm::vec3(-h, h, -h), glm::vec3(h, h, -h)},
            sideZMinus); // -Z

    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}

Mesh CreateCellHighlightMesh(float tileSize) {
    const float h = tileSize * 0.5F;
    const glm::vec3 color{1.0F, 1.0F, 1.0F};

    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    vertices.reserve(4);
    indices.reserve(6);

    vertices.push_back(MakeVertex(glm::vec3(-h, 0.0F, -h), color));
    vertices.push_back(MakeVertex(glm::vec3(h, 0.0F, -h), color));
    vertices.push_back(MakeVertex(glm::vec3(h, 0.0F, h), color));
    vertices.push_back(MakeVertex(glm::vec3(-h, 0.0F, h), color));

    indices.insert(indices.end(), {0, 1, 2, 0, 2, 3});

    return Mesh(std::move(vertices), std::move(indices), GL_TRIANGLES);
}
