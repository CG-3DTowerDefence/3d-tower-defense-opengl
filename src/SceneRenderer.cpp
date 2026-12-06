#include "SceneRenderer.h"

#include "Primitives.h"

#include <glm/gtc/matrix_transform.hpp>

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
        case TowerPreset::Line: return {0.24F, 0.67F, 0.98F};
    }
    return glm::vec3{1.0F};
}

} // namespace

SceneRenderer::SceneRenderer(const std::filesystem::path& shaderDir, const MapGrid& grid)
    : m_shader(shaderDir / "mesh.vert", shaderDir / "mesh.frag"),
      m_skinnedShader(shaderDir / "skinned.vert", shaderDir / "mesh.frag"),
      m_waterShader(shaderDir / "water.vert", shaderDir / "water.frag"),
      m_map(CreateTileMapMesh(grid)),
      m_floorMarkers(CreateFloorMarkersMesh(grid)),
      m_cube(CreateCubeMesh(0.5F)),
      m_quad(CreateCellHighlightMesh(1.0F)),
      m_water(CreateWaterMesh(grid)),
      m_iceShell(CreateIceShellMesh()),
      m_windArrow(CreateWindArrowMesh()),
      m_particles(shaderDir),
      m_selection(shaderDir),
      m_hud(shaderDir),
      m_gridTransform(grid.Min().x, grid.Min().z, 1.0F / grid.TileSize()) {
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
        m_monsterMesh = std::make_unique<SkinnedMesh>(*m_monsterModel);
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
        m_furMesh = std::make_unique<SkinnedMesh>(*m_furModel);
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
                             const glm::vec4& tint) const {
    m_shader.SetMat4("uModel", model);
    m_shader.SetVec4("uTint", tint);
    mesh.Draw();
}

void SceneRenderer::DrawBox(const glm::vec3& center, const glm::vec3& size,
                            const glm::vec4& color) const {
    const glm::mat4 model = glm::scale(glm::translate(glm::mat4{1.0F}, center), size);
    DrawMesh(m_cube, model, color);
}

void SceneRenderer::DrawCrate(glm::vec3 base, float alpha) const {
    constexpr float width = Game::kBoxHalfWidth * 2.0F;
    DrawBox(base + glm::vec3{0.0F, Game::kBoxHeight * 0.5F, 0.0F},
            {width, Game::kBoxHeight, width}, {0.23F, 0.51F, 0.50F, alpha});
    if (alpha >= 1.0F) {
        for (const float x : {-0.22F, 0.22F}) {
            DrawBox(base + glm::vec3{x, 0.515F, 0.0F},
                    {0.095F, 0.052F, width + 0.008F}, {0.81F, 0.73F, 0.43F, alpha});
        }
    }
}

void SceneRenderer::DrawTower(const glm::mat4& model, TowerPreset preset, float alpha,
                              float brightness) const {
    const glm::vec3 tint = PresetColor(preset) * brightness;
    const std::array colors{tint * 0.64F, tint, glm::mix(tint, glm::vec3{brightness}, 0.56F), tint};
    for (std::size_t i = 0; i < kTowerParts.size(); ++i) {
        const auto& part = kTowerParts[i];
        DrawMesh(m_cube, glm::scale(glm::translate(model, part.center), part.size), {colors[i], alpha});
    }
}

void SceneRenderer::DrawEnemyModel(const Game& game, const Game::Enemy& enemy, const BeatFrame& beat) {
    const Environment& environment = game.GetEnvironment();
    const bool fur = UsesFurModel(enemy);
    SkinnedModel* skinnedModel = fur ? m_furModel.get() : m_monsterModel.get();
    SkinnedMesh* skinnedMesh = fur ? m_furMesh.get() : m_monsterMesh.get();
    std::vector<glm::mat4>* joints = fur ? &m_furJoints : &m_monsterJoints;
    const int idleClip = fur ? m_furIdleClip : m_idleClip;
    const int walkClip = fur ? m_furWalkClip : m_walkClip;
    const int attackClip = fur ? m_furAttackClip : m_attackClip;
    const float scale = fur ? kFurMonsterScale : kMonsterScale;
    if (skinnedModel == nullptr || skinnedMesh == nullptr || joints == nullptr) {
        return;
    }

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
    skinnedModel->ComputeJointMatrices(clip, time, *joints);

    const auto model = glm::scale(EnemyFrame(game, enemy, beat, true), glm::vec3{scale});

    const bool empowered = game.IsEmpowered(enemy);
    const bool originium = game.EnemyAttack(enemy) > 1;
    glm::vec4 tint{1.0F};
    if (empowered) {
        tint = {0.86F, 0.35F, 1.0F, 1.0F};
    } else if (originium) {
        tint = {1.0F, 0.65F, 0.45F, 1.0F};
    }
    const float lift = LightenLift(game, enemy);

    m_skinnedShader.SetMat4("uModel", model);
    m_skinnedShader.SetMat4Array(
        "uJoints", joints->data(),
        static_cast<int>(std::min<std::size_t>(joints->size(),
                                               SkinnedModel::kMaxBones)));
    m_skinnedShader.SetVec4("uTint", tint);
    m_skinnedShader.SetFloat("uEmission", empowered ? 0.32F : 0.0F);
    m_skinnedShader.SetFloat("uHitFlash", HitFlash(enemy.hitFlashRemaining));
    m_skinnedShader.SetFloat("uLighten", lift > 0.0F ? 1.0F : 0.0F);
    m_skinnedShader.SetFloat("uLightenLift", lift);
    skinnedMesh->Draw();
}

