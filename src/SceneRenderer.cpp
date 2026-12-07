#include "SceneRenderer.h"

#include "Primitives.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {

constexpr glm::vec3 kEnemySize{Game::kEnemyHalfWidth * 2.0F, 0.60F, Game::kEnemyHalfWidth * 2.0F};
constexpr float kMonsterScale = 0.90F;
constexpr float kFurMonsterScale = 0.80F;
constexpr glm::vec3 kRockSize{0.62F, 0.44F, 0.54F};
constexpr float kPadThickness = 0.13F;
constexpr float kPillarWidth = Game::kPillarRadius * 2.0F;

float HitFlash(float remaining) {
    const float t = glm::clamp(remaining / Game::kHitFlashSeconds, 0.0F, 1.0F);
    return t * t * 0.92F;
}

float LightenLift(const Game& game, const Game::Enemy& enemy) {
    if (game.EffectiveWeight(enemy) >= enemy.baseWeight) {
        return 0.0F;
    }
    return 0.08F + 0.036F * std::sin(game.GetEnvironment().AnimationTime() * 6.0F + enemy.id);
}

glm::mat4 TowerTransform(glm::vec3 base, Facing facing) {
    const auto step = ForwardStep(facing);
    const float yaw = std::atan2(static_cast<float>(step.x), static_cast<float>(step.z));
    return glm::rotate(glm::translate(glm::mat4{1.0F}, base), yaw, {0.0F, 1.0F, 0.0F});
}

glm::mat4 PlacedTowerFrame(const Game& game, const TowerPlacement& tower, const BeatFrame& beat) {
    const float offset = static_cast<float>((tower.cell.x * 3 + tower.cell.z * 5) % 7) * 0.014F;
    return TowerTransform(game.TowerBase(tower.cell), tower.facing) * BeatDeformation(beat, offset);
}

float SkinnedEnemyYaw(const Game& game, const Game::Enemy& enemy, glm::vec3 base) {
    glm::vec3 direction{0.0F, 0.0F, 1.0F};
    if (enemy.blockedBy) {
        direction = game.Grid().CellCenter(*enemy.blockedBy) - base;
    } else if (enemy.forced) {
        direction = enemy.forced->end - enemy.forced->start;
    } else if (enemy.movementTarget) {
        direction = game.Grid().CellCenter(*enemy.movementTarget) - base;
    }
    const glm::vec2 flat{direction.x, direction.z};
    return glm::dot(flat, flat) > 1.0e-6F ? std::atan2(direction.x, direction.z) : 0.0F;
}

glm::mat4 EnemyFrame(const Game& game, const Game::Enemy& enemy, const BeatFrame& beat, bool skinned) {
    const auto base = game.EnemyDisplayPosition(enemy);
    auto frame = glm::translate(glm::mat4{1.0F}, base);
    if (skinned) {
        frame = glm::rotate(frame, SkinnedEnemyYaw(game, enemy, base), {0.0F, 1.0F, 0.0F});
    }
    const float offset = 0.5F + static_cast<float>(enemy.id % 7) * 0.019F;
    return frame * BeatDeformation(beat, offset);
}

glm::mat4 RockTransform(glm::vec3 base) {
    return glm::rotate(glm::translate(glm::mat4{1.0F}, base + glm::vec3{0.0F, kRockSize.y * 0.5F, 0.0F}),
                       0.32F, {0.0F, 1.0F, 0.0F});
}

glm::mat4 PillarTransform(glm::vec3 base, const Game::Pillar& pillar) {
    auto model = glm::translate(glm::mat4{1.0F}, base);
    if (pillar.fallStep) {
        const auto step = *pillar.fallStep;
        const float t = glm::clamp(pillar.fallElapsed / Game::kPillarFallSeconds, 0.0F, 1.0F);
        model = glm::rotate(model, t * t * 1.570796F,
                            {static_cast<float>(step.z), 0.0F, static_cast<float>(-step.x)});
    }
    return model;
}

glm::vec3 PresetColor(TowerPreset preset) {
    switch (preset) {
        case TowerPreset::Fan: return {1.00F, 0.64F, 0.28F};
        case TowerPreset::Push: return {0.95F, 0.40F, 0.33F};
        case TowerPreset::Pull: return {0.67F, 0.48F, 0.94F};
        case TowerPreset::Slow: return {0.27F, 0.91F, 0.78F};
        case TowerPreset::Line: return {0.24F, 0.67F, 0.98F};
    }
    return glm::vec3{1.0F};
}

} // namespace

SceneRenderer::SceneRenderer(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath,
                             const MapGrid& grid)
    : m_pipeline(shaderDir),
      m_pbr(shaderDir, hdrPath),
      m_shadowMap(shaderDir, grid),
      m_shader(shaderDir / "mesh.vert", shaderDir / "mesh.frag"),
      m_skinnedShader(shaderDir / "skinned.vert", shaderDir / "mesh.frag"),
      m_waterShader(shaderDir / "water.vert", shaderDir / "water.frag"),
      m_map(CreateTileMapMesh(grid)),
      m_boxMarkers(CreateBoxMarkersMesh(grid)),
      m_floorMarkers(CreateFloorMarkersMesh(grid)),
      m_cube(CreateCubeMesh(0.5F)),
      m_quad(CreateCellHighlightMesh(1.0F)),
      m_water(CreateWaterMesh(grid)),
      m_iceShell(CreateIceShellMesh()),
      m_windArrow(CreateWindArrowMesh()),
      m_particles(shaderDir),
      m_selection(shaderDir),
      m_hud(shaderDir),
      m_groundEffects(grid.CellsX(), grid.CellsZ(), GL_RGBA16F, GL_NEAREST),
      m_gridTransform(grid.Min().x, grid.Min().z, 1.0F / grid.TileSize()),
      m_groundData(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ()) {
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            m_terrainData.emplace_back(grid.At({x, z}).height, 0.0F);
        }
    }
    glCreateTextures(GL_TEXTURE_2D, 1, &m_terrainTexture);
    glTextureStorage2D(m_terrainTexture, 1, GL_RG32F, grid.CellsX(), grid.CellsZ());
    glTextureParameteri(m_terrainTexture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_terrainTexture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureSubImage2D(m_terrainTexture, 0, 0, 0, grid.CellsX(), grid.CellsZ(),
                        GL_RG, GL_FLOAT, m_terrainData.data());

    auto model = std::make_unique<SkinnedModel>();
    std::string error;
    const auto modelPath = shaderDir.parent_path() / "models" / "monster.glb";
    if (model->Load(modelPath, error)) {
        m_idleClip = model->FindClip("Idle");
        m_walkClip = model->FindClip("Walk");
        m_attackClip = model->FindClip("Attack");
        m_monsterModel = std::move(model);
        m_monsterMesh = std::make_unique<SkinnedMesh>(*m_monsterModel, modelPath.parent_path());
    } else {
        std::cerr << "Monster model disabled: " << error << '\n';
    }

    auto fur = std::make_unique<SkinnedModel>();
    error.clear();
    const auto furPath = shaderDir.parent_path() / "models" / "furmonster.glb";
    if (fur->Load(furPath, error)) {
        m_furIdleClip = fur->FindClip("Idle");
        m_furWalkClip = fur->FindClip("Walk");
        m_furAttackClip = fur->FindClip("Attack");
        m_furModel = std::move(fur);
        m_furMesh = std::make_unique<SkinnedMesh>(*m_furModel, furPath.parent_path());
    } else {
        std::cerr << "Fur monster model disabled: " << error << '\n';
    }
}

