#include "SceneRenderer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

void SceneRenderer::DrawResonance(const Game& game) const {
    const auto& grid = game.Grid();
    const float time = game.GetEnvironment().AnimationTime();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto& tile = game.ResonanceAt(cell);
            const bool active = tile.nextSpread.has_value();
            const float opacity = active ? 1.0F : tile.washRemaining / Game::kResonanceWashSeconds;
            if (opacity <= 0.0F) {
                continue;
            }
            const float suppressed = game.IsResonanceSuppressed(cell) ? 1.0F : 0.0F;
            m_shader.SetVec4("uResonance", {opacity, suppressed, time, game.ResonanceSpreadProgress(cell)});
            const auto base = grid.CellCenter(cell) + glm::vec3{0.0F, 0.002F, 0.0F};
            DrawTileOverlay(base, grid.TileHalfWidth() * 2.0F, glm::vec4{1.0F});
        }
    }
    m_shader.SetVec4("uResonance", glm::vec4{0.0F});
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void SceneRenderer::DrawRoutes(const Game& game) const {
    const MapGrid& grid = game.Grid();
    const auto& routes = game.Routes();
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto next = routes.Next(cell);
            if (!next) {
                continue;
            }
            const auto anchor = grid.CellCenter(cell) + glm::vec3{0.0F, 0.12F, 0.0F};
            const float yaw = std::atan2(static_cast<float>(next->x - x), static_cast<float>(next->z - z));
            const auto model = glm::rotate(glm::translate(glm::mat4{1.0F}, anchor), yaw, {0.0F, 1.0F, 0.0F});
            DrawMesh(m_windArrow, glm::scale(model, glm::vec3{0.65F}), {0.47F, 1.0F, 0.62F, 0.91F});
        }
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void SceneRenderer::DrawWindField(const Environment& environment, const MapGrid& grid) const {
    constexpr glm::vec4 weak{0.35F, 0.82F, 1.0F, 0.92F};
    constexpr glm::vec4 strong{1.0F, 0.72F, 0.28F, 0.92F};
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (int z = 0; z < grid.CellsZ(); z += 2) {
        for (int x = 0; x < grid.CellsX(); x += 2) {
            glm::vec3 origin = grid.CellCenter({x, z});
            origin.y += 0.10F;
            const glm::vec2 wind = environment.WindAt({origin.x, origin.z});
            const float speed = glm::length(wind);
            const float intensity = glm::clamp((speed - 5.0F) / 7.0F, 0.0F, 1.0F);
            auto model = glm::translate(glm::mat4{1.0F}, origin);
            model = glm::rotate(model, std::atan2(wind.x, wind.y), {0.0F, 1.0F, 0.0F});
            model = glm::scale(model, {1.0F, 1.0F, glm::mix(0.70F, 1.30F, intensity)});
            DrawMesh(m_windArrow, model, glm::mix(weak, strong, intensity));
        }
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void SceneRenderer::DrawWater(const Environment& environment, const Camera& camera,
                              const glm::mat4& viewProjection) const {
    m_waterShader.Use();
    m_waterShader.SetMat4("uViewProjection", viewProjection);
    m_waterShader.SetVec3("uGrid", m_gridTransform);
    m_waterShader.SetVec3("uEye", camera.Position());
    m_waterShader.SetFloat("uTime", environment.AnimationTime());
    m_waterShader.SetFloat("uWaterHeight", environment.WaterHeight());
    m_waterShader.SetFloat("uWaveHeight", Environment::kMaxWaveHeight);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    m_water.Draw();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}
