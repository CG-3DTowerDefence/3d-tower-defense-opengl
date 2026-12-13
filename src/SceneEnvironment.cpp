#include "SceneRenderer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

void SceneRenderer::UpdateGroundEffects(const Game& game) {
    const auto& grid = game.Grid();
    const std::size_t expected = static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ();
    if (!m_groundEffects || m_groundEffectsSize != glm::ivec2{grid.CellsX(), grid.CellsZ()}) {
        m_groundEffects = std::make_unique<Texture2D>(grid.CellsX(), grid.CellsZ(), GL_RGBA16F, GL_NEAREST);
        m_groundEffectsSize = {grid.CellsX(), grid.CellsZ()};
    }
    if (m_groundData.size() != expected) {
        m_groundData.assign(expected, glm::vec4{0.0F});
    }
    std::size_t index = 0;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto& tile = game.ResonanceAt(cell);
            const float opacity = tile.nextSpread ? 1.0F : tile.washRemaining / Game::kResonanceWashSeconds;
            const float suppressed = game.IsResonanceSuppressed(cell) ? 1.0F : 0.0F;
            const float originium = grid.At(cell).effect == TileEffect::Originium ? 1.0F : 0.0F;
            m_groundData[index++] = {opacity, suppressed, game.ResonanceSpreadProgress(cell), originium};
        }
    }
    glTextureSubImage2D(m_groundEffects->Id(), 0, 0, 0, grid.CellsX(), grid.CellsZ(), GL_RGBA, GL_FLOAT,
                        m_groundData.data());
    glBindTextureUnit(1, m_groundEffects->Id());
}

void SceneRenderer::DrawResonance(const Game& game) const {
    const auto& grid = game.Grid();
    const float time = game.GetEnvironment().AnimationTime();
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
}

void SceneRenderer::DrawRoutes(const Game& game, float alpha) const {
    const MapGrid& grid = game.Grid();
    const auto& routes = game.Routes();
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto next = routes.Next(cell);
            if (!next) {
                continue;
            }
            const auto anchor = grid.CellCenter(cell) + glm::vec3{0.0F, 0.12F, 0.0F};
            float yaw = std::atan2(static_cast<float>(next->x - x), static_cast<float>(next->z - z));
            glm::vec4 arrowColor{0.47F, 1.0F, 0.62F, 0.91F};
            if (const auto* portal = game.FindPortalEntry(cell)) {
                // Point directly into the portal arch rather than diagonally across the map.
                const TileCoord step = ForwardStep(portal->entryFacing);
                yaw = std::atan2(static_cast<float>(-step.x), static_cast<float>(-step.z));
                arrowColor = {portal->color, 0.96F};
            }
            arrowColor.a *= alpha;
            const auto model = glm::rotate(glm::translate(glm::mat4{1.0F}, anchor), yaw, {0.0F, 1.0F, 0.0F});
            DrawMesh(m_windArrow, glm::scale(model, glm::vec3{0.65F}), arrowColor);
        }
    }
}

void SceneRenderer::DrawWindField(const Environment& environment, const MapGrid& grid) const {
    constexpr glm::vec4 weak{0.35F, 0.82F, 1.0F, 0.92F};
    constexpr glm::vec4 strong{1.0F, 0.72F, 0.28F, 0.92F};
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
}