bool SceneRenderer::UsesFurModel(const Game::Enemy& enemy) const {
    if (m_furModel == nullptr || m_furMesh == nullptr) {
        return false;
    }
    // The second visual type is the medium-weight enemy; if the red model is
    // missing, the fur model stands in for everyone.
    return enemy.baseWeight == 2 || m_monsterMesh == nullptr;
}

SceneRenderer::~SceneRenderer() {
    glDeleteTextures(1, &m_terrainTexture);
}

void SceneRenderer::DrawMesh(const Mesh& mesh, const glm::mat4& model,
                             const glm::vec4& tint, const Shader* depth) const {
    const auto& shader = depth ? *depth : m_shader;
    shader.SetMat4("uModel", model);
    if (!depth) {
        shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
        shader.SetVec4("uTint", tint);
    }
    mesh.Draw();
}

void SceneRenderer::DrawBox(const glm::vec3& center, const glm::vec3& size,
                            const glm::vec4& color, const Shader* depth) const {
    const glm::mat4 model = glm::scale(glm::translate(glm::mat4{1.0F}, center), size);
    DrawMesh(m_cube, model, color, depth);
}

void SceneRenderer::DrawCrate(glm::vec3 base, float alpha, const Shader* depth) const {
    constexpr float width = Game::kBoxHalfWidth * 2.0F;
    DrawBox(base + glm::vec3{0.0F, Game::kBoxHeight * 0.5F, 0.0F},
            {width, Game::kBoxHeight, width}, {0.23F, 0.51F, 0.50F, alpha}, depth);
    if (alpha >= 1.0F) {
        for (const float x : {-0.22F, 0.22F}) {
            DrawBox(base + glm::vec3{x, 0.515F, 0.0F},
                    {0.095F, 0.052F, width + 0.008F}, {0.81F, 0.73F, 0.43F, alpha}, depth);
        }
    }
}

void SceneRenderer::DrawTower(const glm::mat4& model, TowerPreset preset, float alpha,
                              float brightness, const Shader* depth) const {
    const glm::vec3 tint = PresetColor(preset) * brightness;
    const std::array colors{tint * 0.64F, tint, glm::mix(tint, glm::vec3{brightness}, 0.56F), tint};
    for (std::size_t i = 0; i < kTowerParts.size(); ++i) {
        const auto& part = kTowerParts[i];
        DrawMesh(m_cube, glm::scale(glm::translate(model, part.center), part.size), {colors[i], alpha}, depth);
    }
}

void SceneRenderer::PrepareEnemyPose(EnemyPose& pose, const Game& game, const Game::Enemy& enemy,
                                     const BeatFrame& beat) const {
    const Environment& environment = game.GetEnvironment();
    const bool fur = UsesFurModel(enemy);
    const auto* skinnedModel = fur ? m_furModel.get() : m_monsterModel.get();
    pose.mesh = fur ? m_furMesh.get() : m_monsterMesh.get();
    pose.lift = LightenLift(game, enemy);
    if (!pose.mesh) {
        pose.model = glm::scale(glm::translate(EnemyFrame(game, enemy, beat, false),
                                   {0.0F, Game::kEnemyCenterHeight, 0.0F}), kEnemySize);
        return;
    }
    const int idleClip = fur ? m_furIdleClip : m_idleClip;
    const int walkClip = fur ? m_furWalkClip : m_walkClip;
    const int attackClip = fur ? m_furAttackClip : m_attackClip;
    const float scale = fur ? kFurMonsterScale : kMonsterScale;

    const bool blocked = enemy.blockedBy.has_value();
    const bool moving = enemy.forced.has_value() || enemy.movementTarget.has_value();

    int clip = idleClip;
    if (blocked && attackClip >= 0) {
        clip = attackClip;
    } else if (moving && walkClip >= 0) {
        clip = walkClip;
    }
    if (clip < 0) {
        clip = 0;
    }

    float time = static_cast<float>(environment.AnimationTime()) +
                 static_cast<float>(enemy.id) * 0.17F;
    if (blocked) {
        time = static_cast<float>(enemy.meleeProgress);
    }
    if (static_cast<std::size_t>(clip) < skinnedModel->Clips().size()) {
        const float duration =
            skinnedModel->Clips()[static_cast<std::size_t>(clip)].duration;
        if (duration > 0.0F) {
            time = blocked ? std::min(time, duration) : std::fmod(time, duration);
        }
    }
    skinnedModel->ComputeJointMatrices(clip, time, pose.joints);
    pose.model = glm::scale(EnemyFrame(game, enemy, beat, true), glm::vec3{scale});
}

