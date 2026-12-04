#include "TowerRenderer.h"

#include "Primitives.h"

#include <glm/gtc/matrix_transform.hpp>

namespace {

const glm::vec3 kValidGhostColor{0.25F, 1.0F, 0.40F};
const glm::vec3 kInvalidGhostColor{1.0F, 0.30F, 0.25F};

glm::mat4 TowerModel(const glm::vec3& cellCenter, const glm::vec3& size) {
    glm::mat4 model = glm::translate(
        glm::mat4(1.0F),
        cellCenter + glm::vec3(0.0F, size.y * 0.5F, 0.0F));
    return glm::scale(model, size);
}

} // namespace

TowerRenderer::TowerRenderer() : m_unitCube(CreateUnitCubeMesh()) {}

void TowerRenderer::Draw(const TowerSystem& towers, const MapGrid& grid,
                         Shader& shader) const {
    shader.SetFloat("uAlpha", 1.0F);

    for (const auto& slot : towers.Towers()) {
        if (!slot.has_value()) {
            continue;
        }

        const TowerDefinition& definition = towers.Definition(slot->type);
        const glm::vec3 center = grid.CellCenter(slot->cell);
        const glm::mat4 model = TowerModel(center, definition.size);

        shader.SetVec3("uTint", definition.color);
        shader.SetMat4("uModel", model);
        m_unitCube.Draw();
    }
}

void TowerRenderer::DrawGhost(const TowerDefinition& definition,
                              const glm::vec3& cellCenter, bool valid,
                              Shader& shader) const {
    shader.SetFloat("uAlpha", 0.45F);
    shader.SetVec3("uTint", valid ? kValidGhostColor : kInvalidGhostColor);
    shader.SetMat4("uModel", TowerModel(cellCenter, definition.size));
    m_unitCube.Draw();
}