void SceneRenderer::Draw(const Game& game, const Camera& camera, const Deployment& deployment,
                         std::optional<TileCoord> hoveredCell, const HudLayout& hud, glm::vec2 cursor,
                         int windowWidth, int windowHeight, int framebufferHeight, bool showFields,
                         const BeatFrame& beat) {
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
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const glm::mat4 view = camera.View();
    const glm::mat4 viewProjection = camera.Projection() * view;
    m_shader.Use();
    m_shader.SetMat4("uViewProjection", viewProjection);
    m_shader.SetVec3("uGrid", m_gridTransform);
    m_shader.SetInt("uDarkness", dark);
    m_shader.SetInt("uStormAtmosphere", storm);
    m_shader.SetInt("uFrostSurface", frost);
    m_shader.SetVec3("uEye", camera.Position());
    m_shader.SetInt("uLit", 1);
    DrawMesh(m_map, glm::mat4{1.0F}, glm::vec4{1.0F});
    DrawResonance(game);
    m_shader.SetInt("uFrostSurface", 0);
    m_shader.SetInt("uLit", dark ? 0 : 1);
    DrawMesh(m_floorMarkers, glm::mat4{1.0F}, glm::vec4{dark ? 0.82F : 1.0F, dark ? 0.82F : 1.0F,
                                                       dark ? 0.82F : 1.0F, 1.0F});
    m_shader.SetInt("uLit", 1);

    for (const Game::Tower& tower : game.Towers()) {
        const bool flooded = !tower.onPad && game.IsFlooded(tower.placement.cell);
        m_shader.SetFloat("uHitFlash", HitFlash(tower.hitFlashRemaining));
        const float brightness = flooded ? 0.42F : ((tower.IsFrozen() || tower.IsStunned()) ? 0.68F : 1.0F);
        DrawTower(PlacedTowerFrame(game, tower.placement, beat), tower.placement.preset, 1.0F, brightness);
    }
    m_shader.SetFloat("uHitFlash", 0.0F);
    for (const auto cell : game.Boxes()) {
        DrawCrate(game.Grid().CellCenter(cell), 1.0F);
    }
    DrawTerrain(game);
    const bool useMonster = HasSkinnedEnemy();
    if (useMonster) {
        m_skinnedShader.Use();
        m_skinnedShader.SetMat4("uViewProjection", viewProjection);
        m_skinnedShader.SetVec3("uGrid", m_gridTransform);
        m_skinnedShader.SetInt("uDarkness", dark);
        m_skinnedShader.SetInt("uStormAtmosphere", storm);
        m_skinnedShader.SetInt("uFrostSurface", 0);
        m_skinnedShader.SetVec3("uEye", camera.Position());
        m_skinnedShader.SetInt("uLit", 1);
        m_skinnedShader.SetVec4("uResonance", glm::vec4{0.0F});
    }
    for (const Game::Enemy& enemy : game.Enemies()) {
        if (useMonster) {
            DrawEnemyModel(game, enemy, beat);
            continue;
        }

        const bool empowered = game.IsEmpowered(enemy);
        m_shader.SetFloat("uEmission", empowered ? 0.32F : 0.0F);
        m_shader.SetFloat("uHitFlash", HitFlash(enemy.hitFlashRemaining));
        const float lift = LightenLift(game, enemy);
        m_shader.SetFloat("uLighten", lift > 0.0F ? 1.0F : 0.0F);
        m_shader.SetFloat("uLightenLift", lift);
        const bool originium = game.EnemyAttack(enemy) > 1;
        const auto model = glm::scale(glm::translate(EnemyFrame(game, enemy, beat, false),
                                            {0.0F, Game::kEnemyCenterHeight, 0.0F}), kEnemySize);
        DrawMesh(m_cube, model, empowered ? glm::vec4{0.86F, 0.35F, 1.0F, 1.0F}
                                          : (originium ? glm::vec4{0.99F, 0.57F, 0.38F, 1.0F}
                                                       : glm::vec4{0.91F, 0.27F, 0.22F, 1.0F}));
    }
    if (useMonster) {
        m_shader.Use();
    }
    m_shader.SetFloat("uHitFlash", 0.0F);
    m_shader.SetFloat("uLighten", 0.0F);
    m_shader.SetFloat("uLightenLift", 0.0F);
    m_shader.SetFloat("uEmission", 0.0F);
    for (const auto& falling : game.FallingEnemies()) {
        const float t = glm::clamp(falling.elapsed / Game::kPitFallSeconds, 0.0F, 1.0F);
        const glm::vec3 point = glm::mix(falling.start, falling.bottom, glm::vec3{t, t * t, t});
        const float shrink = 1.0F - 0.55F * t;
        DrawBox(point + glm::vec3{0.0F, Game::kEnemyCenterHeight * shrink, 0.0F},
                glm::vec3{Game::kEnemyHalfWidth * 2.0F, 0.60F, Game::kEnemyHalfWidth * 2.0F} * shrink,
                {0.97F, 0.45F, 0.26F, 1.0F});
    }
    m_shader.SetInt("uLit", 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (const auto& tower : game.Towers()) {
        if (game.TowerFloor(tower) == TileEffect::Heal) {
            const float alpha = 0.20F + 0.07F * std::sin(environment.AnimationTime() * 3.0F);
            const auto top = game.TowerBase(tower.placement.cell) + glm::vec3{0.0F, 0.012F, 0.0F};
            DrawTileOverlay(top, game.Grid().TileHalfWidth() * 2.0F, {0.49F, 1.0F, 0.64F, alpha});
        }
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    if (dark) {
        const auto base = game.Grid().CellCenter(environment.Beacon()) +
                          glm::vec3{-0.33F, 0.0F, 0.0F};
        DrawBox(base + glm::vec3{0.0F, 0.26F, 0.0F},
                {0.08F, 0.52F, 0.08F}, {0.30F, 0.33F, 0.32F, 1.0F});
        DrawBox(base + glm::vec3{0.0F, 0.58F, 0.0F},
                {0.23F, 0.17F, 0.23F}, {1.0F, 0.91F, 0.54F, 1.0F});
    }
    for (const Game::Projectile& projectile : game.Projectiles()) {
        DrawBox(projectile.position, glm::vec3{0.16F}, {1.0F, 0.85F, 0.25F, 1.0F});
    }
    if (environment.State() == EnvironmentState::Tide &&
        environment.WaterHeight() + Environment::kMaxWaveHeight > 0.0F) {
        DrawWater(environment, camera, viewProjection);
        m_shader.Use();
    }
    if (showFields) {
        if (storm) {
            DrawWindField(environment, game.Grid());
        }
        DrawRoutes(game);
    }
    DrawIceShells(game, beat);
    m_particles.Draw(environment, game.Grid(), viewProjection, framebufferHeight);
    m_shader.Use();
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
    m_hud.Draw(game, deployment, hud, cursor, windowWidth, windowHeight, beat.Status());
}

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

void SceneRenderer::DrawPad(glm::vec3 top, float alpha) const {
    constexpr float width = Game::kPadHalfWidth * 2.0F;
    DrawBox(top - glm::vec3{0.0F, kPadThickness * 0.5F, 0.0F}, {width, kPadThickness, width},
            {0.38F, 0.63F, 0.77F, alpha});
    if (alpha >= 1.0F) {
        for (const float x : {-0.24F, 0.0F, 0.24F}) {
            DrawBox(top + glm::vec3{x, -0.006F, 0.0F}, {0.09F, 0.024F, width * 0.93F},
                    {0.63F, 0.93F, 0.96F, 1.0F});
        }
    }
}

void SceneRenderer::DrawTerrain(const Game& game) const {
    for (const auto cell : game.Pads()) {
        DrawPad(game.TowerBase(cell), 1.0F);
    }
    for (const auto cell : game.Rocks()) {
        DrawMesh(m_cube, glm::scale(RockTransform(game.Grid().CellCenter(cell)), kRockSize),
                 {0.61F, 0.48F, 0.37F, 1.0F});
    }
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed) {
            continue;
        }
        const auto model = PillarTransform(game.Grid().CellCenter(pillar.cell), pillar);
        constexpr float width = kPillarWidth;
        m_shader.SetFloat("uHitFlash", HitFlash(pillar.hitFlashRemaining));
        const auto shaft = glm::translate(model, {0.0F, Game::kPillarHeight * 0.5F, 0.0F});
        DrawMesh(m_cube, glm::scale(shaft, {width * 0.76F, Game::kPillarHeight, width * 0.76F}),
                 pillar.health == 0 ? glm::vec4{0.84F, 0.54F, 0.29F, 1.0F}
                                    : glm::vec4{0.62F, 0.54F, 0.45F, 1.0F});
        for (const float y : {0.12F, 1.67F}) {
            DrawMesh(m_cube, glm::scale(glm::translate(model, {0.0F, y, 0.0F}), {width, 0.23F, width}),
                     {0.47F, 0.42F, 0.36F, 1.0F});
        }
    }
    m_shader.SetFloat("uHitFlash", 0.0F);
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
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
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
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void SceneRenderer::DrawIceShells(const Game& game, const BeatFrame& beat) const {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    for (const Game::Tower& tower : game.Towers()) {
        if (tower.IsFrozen()) {
            DrawMesh(m_iceShell, PlacedTowerFrame(game, tower.placement, beat),
                     {0.53F, 0.89F, 1.0F, 0.55F});
        }
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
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

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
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
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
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
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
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
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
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
        DrawStatusBar(cameraAxes, anchor, static_cast<float>(enemy.health) / Game::kEnemyHealth,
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