void SceneRenderer::SetEnemyPose(const EnemyPose& pose, const Shader& shader) const {
    shader.SetMat4("uModel", pose.model);
    shader.SetFloat("uLightenLift", pose.lift);
    shader.SetMat4Array("uJoints", pose.joints.data(),
                        static_cast<int>(std::min<std::size_t>(pose.joints.size(), SkinnedModel::kMaxBones)));
}

void SceneRenderer::Draw(const Game& game, const Camera& camera, const Deployment& deployment,
                         std::optional<TileCoord> hoveredCell, const HudLayout& hud, glm::vec2 cursor,
                         int windowWidth, int windowHeight, glm::ivec2 framebufferSize, bool showFields,
                         const BeatFrame& beat, const RenderSettings& controls, bool previewDepth,
                         float deltaSeconds, GpuTimer& timer) {
    if (framebufferSize.x <= 0 || framebufferSize.y <= 0) {
        return;
    }
    auto settings = controls;
    settings.pbr.enabled = settings.path != RenderPath::Legacy;
    const bool deferred = settings.path == RenderPath::DeferredPbr;
    const bool tiled = deferred && settings.deferredMode == DeferredMode::Tiled;
    const bool heatmap = deferred && settings.tileHeatmap;
    if (deferred && settings.gbufferView != 0) {
        settings.pbr.debugView = settings.gbufferView;
    }
    const bool inspectSsao = deferred && settings.ssao.view != SsaoView::Final;
    const bool ao = deferred && (inspectSsao || (settings.ssao.enabled && settings.pbr.debugView == 0));
    const bool bloom = settings.pbr.enabled && settings.UsesHdr() && settings.bloom.enabled &&
                       settings.pbr.debugView == 0 && !inspectSsao;
    const bool inspectPostEffect = inspectSsao || (bloom && settings.bloom.only);
    const glm::mat4 view = camera.View();
    const glm::mat4 projection = camera.Projection();
    const glm::mat4 viewProjection = projection * view;
    const float depthRange = glm::length(camera.Position()) + 12.0F;

    if (m_enemyPoses.size() < game.Enemies().size()) {
        m_enemyPoses.resize(game.Enemies().size());
    }
    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        PrepareEnemyPose(m_enemyPoses[i], game, game.Enemies()[i], beat);
    }
    m_shadowMap.SetLight(settings.shadows, view, projection);
    m_pbr.Update(game.GetEnvironment().State(), deltaSeconds);
    if (settings.pbr.enabled) {
        UpdateGroundEffects(game);
        m_lights.Update(game, settings.lights);
    } else {
        LightSettings disabled;
        disabled.enabled = false;
        m_lights.Update(game, disabled);
    }

    timer.Begin(settings.UsesHdr(), settings.shadows.enabled ? m_shadowMap.PassCount() : 0,
                settings.path, settings.deferredMode, m_lights.Count());
    if (settings.shadows.enabled) {
        DrawShadow(game, beat);
    }
    timer.Mark(GpuTimer::ShadowEnd);
    m_pipeline.BeginScene(framebufferSize.x, framebufferSize.y, settings, bloom);
    DrawOpaque(game, camera, viewProjection, beat, settings);
    timer.Mark(GpuTimer::OpaqueEnd);
    if (tiled || heatmap) {
        m_pipeline.CullScene(view, projection, m_lights.Count());
    }
    timer.Mark(GpuTimer::TileCullEnd);
    if (ao) {
        m_pipeline.DrawSsao(view, projection, settings.ssao);
    }
    timer.Mark(GpuTimer::SsaoEnd);
    if (deferred) {
        const auto& lighting = m_pipeline.DeferredShader(tiled);
        lighting.Use();
        m_pbr.Configure(lighting, settings.pbr);
        m_lights.Configure(lighting);
        m_shadowMap.ConfigureLighting(lighting, settings.shadows);
        lighting.SetVec3("uEye", camera.Position());
        lighting.SetInt("uStormAtmosphere", game.GetEnvironment().State() == EnvironmentState::OriginiumStorm);
        if (settings.pbr.debugView != 0) {
            glClearColor(0.024F, 0.030F, 0.042F, 1.0F);
        }
        m_pipeline.ResolveScene(viewProjection, projection, depthRange, tiled, ao ? &settings.ssao : nullptr);
    }
    timer.Mark(GpuTimer::DeferredEnd);
    if (settings.pbr.enabled && settings.pbr.skybox && settings.pbr.debugView == 0 && !inspectSsao) {
        m_pbr.DrawSky(viewProjection, camera.Position());
    }
    timer.Mark(GpuTimer::SkyboxEnd);

    m_pipeline.BeginTransparency();
    m_shader.Use();
    m_shader.SetInt("uWriteGBuffer", 0);
    if ((!deferred || settings.gbufferView == 0) && !inspectSsao) {
        DrawTransparent(game, camera, viewProjection, beat, framebufferSize.y, settings.pbr);
    }
    timer.Mark(GpuTimer::TransparentEnd);
    if (bloom) {
        m_pipeline.DrawBloom(settings.bloom);
    }
    timer.Mark(GpuTimer::BloomEnd);

    auto present = settings;
    if (settings.pbr.enabled && (settings.pbr.debugView != 0 || inspectSsao)) {
        present.exposure = 1.0F;
        present.aces = false;
    }
    m_pipeline.Present(present, projection, depthRange, previewDepth, bloom);
    timer.Mark(GpuTimer::PresentEnd);

    m_pipeline.BeginOverlay();
    glBindTextureUnit(0, m_terrainTexture);
    if ((!deferred || settings.gbufferView == 0) && !inspectPostEffect) {
        DrawWorldOverlay(game, deployment, hoveredCell, view, viewProjection, showFields, beat);
    }
    m_pipeline.EncodeDisplay();
    if (heatmap && settings.heatmapOpacity > 0.0F && !inspectPostEffect) {
        m_pipeline.DrawTileHeatmap(settings.heatmapOpacity);
    }
    m_hud.Draw(game, deployment, hud, cursor, windowWidth, windowHeight, beat.Status());
    if (settings.pbr.calibration && previewDepth) {
        m_pbr.DrawCalibration(controls.pbr, m_shadowMap.LightDirection(), settings.aces, settings.exposure,
                              framebufferSize, deferred, m_pipeline);
    }
}