void SceneRenderer::DrawWater(const Environment& environment, const Camera& camera, const glm::mat4& view,
                              const glm::mat4& projection, const glm::mat4& viewProjection,
                              const RenderSettings& settings, GLuint sceneColorTexture,
                              GLuint sceneDepthTexture) const {
    const bool sweMode = settings.water.mode == WaterMode::ShallowWaterTess && m_fluidSim.Ready() && sceneDepthTexture != 0;
    const bool waterSsr = m_hizPyramid.IsValid() && sweMode && sceneColorTexture != 0 &&
                          (settings.ssr.waterEnabled || settings.ssr.Inspect());
    const Shader& shader = sweMode ? m_waterTessShader : m_waterShader;
    shader.Use();
    shader.SetMat4("uViewProjection", viewProjection);
    shader.SetVec3("uGrid", m_gridTransform);
    shader.SetVec3("uEye", camera.Position());
    shader.SetFloat("uTime", environment.AnimationTime());
    shader.SetFloat("uWaterHeight", environment.WaterHeight() * settings.water.visualHeightScale);
    shader.SetFloat("uWaveHeight", Environment::kMaxWaveHeight);
    shader.SetFloat("uWaveScale", settings.water.waveScale);
    shader.SetFloat("uWaveSpeed", settings.water.waveSpeed);
    shader.SetInt("uSweWater", sweMode);
    auto waterLtc = settings.ltc;
    waterLtc.enabled = waterLtc.enabled && waterLtc.water && sweMode;
    m_ltc.Configure(shader, waterLtc);
    shader.SetInt("uViewLtcOnly", settings.ltc.enabled && settings.ltc.viewOnly);
    if (sweMode) {
        shader.SetMat4("uView", view);
        shader.SetMat4("uViewProj", viewProjection);
        shader.SetMat4("uInvViewProj", glm::inverse(viewProjection));
        shader.SetVec3("uLightDirection", m_shadowMap.LightDirection());
        shader.SetVec3("uSunRadiance", m_pbr.SunRadiance(settings.pbr));
        shader.SetVec3("uEnvironmentRadiance", m_pbr.EnvironmentRadiance(settings.pbr));
        shader.SetFloat("uFoamWidth", settings.water.foamWidth);
        shader.SetFloat("uFoamBrightness", settings.water.foamBrightness);
        shader.SetFloat("uCascadeFoamBoost", settings.water.cascadeFoamBoost);
        shader.SetFloat("uDepthAbsorption", settings.water.depthAbsorption);
        shader.SetFloat("uReflectionStrength", settings.water.reflectionStrength);
        shader.SetVec3("uShallowColor", settings.water.shallowColor);
        shader.SetVec3("uDeepColor", settings.water.deepColor);
        shader.SetInt("uViewDepth", settings.water.viewDepth);
        shader.SetInt("uFluidDebugView", settings.water.fluidDebugView);
        shader.SetInt("uUseIbl", settings.pbr.specular);
        shader.SetInt("uWaterSsr", waterSsr);
        shader.SetInt("uSsrViewOnly", settings.ssr.viewOnly);
        shader.SetInt("uSsrViewConfidence", settings.ssr.viewConfidence);
        shader.SetInt("uHasSceneColor", sceneColorTexture != 0);
        shader.SetFloat("uRefractionStrength", settings.water.refractionStrength);
        shader.SetFloat("uCausticsIntensity", settings.water.causticsIntensity);
        if (sceneColorTexture != 0) {
            glBindTextureUnit(10, sceneColorTexture);
        }
        if (waterSsr) {
            shader.SetMat4("uSsrProjection", projection);
            glUniform2f(glGetUniformLocation(shader.Id(), "uSsrProjZ"),
                        projection[2][2], projection[3][2]);
            shader.SetInt("uSsrMaxSteps", settings.ssr.hierarchySteps);
            shader.SetFloat("uSsrMaxDistance", settings.ssr.maxDistance);
            shader.SetFloat("uSsrThickness", settings.ssr.thickness);
            shader.SetInt("uSsrSmoothConfidence", settings.ssr.smoothConfidence);
            shader.SetFloat("uSsrConfidenceSoftness", settings.ssr.confidenceSoftness);
            shader.SetFloat("uSsrIntensity", settings.ssr.intensity);
            shader.SetFloat("uSsrMaxRoughness", settings.ssr.maxRoughness);
            shader.SetInt("uSsrHiZMaxMip", m_hizPyramid.MipCount() - 1);
            glBindTextureUnit(11, m_hizPyramid.Texture());
        }
        m_pbr.Ibl().BindLighting(m_pbr.UsesDynamicIbl());
        glBindTextureUnit(15, sceneDepthTexture);
    }
    if (sweMode) {
        const glm::vec2 gMin = m_fluidSim.GridMin();
        const glm::vec2 gSize = m_fluidSim.GridSize();
        glUniform2f(glGetUniformLocation(shader.Id(), "uGridMin"), gMin.x, gMin.y);
        glUniform2f(glGetUniformLocation(shader.Id(), "uGridSize"), gSize.x, gSize.y);
        shader.SetFloat("uMaxTessLevel", settings.water.maxTessLevel);
        shader.SetInt("uDynamicTess", settings.water.dynamicTess);
        shader.SetFloat("uWindForce", settings.water.windWaveForce);
        shader.SetInt("uStorm", environment.State() == EnvironmentState::OriginiumStorm);
        glBindTextureUnit(7, m_fluidSim.TerrainTexture());
        glBindTextureUnit(8, m_fluidSim.StateTexture());
        if (settings.wireframe) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        }
        m_fluidSim.DrawPatches();
        if (settings.wireframe) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }
        glBindTextureUnit(7, 0);
        glBindTextureUnit(8, 0);
    } else {
        // The previous lighting pass may have reused unit 0. Legacy clipping needs the tile bed.
        GLint previousTerrain = 0;
        glGetIntegeri_v(GL_TEXTURE_BINDING_2D, 0, &previousTerrain);
        glBindTextureUnit(0, m_terrainTexture);
        m_water.Draw();
        glBindTextureUnit(0, static_cast<GLuint>(previousTerrain));
    }
    if (sweMode) {
        if (sceneColorTexture != 0) {
            glBindTextureUnit(10, 0);
        }
        glBindTextureUnit(11, 0);
        glBindTextureUnit(15, 0);
    }
}