void SceneRenderer::DrawShadow(const Game& game, const BeatFrame& beat) {
    m_shadowMap.Begin();
    for (int layer = 0; layer < m_shadowMap.PassCount(); ++layer) {
        m_shadowMap.BeginLayer(layer);
        DrawShadowCasters(game, beat);
    }
    m_shadowMap.End();
}

void SceneRenderer::DrawShadowCasters(const Game& game, const BeatFrame& beat) {
    const auto& depth = m_shadowMap.StaticShader();
    DrawMesh(m_map, glm::mat4{1.0F}, glm::vec4{1.0F}, &depth);
    DrawStructures(game, beat, &depth);
    DrawFallingEnemies(game, &depth);
    DrawBeacon(game, &depth);

    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        const auto& pose = m_enemyPoses[i];
        if (!pose.mesh) {
            depth.SetFloat("uLightenLift", pose.lift);
            DrawMesh(m_cube, pose.model, glm::vec4{1.0F}, &depth);
        }
    }
    depth.SetFloat("uLightenLift", 0.0F);

    const auto& skinnedDepth = m_shadowMap.SkinnedShader();
    skinnedDepth.Use();
    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        const auto& pose = m_enemyPoses[i];
        if (pose.mesh) {
            SetEnemyPose(pose, skinnedDepth);
            pose.mesh->Draw();
        }
    }
}

void SceneRenderer::DrawOpaque(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                               const BeatFrame& beat, const RenderSettings& settings) {
    const Environment& environment = game.GetEnvironment();
    const bool dark = environment.State() == EnvironmentState::Darkness;
    const bool frost = environment.State() == EnvironmentState::Freeze;
    const bool storm = environment.State() == EnvironmentState::OriginiumStorm;
    if (dark) {
        glClearColor(0.019F, 0.027F, 0.052F, 1.0F);
        const auto& light = environment.LightMap();
        for (std::size_t i = 0; i < light.size(); ++i) {
            m_terrainData[i].y = light[i];
        }
        glTextureSubImage2D(m_terrainTexture, 0, 0, 0, game.Grid().CellsX(), game.Grid().CellsZ(),
                            GL_RG, GL_FLOAT, m_terrainData.data());
    } else if (frost) {
        glClearColor(0.13F, 0.19F, 0.26F, 1.0F);
    } else if (storm) {
        glClearColor(0.085F, 0.037F, 0.10F, 1.0F);
    } else {
        glClearColor(0.065F, 0.09F, 0.13F, 1.0F);
    }
    glBindTextureUnit(0, m_terrainTexture);
    const bool deferred = settings.path == RenderPath::DeferredPbr;
    if (!deferred) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    m_shader.Use();
    m_shader.SetInt("uWriteGBuffer", deferred);
    // The static shader also handles forward ice and overlays after geometry.
    m_shadowMap.ConfigureLighting(m_shader, settings.shadows);
    m_pbr.Configure(m_shader, settings.pbr);
    m_lights.Configure(m_shader);
    m_shader.SetMat4("uViewProjection", viewProjection);
    m_shader.SetVec3("uGrid", m_gridTransform);
    m_shader.SetInt("uDarkness", dark);
    m_shader.SetInt("uStormAtmosphere", storm);
    m_shader.SetInt("uFrostSurface", frost);
    m_shader.SetVec3("uEye", camera.Position());
    m_shader.SetInt("uLit", 1);
    if (settings.pbr.enabled) {
        m_pbr.Materials().Bind(m_shader, Surface::Earth);
        m_shader.SetFloat("uAnimationTime", environment.AnimationTime());
        m_shader.SetInt("uGround", 1);
    }
    DrawMesh(m_map, glm::mat4{1.0F}, glm::vec4{1.0F});
    m_shader.SetInt("uGround", 0);
    if (settings.pbr.enabled) {
        m_shader.SetInt("uFrostSurface", 0);
        m_pbr.Materials().Bind(m_shader, Surface::Stone);
    }
    DrawMesh(m_boxMarkers, glm::mat4{1.0F}, glm::vec4{1.0F});
    m_shader.SetInt("uFrostSurface", 0);
    m_shader.SetInt("uLit", dark && !settings.pbr.enabled ? 0 : 1);
    DrawMesh(m_floorMarkers, glm::mat4{1.0F}, glm::vec4{dark ? 0.82F : 1.0F, dark ? 0.82F : 1.0F,
                                                       dark ? 0.82F : 1.0F, 1.0F});
    m_shader.SetInt("uLit", 1);

    DrawStructures(game, beat, nullptr, settings.pbr.enabled);
    const bool useMonster = HasSkinnedEnemy();
    if (useMonster) {
        m_skinnedShader.Use();
        if (!deferred) {
            m_shadowMap.ConfigureLighting(m_skinnedShader, settings.shadows);
        }
        m_pbr.Configure(m_skinnedShader, settings.pbr);
        m_lights.Configure(m_skinnedShader);
        m_skinnedShader.SetInt("uWriteGBuffer", deferred);
        m_skinnedShader.SetMat4("uViewProjection", viewProjection);
        m_skinnedShader.SetVec3("uGrid", m_gridTransform);
        m_skinnedShader.SetInt("uDarkness", dark);
        m_skinnedShader.SetInt("uStormAtmosphere", storm);
        m_skinnedShader.SetInt("uFrostSurface", 0);
        m_skinnedShader.SetVec3("uEye", camera.Position());
        m_skinnedShader.SetInt("uLit", 1);
        m_skinnedShader.SetVec4("uResonance", glm::vec4{0.0F});
    }
    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        const auto& enemy = game.Enemies()[i];
        const auto& pose = m_enemyPoses[i];
        const auto& shader = pose.mesh ? m_skinnedShader : m_shader;
        shader.Use();
        const bool empowered = game.IsEmpowered(enemy);
        const bool originium = game.EnemyAttack(enemy) > 1;
        shader.SetFloat("uEmission", empowered ? 0.32F : 0.0F);
        shader.SetFloat("uHitFlash", HitFlash(enemy.hitFlashRemaining));
        shader.SetFloat("uLighten", pose.lift > 0.0F ? 1.0F : 0.0F);
        if (pose.mesh) {
            const auto tint = empowered ? glm::vec4{0.86F, 0.35F, 1.0F, 1.0F}
                            : originium ? glm::vec4{1.0F, 0.65F, 0.45F, 1.0F}
                                        : glm::vec4{1.0F};
            shader.SetVec4("uTint", tint);
            shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(pose.model)));
            SetEnemyPose(pose, shader);
            pose.mesh->DrawMaterials(shader, m_pbr.Materials(), settings.pbr.enabled);
        } else {
            if (settings.pbr.enabled) {
                m_pbr.Materials().Bind(shader, Surface::Stone);
            }
            shader.SetFloat("uLightenLift", pose.lift);
            const auto tint = empowered ? glm::vec4{0.86F, 0.35F, 1.0F, 1.0F}
                            : originium ? glm::vec4{0.99F, 0.57F, 0.38F, 1.0F}
                                        : glm::vec4{0.91F, 0.27F, 0.22F, 1.0F};
            DrawMesh(m_cube, pose.model, tint);
        }
    }
    m_shader.Use();
    m_shader.SetFloat("uHitFlash", 0.0F);
    m_shader.SetFloat("uLighten", 0.0F);
    m_shader.SetFloat("uLightenLift", 0.0F);
    m_shader.SetFloat("uEmission", 0.0F);
    if (settings.pbr.enabled) {
        m_pbr.Materials().Bind(m_shader, Surface::Stone);
    }
    DrawFallingEnemies(game);
    m_shader.SetInt("uGlowObject", settings.pbr.enabled);
    m_shader.SetInt("uLit", settings.pbr.enabled);
    DrawBeacon(game);
    for (const Game::Projectile& projectile : game.Projectiles()) {
        DrawBox(projectile.position, glm::vec3{0.16F}, {1.0F, 0.85F, 0.25F, 1.0F});
    }
    m_shader.SetInt("uGlowObject", 0);
    m_shader.SetInt("uPbr", 0);
    m_shader.SetInt("uLit", 0);
}

void SceneRenderer::DrawFallingEnemies(const Game& game, const Shader* depth) const {
    for (const auto& falling : game.FallingEnemies()) {
        const float t = glm::clamp(falling.elapsed / Game::kPitFallSeconds, 0.0F, 1.0F);
        const glm::vec3 point = glm::mix(falling.start, falling.bottom, glm::vec3{t, t * t, t});
        const float shrink = 1.0F - 0.55F * t;
        DrawBox(point + glm::vec3{0.0F, Game::kEnemyCenterHeight * shrink, 0.0F},
                glm::vec3{Game::kEnemyHalfWidth * 2.0F, 0.60F, Game::kEnemyHalfWidth * 2.0F} * shrink,
                {0.97F, 0.45F, 0.26F, 1.0F}, depth);
    }
}

void SceneRenderer::DrawBeacon(const Game& game, const Shader* depth) const {
    const auto& environment = game.GetEnvironment();
    if (environment.State() == EnvironmentState::Darkness) {
        const auto base = game.Grid().CellCenter(environment.Beacon()) +
                          glm::vec3{-0.33F, 0.0F, 0.0F};
        DrawBox(base + glm::vec3{0.0F, 0.26F, 0.0F},
                {0.08F, 0.52F, 0.08F}, {0.30F, 0.33F, 0.32F, 1.0F}, depth);
        DrawBox(base + glm::vec3{0.0F, 0.58F, 0.0F},
                {0.23F, 0.17F, 0.23F}, {1.0F, 0.91F, 0.54F, 1.0F}, depth);
    }
}

void SceneRenderer::DrawTransparent(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                                    const BeatFrame& beat, int framebufferHeight, const PbrSettings& pbr) {
    const auto& environment = game.GetEnvironment();
    if (!pbr.enabled) {
        DrawResonance(game);
    }
    for (const auto& tower : game.Towers()) {
        if (game.TowerFloor(tower) == TileEffect::Heal) {
            const float alpha = 0.20F + 0.07F * std::sin(environment.AnimationTime() * 3.0F);
            const auto top = game.TowerBase(tower.placement.cell) + glm::vec3{0.0F, 0.012F, 0.0F};
            DrawTileOverlay(top, game.Grid().TileHalfWidth() * 2.0F, {0.49F, 1.0F, 0.64F, alpha});
        }
    }
    if (environment.State() == EnvironmentState::Tide &&
        environment.WaterHeight() + Environment::kMaxWaveHeight > 0.0F) {
        DrawWater(environment, camera, viewProjection);
        m_shader.Use();
    }
    const bool pbrIce = pbr.enabled && pbr.debugView == 0;
    if (pbrIce) {
        m_pbr.Configure(m_shader, pbr);
        m_pbr.Materials().Bind(m_shader, Surface::Ice);
        m_shader.SetInt("uLit", 1);
    }
    DrawIceShells(game, beat);
    if (pbrIce) {
        m_shader.SetInt("uLit", 0);
        m_shader.SetInt("uPbr", 0);
    }
    m_particles.Draw(environment, game.Grid(), viewProjection, framebufferHeight);
}

void SceneRenderer::DrawWorldOverlay(const Game& game, const Deployment& deployment,
                                     std::optional<TileCoord> hoveredCell, const glm::mat4& view,
                                     const glm::mat4& viewProjection, bool showFields, const BeatFrame& beat) {
    const auto& environment = game.GetEnvironment();
    m_shader.Use();
    if (showFields) {
        if (environment.State() == EnvironmentState::OriginiumStorm) {
            DrawWindField(environment, game.Grid());
        }
        DrawRoutes(game);
    }
    for (const Game::Tower& tower : game.Towers()) {
        if (tower.IsStunned()) {
            const auto center = glm::vec3(PlacedTowerFrame(game, tower.placement, beat) *
                                         glm::vec4{0.0F, 1.43F, 0.0F, 1.0F});
            for (int i = 0; i < 3; ++i) {
                const float angle = environment.AnimationTime() * 4.5F + i * 2.094395F;
                const glm::vec3 orbit{std::cos(angle) * 0.26F, 0.04F * std::sin(angle * 2.0F),
                                      std::sin(angle) * 0.26F};
                DrawBox(center + orbit, glm::vec3{0.09F}, {1.0F, 0.75F, 0.34F, 1.0F});
            }
        }
        if (!tower.onPad && game.IsFlooded(tower.placement.cell)) {
            const auto marker = glm::vec3(PlacedTowerFrame(game, tower.placement, beat) *
                                         glm::vec4{0.0F, 0.84F, 0.0F, 1.0F});
            DrawBox(marker, {0.34F, 0.08F, 0.11F}, {0.99F, 0.75F, 0.27F, 1.0F});
        }
    }
    DrawHealthBars(game, view, beat);

    if (deployment.Stage() == DeploymentStage::BoxHover || deployment.Stage() == DeploymentStage::PadHover) {
        DrawObjectPreview(game, deployment, hoveredCell);
    } else if (deployment.Stage() == DeploymentStage::InspectingTower) {
        DrawInspection(game, *deployment.InspectedCell());
    } else if (deployment.Preset()) {
        DrawDeployment(game, deployment, hoveredCell);
    }
    DrawSelection(game, deployment, viewProjection, beat);
}

void SceneRenderer::DrawPad(glm::vec3 top, float alpha, const Shader* depth) const {
    constexpr float width = Game::kPadHalfWidth * 2.0F;
    DrawBox(top - glm::vec3{0.0F, kPadThickness * 0.5F, 0.0F}, {width, kPadThickness, width},
            {0.38F, 0.63F, 0.77F, alpha}, depth);
    if (alpha >= 1.0F) {
        for (const float x : {-0.24F, 0.0F, 0.24F}) {
            DrawBox(top + glm::vec3{x, -0.006F, 0.0F}, {0.09F, 0.024F, width * 0.93F},
                    {0.63F, 0.93F, 0.96F, 1.0F}, depth);
        }
    }
}

void SceneRenderer::DrawStructures(const Game& game, const BeatFrame& beat, const Shader* depth, bool pbr) const {
    if (pbr) {
        m_pbr.Materials().Bind(m_shader, Surface::Metal);
    }
    for (const auto& tower : game.Towers()) {
        const bool flooded = !tower.onPad && game.IsFlooded(tower.placement.cell);
        const float brightness = flooded ? 0.42F : ((tower.IsFrozen() || tower.IsStunned()) ? 0.68F : 1.0F);
        if (!depth) {
            m_shader.SetFloat("uHitFlash", HitFlash(tower.hitFlashRemaining));
        }
        DrawTower(PlacedTowerFrame(game, tower.placement, beat), tower.placement.preset, 1.0F, brightness, depth);
    }
    if (!depth) {
        m_shader.SetFloat("uHitFlash", 0.0F);
    }
    if (pbr && !game.Boxes().empty()) {
        m_pbr.Materials().Bind(m_shader, Surface::Box);
    }
    for (const auto cell : game.Boxes()) {
        DrawCrate(game.Grid().CellCenter(cell), 1.0F, depth);
    }
    if (pbr && !game.Pads().empty()) {
        m_pbr.Materials().Bind(m_shader, Surface::Metal);
    }
    for (const auto cell : game.Pads()) {
        DrawPad(game.TowerBase(cell), 1.0F, depth);
    }
    if (pbr) {
        m_pbr.Materials().Bind(m_shader, Surface::Stone);
    }
    for (const auto cell : game.Rocks()) {
        DrawMesh(m_cube, glm::scale(RockTransform(game.Grid().CellCenter(cell)), kRockSize),
                 {0.61F, 0.48F, 0.37F, 1.0F}, depth);
    }
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed) {
            continue;
        }
        const auto model = PillarTransform(game.Grid().CellCenter(pillar.cell), pillar);
        constexpr float width = kPillarWidth;
        if (!depth) {
            m_shader.SetFloat("uHitFlash", HitFlash(pillar.hitFlashRemaining));
        }
        const auto shaft = glm::translate(model, {0.0F, Game::kPillarHeight * 0.5F, 0.0F});
        DrawMesh(m_cube, glm::scale(shaft, {width * 0.76F, Game::kPillarHeight, width * 0.76F}),
                 pillar.health == 0 ? glm::vec4{0.84F, 0.54F, 0.29F, 1.0F}
                                    : glm::vec4{0.62F, 0.54F, 0.45F, 1.0F}, depth);
        for (const float y : {0.12F, 1.67F}) {
            DrawMesh(m_cube, glm::scale(glm::translate(model, {0.0F, y, 0.0F}), {width, 0.23F, width}),
                     {0.47F, 0.42F, 0.36F, 1.0F}, depth);
        }
    }
    if (!depth) {
        m_shader.SetFloat("uHitFlash", 0.0F);
    }
}

void SceneRenderer::DrawObjectPreview(const Game& game, const Deployment& deployment,
                                      std::optional<TileCoord> cell) const {
    if (!cell) {
        return;
    }
    const auto& grid = game.Grid();
    const auto base = grid.CellCenter(*cell);
    const bool pad = deployment.Stage() == DeploymentStage::PadHover;
    const bool allowed = (pad ? game.CheckPadPlacement(*cell) : game.CheckBoxPlacement(*cell)) ==
                         Game::Placement::Allowed;
    DrawTileOverlay(base + glm::vec3{0.0F, 0.022F, 0.0F}, grid.TileHalfWidth() * 2.0F,
                    allowed ? glm::vec4{0.35F, 1.0F, 0.75F, 0.64F}
                            : glm::vec4{1.0F, 0.22F, 0.23F, 0.72F});
    if (allowed) {
        glEnable(GL_CULL_FACE);
        m_shader.SetInt("uLit", 1);
        if (pad) {
            DrawPad({base.x, game.PadHeight(), base.z}, 0.57F);
        } else {
            DrawCrate(base, 0.57F);
        }
        m_shader.SetInt("uLit", 0);
        glDisable(GL_CULL_FACE);
    }
}

void SceneRenderer::DrawIceShells(const Game& game, const BeatFrame& beat) const {
    glEnable(GL_CULL_FACE);
    for (const Game::Tower& tower : game.Towers()) {
        if (tower.IsFrozen()) {
            DrawMesh(m_iceShell, PlacedTowerFrame(game, tower.placement, beat),
                     {0.53F, 0.89F, 1.0F, 0.55F});
        }
    }
    glDisable(GL_CULL_FACE);
}

void SceneRenderer::DrawTileOverlay(const glm::vec3& top, float width, const glm::vec4& color) const {
    const glm::mat4 model = glm::scale(glm::translate(glm::mat4{1.0F}, top), {width, 1.0F, width});
    DrawMesh(m_quad, model, color);
}

void SceneRenderer::DrawDeployment(const Game& game, const Deployment& deployment,
                                    std::optional<TileCoord> hoveredCell) const {
    const auto preset = deployment.Preset();
    const auto locked = deployment.Locked();
    if (!preset || (!hoveredCell && !locked)) {
        return;
    }

    const MapGrid& grid = game.Grid();
    const TowerPlacement preview = locked ? *locked : TowerPlacement{*hoveredCell, *preset, Facing::North};
    const bool legal = game.CheckPlacement(preview.cell, preview.preset) == Game::Placement::Allowed;
    const glm::vec3 tileTop = game.TowerBase(preview.cell);
    const float width = 2.0F * grid.TileHalfWidth();

    DrawTileOverlay(tileTop + glm::vec3{0.0F, 0.015F, 0.0F}, width,
                    legal ? glm::vec4{0.38F, 0.96F, 0.81F, 0.40F}
                          : glm::vec4{1.0F, 0.20F, 0.22F, 0.68F});
    if (legal) {
        const glm::vec3 tint = PresetColor(preview.preset);
        for (int z = 0; z < grid.CellsZ(); ++z) {
            for (int x = 0; x < grid.CellsX(); ++x) {
                const TileCoord cell{x, z};
                if (CoversCell(preview, cell)) {
                    DrawTileOverlay(grid.CellCenter(cell) + glm::vec3{0.0F, 0.018F, 0.0F},
                                    width, {tint, 0.39F});
                }
            }
        }
        if (locked) {
            const TileCoord step = ForwardStep(preview.facing);
            const TileCoord next{preview.cell.x + step.x, preview.cell.z + step.z};
            const glm::vec3 offset{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
            const glm::vec3 top = grid.Contains(next) ? grid.CellCenter(next)
                                                    : tileTop + offset * grid.TileSize();
            DrawTileOverlay(top + glm::vec3{0.0F, 0.032F, 0.0F}, width * 0.73F,
                            {0.87F, 1.0F, 0.95F, 0.82F});
        }
        m_shader.SetInt("uLit", 1);
        glEnable(GL_CULL_FACE);
        DrawTower(TowerTransform(tileTop, preview.facing), preview.preset, 0.50F);
        glDisable(GL_CULL_FACE);
        m_shader.SetInt("uLit", 0);
    }
}

void SceneRenderer::DrawInspection(const Game& game, TileCoord selected) const {
    const auto* tower = game.FindTower(selected);
    if (!tower) {
        return;
    }
    const auto& grid = game.Grid();
    const auto& placement = tower->placement;
    const bool dark = game.GetEnvironment().State() == EnvironmentState::Darkness;
    const float width = 2.0F * grid.TileHalfWidth();
    const glm::vec3 tint = PresetColor(placement.preset);
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const auto top = grid.CellCenter(cell) + glm::vec3{0.0F, 0.024F, 0.0F};
            if (dark && Environment::TowerLight(placement, cell) > 0.0F) {
                DrawTileOverlay(top, width, {1.0F, 0.83F, 0.40F, 0.30F});
            }
            if (CoversCell(placement, cell)) {
                DrawTileOverlay(top, width * 0.70F, {tint, 0.76F});
            }
        }
    }
}

void SceneRenderer::DrawSelection(const Game& game, const Deployment& deployment,
                                  const glm::mat4& viewProjection, const BeatFrame& beat) const {
    const auto draw = [&](const glm::mat4& frame, glm::vec3 center, glm::vec3 size, bool flat = false) {
        if (!flat) {
            size += glm::vec3{0.09F};
        }
        m_selection.Draw(viewProjection * glm::scale(glm::translate(frame, center), size), flat);
    };
    constexpr glm::mat4 identity{1.0F};
    if (const auto id = deployment.InspectedEnemy()) {
        if (const auto* enemy = game.FindEnemy(*id)) {
            const bool fur = UsesFurModel(*enemy);
            auto frame = EnemyFrame(game, *enemy, beat, HasSkinnedEnemy());
            frame[3].y += LightenLift(game, *enemy);
            draw(frame, {0.0F, fur ? 0.36F : Game::kEnemyCenterHeight, 0.0F},
                 fur ? glm::vec3{0.76F} : kEnemySize);
        }
        return;
    }
    const auto cell = deployment.InspectedCell();
    if (!cell) {
        return;
    }
    const auto base = game.Grid().CellCenter(*cell);
    switch (deployment.Stage()) {
        case DeploymentStage::InspectingTower: {
            if (const auto* tower = game.FindTower(*cell)) {
                glm::vec3 low{0.0F}, high{0.0F};
                for (const auto& part : kTowerParts) {
                    low = glm::min(low, part.center - part.size * 0.5F);
                    high = glm::max(high, part.center + part.size * 0.5F);
                }
                draw(PlacedTowerFrame(game, tower->placement, beat),
                     (low + high) * 0.5F, high - low);
            }
            break;
        }
        case DeploymentStage::InspectingBox: {
            const float width = Game::kBoxHalfWidth * 2.0F + 0.008F;
            draw(identity, base + glm::vec3{0.0F, Game::kBoxHeight * 0.5F, 0.0F},
                 {width, Game::kBoxHeight, width});
            break;
        }
        case DeploymentStage::InspectingPad: {
            const float width = Game::kPadHalfWidth * 2.0F;
            draw(identity, game.TowerBase(*cell) - glm::vec3{0.0F, kPadThickness * 0.5F, 0.0F},
                 {width, kPadThickness, width});
            break;
        }
        case DeploymentStage::InspectingPillar:
            if (const auto* pillar = game.FindPillar(*cell)) {
                draw(PillarTransform(base, *pillar), {0.0F, Game::kPillarHeight * 0.5F, 0.0F},
                     {kPillarWidth, Game::kPillarHeight, kPillarWidth});
            }
            break;
        case DeploymentStage::InspectingRock:
            draw(RockTransform(base), glm::vec3{0.0F}, kRockSize);
            break;
        case DeploymentStage::InspectingFloor: {
            const float width = game.Grid().TileHalfWidth() * 2.0F;
            draw(identity, base + glm::vec3{0.0F, 0.016F, 0.0F}, {width, 1.0F, width}, true);
            break;
        }
        default:
            break;
    }
}

void SceneRenderer::DrawHealthBars(const Game& game, const glm::mat4& view, const BeatFrame& beat) const {
    const glm::mat3 cameraAxes = glm::transpose(glm::mat3{view});
    for (const auto& pillar : game.Pillars()) {
        if (!pillar.collapsed && !pillar.fallStep) {
            const auto anchor = game.Grid().CellCenter(pillar.cell) + glm::vec3{0.0F, 2.02F, 0.0F};
            const float fraction = static_cast<float>(pillar.health) / Game::kPillarHealth;
            DrawStatusBar(cameraAxes, anchor, fraction, {0.84F, 0.78F, 0.65F, 1.0F});
            if (pillar.health == 0) {
                DrawBox(anchor + glm::vec3{0.0F, 0.14F, 0.0F},
                        {0.12F, 0.11F, 0.12F}, {1.0F, 0.57F, 0.21F, 1.0F});
            }
        }
    }
    for (const Game::Enemy& enemy : game.Enemies()) {
        const bool fur = UsesFurModel(enemy);
        const auto model = EnemyFrame(game, enemy, beat, HasSkinnedEnemy());
        auto anchor = glm::vec3(model * glm::vec4{0.0F, fur ? 0.84F : 0.83F, 0.0F, 1.0F});
        anchor.y += LightenLift(game, enemy);
        DrawStatusBar(cameraAxes, anchor, static_cast<float>(enemy.health) / enemy.MaxHealth(),
                      game.IsEmpowered(enemy) ? glm::vec4{0.89F, 0.53F, 1.0F, 1.0F}
                                              : glm::vec4{0.33F, 0.91F, 0.45F, 1.0F});
        const int weight = game.EffectiveWeight(enemy);
        const glm::vec4 tint = enemy.blockedFeedback > 0.0F ? glm::vec4{1.0F, 0.54F, 0.23F, 1.0F} :
            (weight != enemy.baseWeight ? glm::vec4{0.48F, 0.94F, 1.0F, 1.0F}
                                       : glm::vec4{0.89F, 0.90F, 0.95F, 1.0F});
        glm::mat4 pip{1.0F};
        pip[0] = glm::vec4{cameraAxes[0] * 0.081F, 0.0F};
        pip[1] = glm::vec4{cameraAxes[2], 0.0F};
        pip[2] = glm::vec4{cameraAxes[1] * 0.063F, 0.0F};
        const auto row = anchor + cameraAxes[1] * 0.105F;
        for (int i = 0; i < weight; ++i) {
            const float offset = 0.12F * (static_cast<float>(i) - 0.5F * (weight - 1));
            pip[3] = glm::vec4{row + cameraAxes[0] * offset, 1.0F};
            DrawMesh(m_quad, pip, tint);
        }
        if (enemy.pitImmune) {
            pip[3] = glm::vec4{row + cameraAxes[0] * 0.24F, 1.0F};
            DrawMesh(m_quad, pip, {0.99F, 0.74F, 0.32F, 1.0F});
        }
    }
    const bool storm = game.GetEnvironment().State() == EnvironmentState::OriginiumStorm;
    for (const Game::Tower& tower : game.Towers()) {
        auto anchor = glm::vec3(PlacedTowerFrame(game, tower.placement, beat) *
                                glm::vec4{0.0F, 1.16F, 0.0F, 1.0F});
        if (tower.IsFrozen()) {
            DrawStatusBar(cameraAxes, anchor,
                          tower.effects.frozenRemaining / Game::kDeploymentFreezeSeconds,
                          {0.45F, 0.85F, 1.0F, 1.0F});
            anchor += cameraAxes[1] * 0.13F;
        }
        if (storm || tower.health < Game::kTowerHealth) {
            DrawStatusBar(cameraAxes, anchor, static_cast<float>(tower.health) / Game::kTowerHealth,
                          {1.0F, 0.54F, 0.26F, 1.0F});
        }
    }
}

void SceneRenderer::DrawStatusBar(const glm::mat3& cameraAxes, glm::vec3 anchor, float fraction,
                                  const glm::vec4& color) const {
    const glm::vec3 right = cameraAxes[0];
    const glm::vec3 up = cameraAxes[1];
    const glm::vec3 towardCamera = cameraAxes[2];
    constexpr float width = 0.56F;
    constexpr float height = 0.09F;

    glm::mat4 bar{1.0F};
    bar[0] = glm::vec4{right * width, 0.0F};
    bar[1] = glm::vec4{towardCamera, 0.0F};
    bar[2] = glm::vec4{up * height, 0.0F};
    bar[3] = glm::vec4{anchor, 1.0F};
    DrawMesh(m_quad, bar, {0.21F, 0.09F, 0.10F, 1.0F});
    if (fraction <= 0.0F) {
        return;
    }

    glm::mat4 fill = bar;
    fill[0] *= fraction;
    fill[3] = glm::vec4{anchor - right * (width * (1.0F - fraction) * 0.5F)
                       + towardCamera * 0.006F, 1.0F};
    DrawMesh(m_quad, fill, color);
}
