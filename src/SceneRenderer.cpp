#include "LevelEditor.h"
#include "SceneRenderer.h"
#include "TowerRange.h"
#include "TowerRangePreview.h"

#include "Primitives.h"
#include "LevelMap.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

constexpr glm::vec3 kEnemySize{Game::kEnemyHalfWidth * 2.0F, 0.60F, Game::kEnemyHalfWidth * 2.0F};
constexpr float kMonsterScale = 0.90F;
constexpr float kFurMonsterScale = 0.80F;
constexpr float kPinkSheepScale = 1.0F;
constexpr float kLambScale = 0.80F;
constexpr float kPi = 3.14159265358979323846F;
constexpr glm::vec3 kRockSize{0.62F, 0.44F, 0.54F};
constexpr float kPadThickness = 0.13F;
constexpr float kPillarWidth = Game::kPillarRadius * 2.0F;

// Gribb-Hartmann frustum extraction (GL NDC z in [-1, +1]) used to skip offscreen
// portal cameras whose aperture lies entirely outside the main view.
std::array<glm::vec4, 6> FrustumPlanes(const glm::mat4& viewProjection) {
    const glm::vec4 row0{viewProjection[0][0], viewProjection[1][0], viewProjection[2][0], viewProjection[3][0]};
    const glm::vec4 row1{viewProjection[0][1], viewProjection[1][1], viewProjection[2][1], viewProjection[3][1]};
    const glm::vec4 row2{viewProjection[0][2], viewProjection[1][2], viewProjection[2][2], viewProjection[3][2]};
    const glm::vec4 row3{viewProjection[0][3], viewProjection[1][3], viewProjection[2][3], viewProjection[3][3]};
    std::array<glm::vec4, 6> planes{row3 + row0, row3 - row0, row3 + row1, row3 - row1, row3 + row2, row3 - row2};
    for (auto& plane : planes) {
        const float length = glm::length(glm::vec3(plane));
        if (length > 1e-6F) {
            plane /= length;
        }
    }
    return planes;
}

bool SphereInFrustum(const std::array<glm::vec4, 6>& planes, const glm::vec3& center, float radius) {
    for (const auto& plane : planes) {
        if (glm::dot(glm::vec3(plane), center) + plane.w < -radius) {
            return false;
        }
    }
    return true;
}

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

td::DeathGhostTier EnemyDeathTier(const Game& game, const Game::Enemy& enemy) {
    EnemyTier tier = enemy.isBossOrUnstoppable ? EnemyTier::Boss : EnemyTier::Normal;
    if (enemy.templateIndex >= 0) {
        const auto index = static_cast<std::size_t>(enemy.templateIndex);
        const auto& configured = game.Level().enemyTemplates;
        if (!configured.empty()) {
            if (index < configured.size()) tier = configured[index].tier;
        } else {
            static const auto defaults = DefaultEnemyTemplates();
            if (index < defaults.size()) tier = defaults[index].tier;
        }
    }
    if (enemy.isBossOrUnstoppable || tier == EnemyTier::Boss) return td::DeathGhostTier::Boss;
    return tier == EnemyTier::Elite ? td::DeathGhostTier::Elite : td::DeathGhostTier::Normal;
}

glm::mat4 TowerTransform(glm::vec3 base, Facing facing) {
    return glm::rotate(glm::translate(glm::mat4{1.0F}, base), FacingToYaw(facing), {0.0F, 1.0F, 0.0F});
}

glm::mat4 ClassTowerTransform(glm::vec3 base, td::TowerClass cls, Facing facing) {
    return glm::rotate(glm::translate(glm::mat4{1.0F}, base), td::ClassFacingToYaw(cls, facing), {0.0F, 1.0F, 0.0F});
}

glm::mat4 PlacedTowerFrame(const Game& game, const TowerPlacement& tower, const BeatFrame& beat) {
    const float offset = static_cast<float>((tower.cell.x * 3 + tower.cell.z * 5) % 7) * 0.014F;
    return TowerTransform(game.TowerBase(tower.cell), tower.facing) * BeatDeformation(beat, offset);
}

glm::mat4 PlacedTowerFrame(const Game& game, const Game::Tower& tower, const BeatFrame& beat) {
    if (!tower.m1Combat) {
        return PlacedTowerFrame(game, tower.placement, beat);
    }
    const float offset = static_cast<float>((tower.placement.cell.x * 3 + tower.placement.cell.z * 5) % 7) * 0.014F;
    return ClassTowerTransform(game.TowerBase(tower.placement.cell), tower.cls, tower.placement.facing) *
           BeatDeformation(beat, offset);
}

float SniperCharge(const Game::Tower& tower) {
    if (tower.combat.skillActive) return 1.0F;
    if (tower.combat.mode != td::TowerMode::Sniper_Pierce ||
        tower.combat.state != td::TowerState::Attacking) return 0.0F;
    const float time = tower.combat.animTimeSec;
    return glm::smoothstep(0.0F, td::FrameToSec(33), time) *
           (1.0F - glm::smoothstep(td::FrameToSec(33), td::FrameToSec(39), time));
}

glm::vec3 TowerModeAccentColor(td::TowerClass cls, td::TowerMode mode) {
    const td::TowerMode eff = td::EffectiveTowerMode(cls, mode);
    switch (eff) {
        case td::TowerMode::Sniper_Precision:     return {0.26F, 0.88F, 1.00F};
        case td::TowerMode::Sniper_Fan:           return {0.66F, 0.42F, 1.00F};
        case td::TowerMode::Sniper_Pierce:        return {0.76F, 0.96F, 1.00F};
        case td::TowerMode::Caster_Focus:         return {0.64F, 0.20F, 1.00F};
        case td::TowerMode::Caster_Disperse:      return {0.28F, 0.68F, 1.00F};
        case td::TowerMode::Supporter_Silence:    return {0.68F, 0.27F, 0.94F};
        case td::TowerMode::Supporter_Weightless: return {1.00F, 0.56F, 0.22F};
        case td::TowerMode::Specialist_Push:      return {0.33F, 0.92F, 1.00F};
        case td::TowerMode::Specialist_Pull:      return {0.48F, 0.30F, 0.96F};
        case td::TowerMode::Default:              break;
    }
    switch (cls) {
        case td::TowerClass::Guard:    return {1.00F, 0.44F, 0.08F};
        case td::TowerClass::Defender: return {0.42F, 0.92F, 0.56F};
        case td::TowerClass::Vanguard: return {0.34F, 0.78F, 1.00F};
        case td::TowerClass::Medic:    return {0.22F, 0.94F, 0.66F};
        default:                       return {0.36F, 0.84F, 1.00F};
    }
}

float MorphProgress(const td::TowerCombatState& combat) {
    if (combat.state != td::TowerState::Morphing) return -1.0F;
    const float dur = td::kTowerSpecs[static_cast<std::size_t>(combat.cls)].morphDurationSec;
    if (dur <= 1.0e-4F) return -1.0F;
    return std::clamp(1.0F - combat.stateTimerSec / dur, 0.0F, 1.0F);
}

glm::vec4 SocketMaterialTint(const Game::Tower& tower, float mixRatio, float simNow) {
    const auto& combat = tower.combat;
    glm::vec4 result{0.0F};
    switch (tower.cls) {
        case td::TowerClass::Sniper: {
            if (combat.skillActive) {
                const auto mode = td::EffectiveTowerMode(tower.cls, combat.activeSkillMode);
                const float pulse = 0.5F + 0.5F * std::sin(simNow * 7.5F);
                if (mode == td::TowerMode::Sniper_Fan) {
                    result = {0.68F, 0.40F, 1.00F, 1.45F + 0.30F * pulse};
                } else if (mode == td::TowerMode::Sniper_Pierce) {
                    result = {0.74F, 0.96F, 1.00F, 1.75F + 0.35F * pulse};
                } else {
                    result = {0.32F, 0.88F, 1.00F, 1.38F + 0.28F * pulse};
                }
            } else {
                result = {0.24F, 0.64F, 1.0F, 0.06F + 1.30F * SniperCharge(tower)};
            }
            break;
        }
        case td::TowerClass::Caster: {
            const auto mode = td::EffectiveTowerMode(tower.cls,
                combat.skillActive ? combat.activeSkillMode : combat.mode);
            const bool focus = mode == td::TowerMode::Caster_Focus;
            const float stacks = static_cast<float>(std::clamp(tower.focusStacks, 0, 5)) / 5.0F;
            const float pulse = 0.5F + 0.5F * std::sin(simNow * 6.0F);
            const glm::vec3 color = focus ? glm::vec3{0.62F, 0.18F, 1.00F}
                                          : glm::vec3{0.26F, 0.66F, 1.00F};
            const float glow = (focus ? 0.22F + 0.55F * stacks : 0.18F) +
                               (combat.skillActive ? (1.10F + 0.28F * pulse) : 0.0F);
            result = {color, glow};
            break;
        }
        case td::TowerClass::Guard: {
            const float ratio = combat.maxSp > 0.0F ? combat.sp / combat.maxSp : 0.0F;
            const float pulse = 0.5F + 0.5F * std::sin(simNow * 6.5F);
            if (combat.skillActive) {
                result = {1.00F, 0.42F, 0.06F, 2.25F + 0.35F * pulse};
            } else if (ratio >= 0.995F) {
                result = {1.00F, 0.58F, 0.14F, 1.55F + 0.30F * pulse};
            } else if (ratio >= 0.40F) {
                result = {1.00F, 0.38F, 0.05F, 0.80F + 0.55F * ratio};
            } else {
                result = {1.00F, 0.36F, 0.045F, 0.05F + 0.30F * ratio};
            }
            break;
        }
        case td::TowerClass::Defender: {
            if (combat.skillActive) {
                const float pulse = 0.5F + 0.5F * std::sin(simNow * 4.8F);
                result = {0.72F, 0.92F, 0.44F, 0.78F + 0.24F * pulse};
            }
            break;
        }
        case td::TowerClass::Supporter:
            result = {glm::mix(glm::vec3{0.68F, 0.27F, 0.94F}, glm::vec3{1.0F, 0.56F, 0.22F}, mixRatio), 0.87F};
            break;
        case td::TowerClass::Specialist:
            result = {glm::mix(glm::vec3{0.33F, 0.92F, 1.0F}, glm::vec3{0.43F, 0.30F, 0.94F}, mixRatio), 0.92F};
            break;
        default: break;
    }
    const float morphP = MorphProgress(combat);
    if (morphP >= 0.0F) {
        const float surge = std::sin(morphP * kPi);
        const glm::vec3 accent = TowerModeAccentColor(tower.cls, combat.mode);
        result = {glm::mix(glm::vec3(result), accent, result.a > 0.01F ? 0.65F * surge : 1.0F),
                  result.a + 0.72F * surge};
    }
    return result;
}

std::optional<glm::vec3> WorldSocket(const glm::mat4& root, const std::vector<glm::mat4>& pose, int node) {
    if (node < 0 || static_cast<std::size_t>(node) >= pose.size()) return std::nullopt;
    return glm::vec3(root * pose[static_cast<std::size_t>(node)][3]);
}

bool VisualEventActive(const td::CombatVisualEvent& event, float now) {
    const float age = now - event.spawnSimTime;
    return event.durationSec > 0.0F && age >= 0.0F && age < event.durationSec;
}

glm::vec3 TowerEmissionColor(TowerPreset preset) {
    switch (preset) {
        case TowerPreset::Line: return {0.08F, 0.52F, 1.0F};
        case TowerPreset::Fan:  return {1.0F, 0.34F, 0.045F};
        case TowerPreset::Push: return {1.0F, 0.71F, 0.06F};
        case TowerPreset::Pull: return {0.60F, 0.08F, 1.0F};
        case TowerPreset::Slow: return {0.10F, 1.0F, 0.74F};
    }
    return {0.08F, 0.52F, 1.0F};
}

glm::vec4 EnemyModelTint(const Game& game, const Game::Enemy& enemy) {
    glm::vec4 tint{enemy.colorTint, 1.0F};
    if (game.IsBoss(enemy)) {
        // Modulate the albedo. Flat emission washes out the dark parts of the outfit.
        const auto& boss = game.Boss();
        const float heat = static_cast<float>(std::max(0, boss.phase - 1)) * 0.13F +
                           (boss.warning > 0.0F ? 0.15F : 0.0F);
        tint *= glm::vec4{1.0F + heat, 1.0F - heat, 1.0F - heat, 1.0F};
    }
    return tint;
}

float SkinnedEnemyYaw(const Game& game, const Game::Enemy& enemy, glm::vec3 base) {
    glm::vec3 direction{0.0F, 0.0F, 1.0F};
    if (enemy.blockedBy) {
        direction = game.Grid().CellCenter(*enemy.blockedBy) - base;
    } else if (enemy.forced) {
        direction = enemy.forced->end - enemy.forced->start;
    } else if (enemy.movementTarget) {
        // The target is the entrance itself during the stop, so the direction is zero.
        if (enemy.waypointWaitRemaining > 0.0F && game.IsBoss(enemy)) {
            if (const auto* portal = game.FindPortalEntry(*enemy.movementTarget))
                return FacingToYaw(portal->entryFacing) + kPi;
        }
        direction = game.Grid().CellCenter(*enemy.movementTarget) - base;
    }
    const glm::vec2 flat{direction.x, direction.z};
    return glm::dot(flat, flat) > 1.0e-6F ? std::atan2(direction.x, direction.z) : 0.0F;
}

glm::mat4 EnemyFrame(const Game& game, const Game::Enemy& enemy, const BeatFrame& beat, bool skinned) {
    auto base = game.EnemyDisplayPosition(enemy);
    if (enemy.isFlying) {
        const float t = static_cast<float>(game.GetEnvironment().AnimationTime());
        base.y += 0.10F * std::sin(t * 3.8F + static_cast<float>(enemy.id) * 1.1F);
    }
    auto frame = glm::translate(glm::mat4{1.0F}, base);
    if (skinned) {
        frame = glm::rotate(frame, SkinnedEnemyYaw(game, enemy, base), {0.0F, 1.0F, 0.0F});
    }
    const float offset = 0.5F + static_cast<float>(enemy.id % 7) * 0.019F;
    glm::mat4 result = frame * BeatDeformation(beat, offset);
    if (enemy.spawnBurstElapsed < Game::kEnemySpawnBurstSeconds) {
        const float t = glm::clamp(enemy.spawnBurstElapsed / Game::kEnemySpawnBurstSeconds,
                                   0.0F, 1.0F);
        const float smooth = t * t * (3.0F - 2.0F * t);
        const float hop = std::sin(t * kPi) * 0.30F;
        const glm::vec3 burstOffset = (enemy.spawnOrigin - base) * (1.0F - smooth) +
                                      glm::vec3{0.0F, hop, 0.0F};
        const float pop = std::max(0.02F, smooth * (1.0F + 0.24F * std::sin(t * kPi)));
        result = glm::translate(glm::mat4{1.0F}, burstOffset) * result *
                 glm::scale(glm::mat4{1.0F}, glm::vec3{pop});
    }
    return result;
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
    if (std::abs(pillar.yawDegrees) > 1e-3F) {
        model = glm::rotate(model, glm::radians(pillar.yawDegrees), {0.0F, 1.0F, 0.0F});
    }
    return model;
}

float Halton(std::uint32_t index, std::uint32_t base) {
    float f = 1.0F;
    float r = 0.0F;
    while (index > 0) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(index % base);
        index /= base;
    }
    return r;
}

std::uint64_t CellKey(TileCoord cell) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell.x)) << 32U) |
           static_cast<std::uint64_t>(static_cast<std::uint32_t>(cell.z));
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

glm::mat4 FungiModelMatrix(const MapGrid& grid, const FungiPropSpec& prop, const BeatFrame& beat) {
    const glm::vec3 pos = grid.CellCenter(prop.cell) + glm::vec3{prop.offsetXZ.x, 0.0F, prop.offsetXZ.y};
    glm::mat4 m = glm::translate(glm::mat4{1.0F}, pos);
    if (std::abs(prop.yawRad) > 1e-4F) {
        m = glm::rotate(m, prop.yawRad, glm::vec3{0.0F, 1.0F, 0.0F});
    }
    if (beat.strength > 0.0F) {
        BeatFrame scaledBeat = beat;
        // Ground-anchored volume-preserving F8 Q-bounce: heavier 0.75x for giant orange canopies, lively 1.05x for small/medium mushrooms.
        scaledBeat.strength = beat.strength * (prop.kind == FungiKind::StainedGlass ? 0.75F : 1.05F);
        const float phase = static_cast<float>((prop.cell.x * 5 + prop.cell.z * 7) % 11) * 0.014F;
        m = m * BeatDeformation(scaledBeat, phase);
    }
    return glm::scale(m, glm::vec3{prop.scale});
}

glm::mat4 ScenePropModel(const MapGrid& grid, const ScenePropSpec& prop) {
    const auto frame = glm::translate(glm::mat4{1.0F}, grid.CellCenter(prop.cell));
    return glm::scale(glm::rotate(frame, glm::radians(prop.yawDegrees), {0, 1, 0}),
                      {prop.mirrored ? -prop.scale : prop.scale, prop.scale, prop.scale});
}

glm::mat4 SurfaceDecalModel(const MapGrid& grid, const SurfaceDecalSpec& decal) {
    const auto frame = glm::translate(glm::mat4{1.0F}, grid.CellCenter(decal.cell));
    const float width = grid.TileSize() * 0.95F * decal.scale;
    return glm::scale(glm::rotate(frame, glm::radians(decal.yawDegrees), {0, 1, 0}), {width, 0.085F, width});
}

constexpr int kFirstAuthoredDecal = 3;
constexpr glm::vec3 kOriginiumGlow{0.27F, 0.062F, 0.015F};

bool HasIceProps(const Game& game) {
    const auto& props = game.Level().sceneProps;
    return std::any_of(props.begin(), props.end(), [](const auto& p) { return p.kind == ScenePropKind::IceCrystal; });
}

GLuint CreateSolidTex1x1(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA8, 1, 1);
    const std::uint8_t px[4]{r, g, b, a};
    glTextureSubImage2D(tex, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return tex;
}

} // namespace

SceneRenderer::SceneRenderer(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath,
                             const MapGrid& grid)
    : m_pipeline(shaderDir),
      m_pbr(shaderDir, hdrPath),
      m_shadowMap(shaderDir, grid),
      m_spotShadows(shaderDir),
      m_shader(shaderDir / "mesh.vert", shaderDir / "mesh.frag"),
      m_terrainShader(shaderDir / "mesh.vert", shaderDir / "terrain.frag"),
      m_skinnedShader(shaderDir / "skinned.vert", shaderDir / "mesh.frag"),
      m_deathGhostShader(shaderDir / "mesh.vert", shaderDir / "mesh.frag", "#define TD_DEATH_GHOST 1\n"),
      m_deathGhostSkinnedShader(shaderDir / "skinned.vert", shaderDir / "mesh.frag", "#define TD_DEATH_GHOST 1\n"),
      m_waterShader(shaderDir / "water.vert", shaderDir / "water.frag"),
      m_waterTessShader(shaderDir / "water_tess.vert", shaderDir / "water.tesc",
                        shaderDir / "water.tese", shaderDir / "water.frag"),
      m_decalShader(shaderDir / "decal.vert", shaderDir / "decal.frag"),
      m_jellyShader(shaderDir / "mushroom_translucent.vert", shaderDir / "mushroom_jelly.frag"),
      m_glassShader(shaderDir / "mushroom_translucent.vert", shaderDir / "mushroom_glass.frag"),
      m_gpuDriven(shaderDir),
      m_backdrop(shaderDir),
      m_hizPyramid(shaderDir),
      m_vxgi(shaderDir),
      m_clouds(shaderDir),
      m_vfx(shaderDir),
      m_portals(shaderDir),
      m_fluidSim(shaderDir, grid),
      m_map(CreateTileMapMesh(grid)),
      m_boxMarkers(CreateBoxMarkersMesh(grid)),
      m_floorMarkers(CreateFloorMarkersMesh(grid)),
      m_cube(CreateCubeMesh(0.5F)),
      m_hollowGateFrame(CreateHollowCubeFrameMesh(0.86F, 0.075F)),
      m_hollowGateCore(CreateHollowCubeCoreMesh(0.11F)),
      m_quad(CreateCellHighlightMesh(1.0F)),
      m_water(CreateWaterMesh(grid)),
      m_iceShell(CreateIceShellMesh()),
      m_goldenHex(CreateFlatPolygonMesh(6, true)),
      m_silenceRing(CreateFlatPolygonMesh(12, false)),
      m_socketRing(CreateFlatPolygonMesh(6, false)),
      m_wallArc(CreateFlatRingMesh(8, 3.8F)),
      m_windArrow(CreateWindArrowMesh()),
      m_particles(shaderDir),
      m_prayerSnow(shaderDir),
      m_selection(shaderDir),
      m_hud(shaderDir),
      m_gridTransform(grid.Min().x, grid.Min().z, 1.0F / grid.TileSize()),
      m_groundData(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ()) {
    m_fallbackWhite = CreateSolidTex1x1(255, 255, 255, 255);
    m_fallbackNormal = CreateSolidTex1x1(128, 128, 255, 255);
    m_fallbackBlack = CreateSolidTex1x1(0, 0, 0, 255);
    m_modules = {&m_pipeline, &m_pipeline.EffectsLifecycle(), &m_fluidSim, &m_pbr.Atmosphere(),
                 &m_portals, &m_vfx, &m_gpuDriven, &m_backdrop, &m_vxgi, &m_hizPyramid, &m_clouds, &m_particles,
                 &m_prayerSnow, &m_shadowMap, &m_spotShadows, &m_snapshotVisuals};
    m_enemyFeedback.reserve(512);
    m_obstacleFeedback.reserve(64);
    RebuildMapTextures(grid);
    for (int i = 0; i < static_cast<int>(ScenePropKind::Count); ++i) {
        m_scenePropMeshes.push_back(CreateScenePropMesh(static_cast<ScenePropKind>(i)));
    }

    auto model = std::make_unique<SkinnedModel>();
    std::string error;
    const auto modelPath = shaderDir.parent_path() / "models" / "chiikawa.glb";
    if (model->Load(modelPath, error)) {
        m_idleClip = model->FindClip("Idle");
        m_walkClip = model->FindClip("Walk");
        m_attackClip = model->FindClip("Attack");
        m_monsterModel = std::move(model);
        m_monsterMesh = std::make_unique<SkinnedMesh>(*m_monsterModel, modelPath.parent_path());
    } else {
        std::cerr << "First enemy model disabled: " << error << '\n';
    }

    auto fur = std::make_unique<SkinnedModel>();
    error.clear();
    const auto furPath = shaderDir.parent_path() / "models" / "zhang_xiaozhen.glb";
    if (fur->Load(furPath, error)) {
        m_furIdleClip = fur->FindClip("Idle");
        m_furWalkClip = fur->FindClip("Walk");
        m_furAttackClip = fur->FindClip("Attack");
        m_furModel = std::move(fur);
        m_furMesh = std::make_unique<SkinnedMesh>(*m_furModel, furPath.parent_path());
    } else {
        std::cerr << "Second enemy model disabled: " << error << '\n';
    }

    const auto loadExtraSkinned = [&](const char* filename, const char* label,
                                      std::unique_ptr<SkinnedModel>& model,
                                      std::unique_ptr<SkinnedMesh>& mesh,
                                      int& idle, int& walk, int& attack) {
        auto extra = std::make_unique<SkinnedModel>();
        std::string loadErr;
        const auto path = shaderDir.parent_path() / "models" / filename;
        if (extra->Load(path, loadErr)) {
            idle = extra->FindClip("Idle");
            walk = extra->FindClip("Walk");
            attack = extra->FindClip("Attack");
            model = std::move(extra);
            mesh = std::make_unique<SkinnedMesh>(*model, path.parent_path());
        } else {
            std::cerr << label << " model disabled: " << loadErr << '\n';
        }
    };
    loadExtraSkinned("pink_sheep.glb", "Pink sheep", m_pinkSheepModel, m_pinkSheepMesh,
                     m_pinkSheepIdleClip, m_pinkSheepWalkClip, m_pinkSheepAttackClip);
    loadExtraSkinned("sheep.glb", "Lamb", m_sheepModel, m_sheepMesh,
                     m_sheepIdleClip, m_sheepWalkClip, m_sheepAttackClip);
    loadExtraSkinned("talulah.glb", "Talulah", m_bossModel, m_bossMesh,
                     m_bossIdle, m_bossWalk, m_bossAttack);

    const auto loadStatic = [&](StaticAssetId assetId, const char* filename) -> std::unique_ptr<StaticMesh> {
        StaticModel asset;
        std::string loadErr;
        const auto assetPath = shaderDir.parent_path() / "models" / filename;
        if (asset.Load(assetPath, loadErr)) {
            m_gpuDriven.RegisterAsset(assetId, asset, assetPath.parent_path());
            return std::make_unique<StaticMesh>(asset, assetPath.parent_path());
        }
        std::cerr << "Static model disabled (" << filename << "): " << loadErr << '\n';
        return nullptr;
    };
    const auto loadStandalone = [&](const char* filename) -> std::unique_ptr<StaticMesh> {
        StaticModel asset;
        std::string loadErr;
        const auto assetPath = shaderDir.parent_path() / "models" / filename;
        if (asset.Load(assetPath, loadErr)) {
            return std::make_unique<StaticMesh>(asset, assetPath.parent_path());
        }
        std::cerr << "Fungi model disabled (" << filename << "): " << loadErr << '\n';
        return nullptr;
    };
    m_staticAssets.towerLinear = loadStatic(StaticAssetId::TowerLinear, "tower_linear.glb");
    m_staticAssets.towerFan = loadStatic(StaticAssetId::TowerFan, "tower_fan.glb");
    m_staticAssets.towerPusher = loadStatic(StaticAssetId::TowerPusher, "tower_pusher.glb");
    m_staticAssets.towerPuller = loadStatic(StaticAssetId::TowerPuller, "tower_puller.glb");
    m_staticAssets.routeBox = loadStatic(StaticAssetId::RouteBox, "route_box.glb");
    m_staticAssets.pillar = loadStatic(StaticAssetId::Pillar, "pillar.glb");
    m_staticAssets.rubble = loadStatic(StaticAssetId::Rubble, "rubble.glb");
    m_staticAssets.floatPad = loadStatic(StaticAssetId::FloatPad, "float_pad.glb");
    m_staticAssets.mushroomCluster = loadStatic(StaticAssetId::MushroomCluster, "mushroom_cluster.glb");
    m_staticAssets.mushroomJelly = loadStandalone("mushroom_jelly.glb");
    m_staticAssets.mushroomGlass = loadStandalone("mushroom_glass.glb");
    m_gallery.Load(shaderDir.parent_path() / "models");
    if (const auto* drone = m_gallery.FindDroneItem()) {
        m_snapshotVisuals.droneScratch.resize(static_cast<std::size_t>(drone->rig.NodeCount()));
    }
    if (const auto* vanguard = m_gallery.FindClassItem(td::TowerClass::Vanguard)) {
        m_snapshotVisuals.steedScratch.resize(static_cast<std::size_t>(vanguard->rig.NodeCount()));
    }
    m_snapshotVisuals.Reserve(grid);
    m_gpuDriven.Finalize();
}

void SceneRenderer::RebuildMapTextures(const MapGrid& grid) {
    m_gridTransform = {grid.Min().x, grid.Min().z, 1.0F / grid.TileSize()};
    m_terrainData.clear();
    m_terrainData.reserve(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ());
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const Tile& tile = grid.At({x, z});
            const float surface = tile.kind == TileKind::NoDeployGround ? 1.0F :
                                  tile.kind == TileKind::NoDeployHighGround ? 2.0F : 0.0F;
            m_terrainData.emplace_back(tile.kind == TileKind::Void ? -10.0F : tile.height,
                                       0.0F, surface, 0.0F);
        }
    }
    if (m_terrainTexture != 0) {
        glDeleteTextures(1, &m_terrainTexture);
        m_terrainTexture = 0;
    }
    glCreateTextures(GL_TEXTURE_2D, 1, &m_terrainTexture);
    glTextureStorage2D(m_terrainTexture, 1, GL_RGBA32F, grid.CellsX(), grid.CellsZ());
    glTextureParameteri(m_terrainTexture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_terrainTexture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureSubImage2D(m_terrainTexture, 0, 0, 0, grid.CellsX(), grid.CellsZ(),
                        GL_RGBA, GL_FLOAT, m_terrainData.data());

    std::vector<unsigned char> weightBytes;
    weightBytes.reserve(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ() * 4U);
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const Tile& t = grid.At({x, z});
            glm::vec4 w{0.0F};
            if (t.effect == TileEffect::Originium) {
                w = {0.18F, 0.00F, 0.00F, 0.82F};
            } else if (t.kind == TileKind::Obstacle) {
                w = {0.15F, 0.00F, 0.00F, 0.85F};
            } else if (t.kind == TileKind::Pit) {
                w = {0.00F, 0.55F, 0.00F, 0.45F};
            } else if ((t.kind == TileKind::Build && t.height > 0.25F) ||
                       t.kind == TileKind::NoDeployHighGround) {
                w = {0.08F, 0.00F, 0.92F, 0.00F};
            } else if (IsGroundWalkable(t.kind)) {
                w = (t.effect == TileEffect::Heal || t.effect == TileEffect::Haste)
                    ? glm::vec4{0.62F, 0.08F, 0.00F, 0.30F}
                    : glm::vec4{0.88F, 0.12F, 0.00F, 0.00F};
            } else {
                w = (t.effect == TileEffect::Heal || t.effect == TileEffect::Haste)
                    ? glm::vec4{0.20F, 0.45F, 0.00F, 0.35F}
                    : glm::vec4{0.14F, 0.86F, 0.00F, 0.00F};
            }
            for (int c = 0; c < 4; ++c) {
                weightBytes.push_back(static_cast<unsigned char>(std::clamp(std::lround(w[c] * 255.0F), 0L, 255L)));
            }
        }
    }
    if (m_terrainWeightTexture != 0) {
        glDeleteTextures(1, &m_terrainWeightTexture);
        m_terrainWeightTexture = 0;
    }
    glCreateTextures(GL_TEXTURE_2D, 1, &m_terrainWeightTexture);
    glTextureStorage2D(m_terrainWeightTexture, 1, GL_RGBA8, grid.CellsX(), grid.CellsZ());
    glTextureParameteri(m_terrainWeightTexture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_terrainWeightTexture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(m_terrainWeightTexture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_terrainWeightTexture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureSubImage2D(m_terrainWeightTexture, 0, 0, 0, grid.CellsX(), grid.CellsZ(),
                        GL_RGBA, GL_UNSIGNED_BYTE, weightBytes.data());
    if (!m_groundEffects || m_groundEffectsSize != glm::ivec2{grid.CellsX(), grid.CellsZ()}) {
        m_groundEffects = std::make_unique<Texture2D>(grid.CellsX(), grid.CellsZ(), GL_RGBA16F, GL_NEAREST);
        m_groundEffectsSize = {grid.CellsX(), grid.CellsZ()};
    }
}

void SceneRenderer::ResizeModules(glm::ivec2 renderSize) {
    if (renderSize.x <= 0 || renderSize.y <= 0 || renderSize == m_moduleRenderSize) return;
    m_moduleRenderSize = renderSize;
    for (auto* module : m_modules) module->OnResize(renderSize);
    m_hasPrevFrame = false;
    m_prevTaaJitter = {};
    m_haltonIndex = 0;
    m_vxgiSamplePhase = 0;
    m_autoExposureInitialized = false;
}

void SceneRenderer::RebuildShaderAssets() {
    m_clouds.RebuildNoise();
    m_pbr.RebuildIbl();
}

std::size_t SceneRenderer::ActiveDeathGhostCount() const {
    return static_cast<std::size_t>(std::count_if(m_deathGhosts.begin(), m_deathGhosts.end(),
                                                  [](const auto& ghost) { return ghost.active; }));
}

void SceneRenderer::ResetHistory() {
    for (auto* module : m_modules) module->OnResetHistory();
    m_frameDecals.clear();
    m_scorchMarks.clear();
    m_prevEnemyPositions.clear();
    m_enemyHistory.clear();
    for (auto& ghost : m_deathGhosts) ghost.active = false;
    m_enemyFeedback.clear();
    m_obstacleFeedback.clear();
    m_feedbackFrame = 0;
    m_towerPrevModels.clear();
    m_m1TowerVisuals.clear();
    m_pillarPrevModels.clear();
    m_fungiPrevModels.clear();
    m_prevKills = 0;
    m_hasPrevFrame = false;
    m_haltonIndex = 0;
    m_vxgiSamplePhase = 0;
    m_prevTaaJitter = {};
    m_autoExposureInitialized = false;
}

void SceneRenderer::RefreshLevelGeometry(const MapGrid& grid) {
    m_map = CreateTileMapMesh(grid);
    m_boxMarkers = CreateBoxMarkersMesh(grid);
    m_floorMarkers = CreateFloorMarkersMesh(grid);
    RebuildMapTextures(grid);
    m_groundData.assign(static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ(), glm::vec4{0.0F});
}

void SceneRenderer::RebuildForLevel(const Game& game) {
    ResetHistory();
    const MapGrid& grid = game.Grid();
    m_water = CreateWaterMesh(grid);
    RefreshLevelGeometry(grid);
    for (auto* module : m_modules) module->OnLevelRebuilt(game);
}

bool SceneRenderer::UsesFurModel(const Game::Enemy& enemy) const {
    if (m_furModel == nullptr || m_furMesh == nullptr) {
        return false;
    }
    if (enemy.customVisual.has_value()) {
        return *enemy.customVisual == EnemyVisualVariant::FurMonster || m_monsterMesh == nullptr;
    }
    // The second visual type is the medium-weight enemy; if the red model is
    // missing, the fur model stands in for everyone.
    return enemy.baseWeight == 2 || m_monsterMesh == nullptr;
}

bool SceneRenderer::UsesPinkSheepModel(const Game::Enemy& enemy) const {
    if (m_pinkSheepModel == nullptr || m_pinkSheepMesh == nullptr) {
        return false;
    }
    if (enemy.customVisual.has_value()) {
        return *enemy.customVisual == EnemyVisualVariant::PinkSheep;
    }
    return enemy.archetype == EnemyArchetype::Armored;
}

bool SceneRenderer::UsesLambModel(const Game::Enemy& enemy) const {
    if (m_sheepModel == nullptr || m_sheepMesh == nullptr) {
        return false;
    }
    if (enemy.customVisual.has_value()) {
        return *enemy.customVisual == EnemyVisualVariant::Lamb;
    }
    return enemy.archetype == EnemyArchetype::Lamb;
}

SceneRenderer::~SceneRenderer() {
    glDeleteTextures(1, &m_terrainTexture);
    if (m_terrainWeightTexture != 0) {
        glDeleteTextures(1, &m_terrainWeightTexture);
    }
    if (m_fallbackWhite != 0) glDeleteTextures(1, &m_fallbackWhite);
    if (m_fallbackNormal != 0) glDeleteTextures(1, &m_fallbackNormal);
    if (m_fallbackBlack != 0) glDeleteTextures(1, &m_fallbackBlack);
}

void SceneRenderer::DrawMesh(const Mesh& mesh, const glm::mat4& model,
                             const glm::vec4& tint, const Shader* depth,
                             const glm::mat4* prevModel) const {
    const auto& shader = depth ? *depth : m_shader;
    shader.SetMat4("uModel", model);
    if (!depth) {
        shader.SetMat4("uPrevModel", prevModel ? *prevModel : model);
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

void SceneRenderer::DrawStaticMesh(const StaticMesh& mesh, const glm::mat4& model, const glm::vec4& tint,
                                   const Shader* depth, bool pbr, const glm::mat4* prevModel) const {
    if (depth) {
        depth->SetMat4("uModel", model);
        mesh.Draw();
        return;
    }
    m_shader.SetMat4("uModel", model);
    m_shader.SetMat4("uPrevModel", prevModel ? *prevModel : model);
    m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
    m_shader.SetVec4("uTint", tint);
    mesh.DrawMaterials(m_shader, m_pbr.Materials(), pbr);
}

const StaticMesh* SceneRenderer::TowerAsset(TowerPreset preset) const {
    switch (preset) {
        case TowerPreset::Line:
        case TowerPreset::Slow:
            return m_staticAssets.towerLinear.get();
        case TowerPreset::Fan:
            return m_staticAssets.towerFan.get();
        case TowerPreset::Push:
            return m_staticAssets.towerPusher.get();
        case TowerPreset::Pull:
            return m_staticAssets.towerPuller.get();
    }
    return nullptr;
}

void SceneRenderer::DrawCrate(glm::vec3 base, float alpha, const Shader* depth) const {
    if (m_useStaticModels && m_staticAssets.routeBox) {
        DrawStaticMesh(*m_staticAssets.routeBox, glm::translate(glm::mat4{1.0F}, base),
                       {1.0F, 1.0F, 1.0F, alpha}, depth, m_pbrActive && alpha >= 1.0F);
        return;
    }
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
                              float brightness, const Shader* depth,
                              const glm::mat4* prevModel) const {
    if (m_useStaticModels) {
        if (const StaticMesh* asset = TowerAsset(preset)) {
            const glm::vec3 colorMod = preset == TowerPreset::Slow
                ? glm::vec3{0.55F, 1.15F, 1.02F} * brightness
                : glm::vec3{brightness};
            DrawStaticMesh(*asset, model, {colorMod, alpha}, depth, m_pbrActive && alpha >= 1.0F, prevModel);
            return;
        }
    }
    const glm::vec3 tint = PresetColor(preset) * brightness;
    const std::array colors{tint * 0.64F, tint, glm::mix(tint, glm::vec3{brightness}, 0.56F), tint};
    const glm::mat4& pm = prevModel ? *prevModel : model;
    for (std::size_t i = 0; i < kTowerParts.size(); ++i) {
        const auto& part = kTowerParts[i];
        const glm::mat4 partPrev = glm::scale(glm::translate(pm, part.center), part.size);
        DrawMesh(m_cube, glm::scale(glm::translate(model, part.center), part.size), {colors[i], alpha},
                 depth, &partPrev);
    }
}

void SceneRenderer::UpdateCombatFeedback(const Game& game, float simDt) {
    const float simNow = game.SimTime();
    if (m_hasPrevFrame && simDt <= 0.0F) {
        return; // Strictly freeze render-side hit/obstacle timers during Space pause.
    }
    ++m_feedbackFrame;
    const auto findEnemy = [&](std::uint32_t id) -> EnemyFeedbackEntry* {
        for (auto& entry : m_enemyFeedback) {
            if (entry.enemyId == id) return &entry;
        }
        return nullptr;
    };
    const auto makeAxis = [](std::uint32_t seed) -> glm::vec2 {
        const float ang = static_cast<float>((seed * 137U + 29U) % 360U) * 0.01745329F;
        return {std::cos(ang), std::sin(ang)};
    };
    for (const auto& enemy : game.Enemies()) {
        if (enemy.health <= 0 || enemy.inStasis) continue;
        EnemyFeedbackEntry* entry = findEnemy(enemy.id);
        if (entry == nullptr) {
            EnemyFeedbackEntry fresh{};
            fresh.enemyId = enemy.id;
            fresh.lastHealth = enemy.health;
            fresh.lastRemainingHits = enemy.remainingHits;
            fresh.lastHitFlash = enemy.hitFlashRemaining;
            fresh.seenFrame = m_feedbackFrame;
            if (enemy.hitFlashRemaining > 0.0F) {
                const float elapsed = std::clamp(Game::kHitFlashSeconds - enemy.hitFlashRemaining, 0.0F, Game::kHitFlashSeconds);
                fresh.shakeStartTime = simNow - elapsed;
                fresh.shakeStrength = enemy.HasHitCountHp() ? 0.055F : 0.072F;
                fresh.shakeAxis = makeAxis(enemy.id);
            }
            m_enemyFeedback.push_back(fresh);
            continue;
        }
        const bool hit = enemy.hitFlashRemaining > entry->lastHitFlash + 1.0e-4F ||
                         enemy.health < entry->lastHealth ||
                         (enemy.HasHitCountHp() && enemy.remainingHits < entry->lastRemainingHits);
        if (hit) {
            const int loss = std::max(0, entry->lastHealth - enemy.health);
            entry->shakeStartTime = simNow;
            entry->shakeStrength = std::clamp(0.050F + 0.008F * static_cast<float>(loss), 0.050F, 0.095F);
            entry->shakeAxis = makeAxis(enemy.id * 31U + static_cast<std::uint32_t>(enemy.health) * 17U +
                                        static_cast<std::uint32_t>(m_feedbackFrame));
        }
        entry->lastHealth = enemy.health;
        entry->lastRemainingHits = enemy.remainingHits;
        entry->lastHitFlash = enemy.hitFlashRemaining;
        entry->seenFrame = m_feedbackFrame;
    }
    m_enemyFeedback.erase(std::remove_if(m_enemyFeedback.begin(), m_enemyFeedback.end(),
        [this](const EnemyFeedbackEntry& e) { return e.seenFrame != m_feedbackFrame; }),
        m_enemyFeedback.end());

    const auto findObs = [&](std::uint64_t key) -> ObstacleFeedbackEntry* {
        for (auto& entry : m_obstacleFeedback) {
            if (entry.cellKey == key) return &entry;
        }
        return nullptr;
    };
    const auto touchObstacle = [&](TileCoord cell, int hp, float existingHitFlash) {
        const std::uint64_t key = CellKey(cell);
        ObstacleFeedbackEntry* entry = findObs(key);
        if (entry == nullptr) {
            ObstacleFeedbackEntry fresh{key, hp, -10.0F, m_feedbackFrame};
            if (existingHitFlash > 0.0F) {
                fresh.hitStartTime = simNow - std::clamp(Game::kHitFlashSeconds - existingHitFlash, 0.0F, Game::kHitFlashSeconds);
            } else {
                const glm::vec3 center = game.Grid().CellCenter(cell);
                for (const auto& ev : game.GetCombatVisualEvents()) {
                    if (ev.kind == td::CombatVfxKind::ObstacleHit && VisualEventActive(ev, simNow) &&
                        glm::dot(ev.startPos - center, ev.startPos - center) < 0.09F) {
                        fresh.hitStartTime = std::max(fresh.hitStartTime, ev.spawnSimTime);
                    }
                }
            }
            m_obstacleFeedback.push_back(fresh);
            return;
        }
        if (hp < entry->lastHealth || existingHitFlash > Game::kHitFlashSeconds * 0.85F) {
            entry->hitStartTime = simNow;
        }
        entry->lastHealth = hp;
        entry->seenFrame = m_feedbackFrame;
    };
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health > 0) touchObstacle(rock.cell, rock.health, 0.0F);
    }
    for (const auto& pillar : game.Pillars()) {
        if (!pillar.collapsed) touchObstacle(pillar.cell, pillar.health, pillar.hitFlashRemaining);
    }
    m_obstacleFeedback.erase(std::remove_if(m_obstacleFeedback.begin(), m_obstacleFeedback.end(),
        [this](const ObstacleFeedbackEntry& e) { return e.seenFrame != m_feedbackFrame; }),
        m_obstacleFeedback.end());
}

const SceneRenderer::EnemyFeedbackEntry* SceneRenderer::FindEnemyFeedback(std::uint32_t enemyId) const {
    for (const auto& entry : m_enemyFeedback) {
        if (entry.enemyId == enemyId) return &entry;
    }
    return nullptr;
}

const SceneRenderer::ObstacleFeedbackEntry* SceneRenderer::FindObstacleFeedback(TileCoord cell) const {
    const std::uint64_t key = CellKey(cell);
    for (const auto& entry : m_obstacleFeedback) {
        if (entry.cellKey == key) return &entry;
    }
    return nullptr;
}

glm::vec3 SceneRenderer::EnemyHitShakeOffset(std::uint32_t enemyId, float simNow, float& recoilScaleY) const {
    recoilScaleY = 1.0F;
    const auto* entry = FindEnemyFeedback(enemyId);
    if (!entry) return glm::vec3{0.0F};
    constexpr float kShakeDuration = 0.14F;
    const float age = simNow - entry->shakeStartTime;
    if (age < 0.0F || age >= kShakeDuration) return glm::vec3{0.0F};
    const float env = 1.0F - age / kShakeDuration;
    const float damp = env * env;
    const float osc = std::sin(age * 88.0F);
    recoilScaleY = 1.0F - 0.065F * damp * std::abs(osc);
    return {entry->shakeAxis.x * entry->shakeStrength * damp * osc, 0.0F,
            entry->shakeAxis.y * entry->shakeStrength * damp * osc};
}

float SceneRenderer::ObstacleHitFlash(TileCoord cell, float simNow) const {
    const auto* entry = FindObstacleFeedback(cell);
    if (!entry) return 0.0F;
    const float age = simNow - entry->hitStartTime;
    if (age < 0.0F || age >= Game::kHitFlashSeconds) return 0.0F;
    return HitFlash(Game::kHitFlashSeconds - age);
}

glm::vec3 SceneRenderer::ObstacleMicroShake(TileCoord cell, float simNow) const {
    const auto* entry = FindObstacleFeedback(cell);
    if (!entry) return glm::vec3{0.0F};
    constexpr float kDuration = 0.16F;
    const float age = simNow - entry->hitStartTime;
    if (age < 0.0F || age >= kDuration) return glm::vec3{0.0F};
    const float env = 1.0F - age / kDuration;
    const float amp = 0.048F * env * env;
    const float phase = age * 92.0F + static_cast<float>(cell.x * 3 + cell.z * 5);
    return {std::sin(phase) * amp, 0.0F, std::cos(phase * 1.15F) * amp};
}

glm::mat4 SceneRenderer::BreachableRockTransform(const Game& game, const Game::BreachableRock& rock) const {
    const float simNow = game.SimTime();
    const glm::vec3 base = game.Grid().CellCenter(rock.cell) + ObstacleMicroShake(rock.cell, simNow);
    const float yaw = static_cast<float>((rock.cell.x * 47 + rock.cell.z * 83) % 360) * 0.01745329F;
    glm::mat4 model = glm::translate(glm::mat4{1.0F}, base);
    model = glm::rotate(model, yaw, {0.0F, 1.0F, 0.0F});
    // Taller, heavier fractured monolith silhouette distinct from low collapsed rubble debris.
    return glm::scale(model, {1.36F, 1.78F, 1.36F});
}

SceneRenderer::GuideEnemy SceneRenderer::GuideModel(int selection) const {
    switch (selection) {
        case -2: return {m_bossModel.get(), m_bossMesh.get(), m_bossIdle};
        case -3: return {m_monsterModel.get(), m_monsterMesh.get(), m_idleClip};
        case -4: return {m_furModel.get(), m_furMesh.get(), m_furIdleClip};
        case -5: return {m_pinkSheepModel.get(), m_pinkSheepMesh.get(), m_pinkSheepIdleClip};
        case -6: return {m_sheepModel.get(), m_sheepMesh.get(), m_sheepIdleClip};
        default: return {};
    }
}

void SceneRenderer::PrepareEnemyPose(EnemyPose& pose, const Game& game, const Game::Enemy& enemy,
                                     const BeatFrame& beat) const {
    const Environment& environment = game.GetEnvironment();
    const float simNow = environment.AnimationTime();
    float recoilY = 1.0F;
    glm::vec3 visualShake = EnemyHitShakeOffset(enemy.id, simNow, recoilY);
    if (enemy.overloadState == Game::Enemy::OverloadState::WarmingUp) {
        const float p = enemy.overloadWarmupSeconds > 1.0e-4F
            ? std::clamp(1.0F - enemy.overloadWarmupRemaining / enemy.overloadWarmupSeconds, 0.0F, 1.0F) : 1.0F;
        const float tremor = 0.022F * (0.35F + 0.65F * p);
        visualShake.x += std::sin(simNow * 74.0F + static_cast<float>(enemy.id)) * tremor;
        visualShake.z += std::cos(simNow * 81.0F + static_cast<float>(enemy.id) * 1.7F) * tremor;
    }
    const float recoilXZ = 1.0F + 0.5F * (1.0F - recoilY);
    const glm::mat4 hitJitter = glm::translate(glm::mat4{1.0F}, visualShake);
    const glm::mat4 hitSquash = glm::scale(glm::mat4{1.0F}, {recoilXZ, recoilY, recoilXZ});

    const bool boss = game.IsBoss(enemy) && m_bossMesh && m_bossModel;
    const bool pinkSheep = UsesPinkSheepModel(enemy);
    const bool lamb = UsesLambModel(enemy);
    const bool fur = !pinkSheep && !lamb && UsesFurModel(enemy);
    const auto* skinnedModel = boss ? m_bossModel.get()
                              : pinkSheep ? m_pinkSheepModel.get()
                              : lamb ? m_sheepModel.get()
                              : fur ? m_furModel.get()
                              : m_monsterModel.get();
    pose.mesh = boss ? m_bossMesh.get()
              : pinkSheep ? m_pinkSheepMesh.get()
              : lamb ? m_sheepMesh.get()
              : fur ? m_furMesh.get()
              : m_monsterMesh.get();
    pose.lift = LightenLift(game, enemy);
    if (!pose.mesh) {
        pose.model = hitJitter * glm::scale(glm::translate(EnemyFrame(game, enemy, beat, false) * hitSquash,
                                   {0.0F, Game::kEnemyCenterHeight * enemy.visualScale, 0.0F}),
                                kEnemySize * enemy.visualScale);
        return;
    }
    const int idleClip = boss ? m_bossIdle : pinkSheep ? m_pinkSheepIdleClip
                        : lamb ? m_sheepIdleClip
                        : fur ? m_furIdleClip
                        : m_idleClip;
    const int walkClip = boss ? m_bossWalk : pinkSheep ? m_pinkSheepWalkClip
                        : lamb ? m_sheepWalkClip
                        : fur ? m_furWalkClip
                        : m_walkClip;
    const int attackClip = boss ? m_bossAttack : pinkSheep ? m_pinkSheepAttackClip
                          : lamb ? m_sheepAttackClip
                          : fur ? m_furAttackClip
                          : m_attackClip;
    const float baseScale = boss ? 1.0F : pinkSheep ? kPinkSheepScale
                          : lamb ? kLambScale
                          : fur ? kFurMonsterScale
                          : kMonsterScale;
    const float scale = baseScale * enemy.visualScale;

    const bool blocked = enemy.blockedBy.has_value();
    const bool waiting = enemy.waypointWaitRemaining > 0.0F && !enemy.forced;
    const bool moving = !waiting && (enemy.forced.has_value() || enemy.movementTarget.has_value());
    const bool spawning = enemy.spawnBurstElapsed < Game::kEnemySpawnBurstSeconds;

    int clip = idleClip;
    if (spawning) {
        clip = idleClip;
    } else if (blocked && attackClip >= 0) {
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
    if (boss && waiting) {
        // Hold a planted pose throughout the portal countdown, including cast telegraphs.
        clip = idleClip >= 0 ? idleClip : 0;
        time = 0.0F;
    } else if (boss && game.Boss().warning > 0.0F && attackClip >= 0) {
        clip = attackClip;
        time = 0.55F * (1.0F - game.Boss().warning / BossState::kCastSeconds);
    }
    skinnedModel->ComputeJointMatrices(clip, time, pose.joints);
    pose.model = hitJitter * glm::scale(EnemyFrame(game, enemy, beat, true) * hitSquash, glm::vec3{scale});
}

void SceneRenderer::SetEnemyPose(const EnemyPose& pose, const Shader& shader,
                                 const EnemyHistory* prev) const {
    const int count = static_cast<int>(std::min<std::size_t>(pose.joints.size(), SkinnedModel::kMaxBones));
    shader.SetMat4("uModel", pose.model);
    shader.SetFloat("uLightenLift", pose.lift);
    shader.SetMat4Array("uJoints", pose.joints.data(), count);
    if (prev != nullptr && prev->joints.size() == pose.joints.size()) {
        shader.SetMat4("uPrevModel", prev->model);
        shader.SetFloat("uPrevLightenLift", prev->lift);
        shader.SetMat4Array("uPrevJoints", prev->joints.data(), count);
    } else {
        shader.SetMat4("uPrevModel", pose.model);
        shader.SetFloat("uPrevLightenLift", pose.lift);
        shader.SetMat4Array("uPrevJoints", pose.joints.data(), count);
    }
}

void SceneRenderer::UpdateMotionHistory(const Game& game, const BeatFrame& beat) {
    std::unordered_map<int, EnemyHistory> nextEnemies;
    nextEnemies.reserve(game.Enemies().size());
    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        const auto& pose = m_enemyPoses[i];
        const auto& enemy = game.Enemies()[i];
        nextEnemies[enemy.id] = EnemyHistory{pose.model, pose.joints, pose.lift, enemy.teleportGeneration,
                                             pose.mesh, glm::vec4{enemy.colorTint, 1.0F},
                                             static_cast<EnemyTier>(EnemyDeathTier(game, enemy))};
    }
    m_enemyHistory = std::move(nextEnemies);

    std::unordered_map<std::uint64_t, glm::mat4> nextTowers;
    nextTowers.reserve(game.Towers().size());
    for (const auto& tower : game.Towers()) {
        nextTowers[CellKey(tower.placement.cell)] = PlacedTowerFrame(game, tower, beat);
    }
    m_towerPrevModels = std::move(nextTowers);

    std::unordered_map<std::uint64_t, glm::mat4> nextPillars;
    nextPillars.reserve(game.Pillars().size());
    for (const auto& pillar : game.Pillars()) {
        if (!pillar.collapsed) {
            nextPillars[CellKey(pillar.cell)] = PillarTransform(game.Grid().CellCenter(pillar.cell), pillar);
        }
    }
    m_pillarPrevModels = std::move(nextPillars);

    const auto& fungiProps = game.Level().fungiProps;
    m_fungiPrevModels.resize(fungiProps.size());
    for (std::size_t i = 0; i < fungiProps.size(); ++i) {
        m_fungiPrevModels[i] = FungiModelMatrix(game.Grid(), fungiProps[i], beat);
    }
}

void SceneRenderer::UpdateDeathGhosts(const Game& game, float simDt) {
    if (m_hasPrevFrame && simDt <= 0.0F) return;
    const float now = game.GetEnvironment().AnimationTime();
    for (auto& ghost : m_deathGhosts) {
        if (ghost.active && (now < ghost.spawnTime || now - ghost.spawnTime >= ghost.duration)) {
            ghost.active = false;
        }
    }

    for (const auto& event : game.GetCombatVisualEvents()) {
        if (event.kind != td::CombatVfxKind::EnemyDeath || !VisualEventActive(event, now) ||
            event.sourceId == td::kInvalidEntity) continue;
        bool alreadyCaptured = false;
        for (const auto& ghost : m_deathGhosts) {
            if (ghost.active && ghost.enemyId == event.sourceId) {
                alreadyCaptured = true;
                break;
            }
        }
        if (alreadyCaptured) continue;

        const auto history = m_enemyHistory.find(static_cast<int>(event.sourceId));
        if (history == m_enemyHistory.end()) continue;
        DeathGhost* slot = nullptr;
        float oldestRatio = -1.0F;
        for (auto& candidate : m_deathGhosts) {
            if (!candidate.active) {
                slot = &candidate;
                break;
            }
            const float ratio = (now - candidate.spawnTime) / std::max(candidate.duration, 1.0e-4F);
            if (ratio > oldestRatio) {
                oldestRatio = ratio;
                slot = &candidate;
            }
        }
        if (slot == nullptr) continue;

        DeathGhost fresh{};
        fresh.active = true;
        fresh.enemyId = event.sourceId;
        fresh.mesh = history->second.mesh;
        fresh.baseModel = history->second.model;
        fresh.model = fresh.baseModel;
        fresh.previousModel = fresh.baseModel;
        fresh.jointCount = static_cast<int>(std::min<std::size_t>(history->second.joints.size(),
                                                                  SkinnedModel::kMaxBones));
        if (fresh.jointCount > 0) {
            std::copy_n(history->second.joints.data(), fresh.jointCount, fresh.joints.data());
        }
        fresh.lift = history->second.lift;
        fresh.tint = history->second.tint;
        fresh.spawnTime = event.spawnSimTime;
        const auto tier = static_cast<td::DeathGhostTier>(history->second.tier);
        fresh.duration = td::DeathGhostDuration(event.durationSec, tier);
        fresh.seed = static_cast<std::uint32_t>(event.sourceId);
        fresh.style = event.slotIndex;

        for (const auto& tower : game.Towers()) {
            if (tower.combat.id != event.targetId) continue;
            const glm::vec3 away = event.startPos - game.TowerBase(tower.placement.cell);
            fresh.hitDirection = {away.x, 0.0F, away.z};
            break;
        }
        if (glm::dot(fresh.hitDirection, fresh.hitDirection) < 1.0e-8F) {
            if (const auto* feedback = FindEnemyFeedback(static_cast<std::uint32_t>(event.sourceId))) {
                fresh.hitDirection = {feedback->shakeAxis.x, 0.0F, feedback->shakeAxis.y};
            }
        }
        if (glm::dot(fresh.hitDirection, fresh.hitDirection) < 1.0e-8F) {
            const float angle = static_cast<float>((fresh.seed * 137U + 29U) % 360U) * 0.01745329F;
            fresh.hitDirection = {std::cos(angle), 0.0F, std::sin(angle)};
        }
        *slot = fresh;
    }

    for (auto& ghost : m_deathGhosts) {
        if (!ghost.active) continue;
        ghost.previousModel = ghost.model;
        const auto frame = td::EvaluateDeathGhostFrame(now - ghost.spawnTime, ghost.duration, ghost.style);
        ghost.model = td::ApplyDeathGhostFrame(ghost.baseModel, ghost.hitDirection, frame);
    }
}

void SceneRenderer::PrepareTowerPoses(const Game& game, float deltaSeconds) {
    for (auto& entry : m_m1TowerVisuals) entry.second.seen = false;
    for (const auto& tower : game.Towers()) {
        if (!tower.m1Combat) continue;
        const auto* item = m_gallery.FindClassItem(tower.cls);
        if (!item || !item->mesh || item->rig.NodeCount() == 0) continue;
        auto& visual = m_m1TowerVisuals[tower.combat.id];
        const bool firstFrame = visual.world.empty();
        const bool alternate = tower.combat.mode == td::TowerMode::Supporter_Weightless ||
                               tower.combat.mode == td::TowerMode::Specialist_Pull;
        const float target = alternate ? 1.0F : 0.0F;
        visual.modeBlend = firstFrame ? target
            : td::MoveTowardsScalar(visual.modeBlend, target, 4.0F * deltaSeconds);
        visual.world.swap(visual.prevWorld);
        EvaluateTowerRigPose(item->rig, item->idleClip, item->turretNode, item->bowNode,
                             item->shieldNode, tower.cls, tower.combat, true, deltaSeconds,
                             visual.runtime, visual.world);
        if (firstFrame) {
            visual.prevWorld = visual.world;
            const auto& parts = item->rig.Geometry().Parts();
            visual.translucent = std::any_of(parts.begin(), parts.end(), [](const auto& part) {
                return part.factors.baseColor.a < 0.99F;
            });
        }
        visual.seen = true;
        visual.deployedDocks = 0;
        visual.physicalRibbons = 0;
    }
    for (auto it = m_m1TowerVisuals.begin(); it != m_m1TowerVisuals.end();) {
        if (it->second.seen) ++it;
        else it = m_m1TowerVisuals.erase(it);
    }
}

void SceneRenderer::PrepareSocketEffects(const Game& game, const Camera& camera,
                                         const BeatFrame& beat, float simDt) {
    m_vfx.BeginSocketFrame();
    const auto eye = camera.Position();
    const float now = game.SimTime();
    for (const auto& tower : game.Towers()) {
        const auto found = m_m1TowerVisuals.find(tower.combat.id);
        if (!tower.m1Combat || found == m_m1TowerVisuals.end()) continue;
        const auto* item = m_gallery.FindClassItem(tower.cls);
        if (!item) continue;
        auto& visual = found->second;
        const auto root = PlacedTowerFrame(game, tower, beat);
        const auto socket = [&](int node) { return WorldSocket(root, visual.world, node); };
        const auto& sockets = item->sockets;
        const auto& combat = tower.combat;

        // Global Morphing (0.50s / 0.60s) vertical energy pulse between base and core.
        if (const float morphP = MorphProgress(combat); morphP >= 0.0F) {
            const float env = std::sin(morphP * kPi);
            const glm::vec3 basePos = socket(sockets.vfxBase).value_or(game.TowerBase(tower.placement.cell) + glm::vec3{0, 0.06F, 0});
            const glm::vec3 corePos = socket(sockets.core).value_or(basePos + glm::vec3{0, 0.92F, 0});
            const glm::vec3 accent = TowerModeAccentColor(tower.cls, combat.mode);
            m_vfx.QueueSocketBeam(basePos, corePos, eye, 0.032F + 0.024F * env,
                                  glm::vec4{accent * 1.15F, 0.85F * env},
                                  glm::vec4{accent * 1.45F, 0.25F * env}, true);
        }

        switch (tower.cls) {
            case td::TowerClass::Sniper: {
                const auto nock = socket(sockets.nock);
                const auto upper = socket(sockets.stringUpper);
                const auto lower = socket(sockets.stringLower);
                if (!nock || !upper || !lower) break;
                const float charge = SniperCharge(tower);
                const auto effMode = td::EffectiveTowerMode(tower.cls,
                    combat.skillActive ? combat.activeSkillMode : combat.mode);
                // 2B-2 high-contrast bowstring (dark saturated outer rim + luminous core).
                const float width = 0.015F + 0.008F * charge;
                glm::vec3 stringColor{0.34F, 0.84F, 1.00F};
                if (combat.skillActive) {
                    if (effMode == td::TowerMode::Sniper_Fan) stringColor = {0.72F, 0.46F, 1.00F};
                    else if (effMode == td::TowerMode::Sniper_Pierce) stringColor = {0.78F, 0.96F, 1.00F};
                    else stringColor = {0.42F, 0.94F, 1.00F};
                }
                const auto tintA = glm::vec4{stringColor * (0.95F + 0.45F * charge), 0.96F};
                const auto tintB = glm::vec4{glm::mix(stringColor, glm::vec3{1.0F}, 0.25F) * (1.05F + 0.45F * charge), 0.98F};
                m_vfx.QueueSocketBeam(*upper, *nock, eye, width, tintA, tintB, true);
                m_vfx.QueueSocketBeam(*lower, *nock, eye, width, tintA, tintB, true);
                if (const auto muzzle = socket(sockets.muzzle); muzzle && (charge > 0.04F || combat.skillActive)) {
                    const auto axis = *muzzle - *nock;
                    const float length = glm::length(axis);
                    if (length > 0.01F) {
                        const glm::vec3 dir = axis / length;
                        m_vfx.QueueSocketBeam(*muzzle - dir * 0.04F, *muzzle + dir * 0.16F, eye,
                            0.020F + 0.014F * charge,
                            glm::vec4{stringColor * 1.4F, 0.92F}, glm::vec4{stringColor * 0.8F, 0.0F}, true);
                        // 6.0s Overload 3-mode visual differentiation.
                        if (combat.skillActive) {
                            const float pulse = 0.72F + 0.28F * std::sin(now * 9.0F);
                            if (effMode == td::TowerMode::Sniper_Precision) {
                                // Precision Overload: crisp cyan-gold forward target-lock laser sight.
                                m_vfx.QueueSocketBeam(*muzzle, *muzzle + dir * 1.15F, eye, 0.014F * pulse,
                                    {0.96F, 0.82F, 0.34F, 0.92F}, {0.28F, 0.88F, 1.00F, 0.0F}, true);
                            } else if (effMode == td::TowerMode::Sniper_Fan) {
                                // Fan Overload: twin swept royal-violet energy wing arcs flanking core.
                                const glm::vec3 center = socket(sockets.core).value_or(*muzzle);
                                const glm::vec3 side = glm::normalize(glm::cross(dir, glm::vec3{0, 1, 0}));
                                for (float sgn : {-1.0F, 1.0F}) {
                                    constexpr int kSegs = 5;
                                    glm::vec3 prevPt = center + side * (0.14F * sgn) + dir * 0.10F;
                                    for (int s = 1; s <= kSegs; ++s) {
                                        const float u = static_cast<float>(s) / static_cast<float>(kSegs);
                                        const float ang = u * 1.15F;
                                        const glm::vec3 pt = center +
                                            side * (sgn * (0.14F + 0.36F * std::sin(ang))) +
                                            dir * (0.10F - 0.22F * u) + glm::vec3{0, 0.06F * std::sin(u * kPi), 0};
                                        m_vfx.QueueSocketBeam(prevPt, pt, eye, 0.018F * (1.0F - 0.45F * u),
                                            {0.72F, 0.42F, 1.00F, 0.88F * pulse},
                                            {0.34F, 0.86F, 1.00F, 0.78F * (1.0F - u)}, true);
                                        prevPt = pt;
                                    }
                                }
                            } else {
                                // Pierce Overload: supercharged white-plasma core rail from nock through muzzle.
                                m_vfx.QueueSocketBeam(*nock, *muzzle + dir * 0.32F, eye, 0.024F * pulse,
                                    {0.58F, 0.92F, 1.00F, 0.95F}, {1.00F, 0.96F, 0.82F, 0.92F}, true);
                            }
                        }
                    }
                }
                break;
            }
            case td::TowerClass::Guard: {
                // Anti-flashback guard: clear stale blade buffer on sheath, non-skill, or animation wrap.
                if (!combat.skillActive || combat.state == td::TowerState::SkillEnd ||
                    combat.animTimeSec + 1.0e-4F < visual.lastGuardAnimTime) {
                    visual.bladeCount = 0;
                    visual.nextBlade = 0;
                    visual.swinging = false;
                }
                visual.lastGuardAnimTime = combat.animTimeSec;

                const auto baseSocket = socket(sockets.bladeBase);
                const auto tipSocket = socket(sockets.bladeTip);
                // 10s Liberation persistent fiery edge glow along the drawn katana blade.
                if (combat.skillActive && baseSocket && tipSocket) {
                    const float pulse = 0.80F + 0.20F * std::sin(now * 8.5F);
                    m_vfx.QueueSocketBeam(*baseSocket, *tipSocket, eye, 0.024F * pulse,
                        {1.00F, 0.42F, 0.08F, 0.86F}, {1.00F, 0.84F, 0.34F, 0.94F}, true);
                }
                const bool swing = combat.skillActive && combat.state == td::TowerState::Attacking &&
                    combat.animTimeSec >= td::FrameToSec(6) && combat.animTimeSec <= td::FrameToSec(28);
                if (swing && simDt > 0.0F && baseSocket && tipSocket) {
                    if (!visual.swinging) visual.bladeCount = visual.nextBlade = 0;
                    visual.bladeTrail[visual.nextBlade] = {*baseSocket, *tipSocket, now};
                    visual.nextBlade = (visual.nextBlade + 1) % visual.bladeTrail.size();
                    visual.bladeCount = std::min(visual.bladeCount + 1, visual.bladeTrail.size());
                }
                visual.swinging = swing;
                const auto size = visual.bladeTrail.size();
                const auto oldest = (visual.nextBlade + size - visual.bladeCount) % size;
                const auto tint = [now](const M1TowerVisual::BladeSample& sample) {
                    const float fade = 1.0F - glm::smoothstep(0.0F, 0.20F, now - sample.time);
                    return glm::vec4{2.1F, 0.64F, 0.13F, fade * 0.82F};
                };
                for (std::size_t i = 1; i < visual.bladeCount; ++i) {
                    const auto& a = visual.bladeTrail[(oldest + i - 1) % size];
                    const auto& b = visual.bladeTrail[(oldest + i) % size];
                    if (now - b.time < 0.20F) {
                        m_vfx.QueueBladeStrip(glm::mix(a.base, a.tip, 0.20F), a.tip,
                                              glm::mix(b.base, b.tip, 0.20F), b.tip, tint(a), tint(b));
                    }
                }
                break;
            }
            case td::TowerClass::Medic: {
                const auto from = socket(sockets.crown[3]);
                const auto to = socket(sockets.crystal);
                if (combat.skillActive && from && to) {
                    m_vfx.QueueSocketBeam(*from, *to, eye, 0.022F,
                                          {0.08F, 1.52F, 0.90F, 0.88F}, {0.14F, 1.78F, 0.98F, 0.84F}, true);
                }
                break;
            }
            case td::TowerClass::Supporter: {
                const auto cell = tower.placement.cell;
                const auto stride = static_cast<std::size_t>(game.Grid().CellsX());
                const auto cellSlot = static_cast<std::size_t>(cell.z) * stride + cell.x;
                // Keep the cloth a deeper rose than the luminous bell and its pendants.
                const auto tint = glm::mix(glm::vec3{0.52F, 0.07F, 0.76F},
                                           glm::vec3{0.94F, 0.21F, 0.13F}, visual.modeBlend);
                const glm::vec3 bellCenter = socket(sockets.core)
                    .value_or(socket(sockets.aura).value_or(game.TowerBase(cell) + glm::vec3{0.0F, 0.78F, 0.0F}));
                const glm::vec4 bellCollider{bellCenter.x, bellCenter.y, bellCenter.z, 0.23F};
                for (std::size_t i = 0; i < sockets.clothTop.size(); ++i) {
                    const auto top = socket(sockets.clothTop[i]);
                    const auto bottom = socket(sockets.clothBottom[i]);
                    if (top && bottom &&
                        m_vfx.QueueRibbon(cellSlot * sockets.clothTop.size() + i, combat.id,
                                          *top, *bottom, tint, bellCollider)) {
                        visual.physicalRibbons |= static_cast<std::uint8_t>(1U << i);
                    }
                }
                break;
            }
            default: break;
        }
    }

    // #02 Caster independent Carlton drone 10f cast beams from real Drone_Carlton_Root_Socket_Muzzle.
    if (m_snapshotVisuals.dronesDeployed) {
        if (const auto* droneItem = m_gallery.FindDroneItem()) {
            const auto stride = m_snapshotVisuals.droneScratch.size();
            const int muzzleNode = droneItem->sockets.droneMuzzle;
            for (std::size_t i = 0; i < m_snapshotVisuals.m_droneSnaps.size(); ++i) {
                const auto& snap = m_snapshotVisuals.m_droneSnaps[i];
                if (!snap.deployed || !snap.hasBeam || i >= m_snapshotVisuals.droneRoots.size()) continue;
                glm::vec3 muzzlePos = glm::vec3(m_snapshotVisuals.droneRoots[i][3]);
                if (muzzleNode >= 0 && stride > static_cast<std::size_t>(muzzleNode)) {
                    const glm::mat4* pose = m_snapshotVisuals.droneWorld.data() + i * stride;
                    muzzlePos = glm::vec3((m_snapshotVisuals.droneRoots[i] * pose[muzzleNode])[3]);
                }
                const float fade = 1.0F - glm::smoothstep(0.08F, 1.0F, snap.beamAge);
                const float stackBoost = 1.0F + 0.10F * static_cast<float>(snap.rampStacks);
                const glm::vec3 startCol = snap.focusMode
                    ? glm::vec3{0.78F, 0.26F, 1.65F} * stackBoost
                    : glm::vec3{0.34F, 0.84F, 1.55F};
                const glm::vec3 endCol = snap.focusMode
                    ? glm::vec3{1.05F, 0.56F, 1.85F}
                    : glm::vec3{0.58F, 0.42F, 1.45F};
                const float beamWidth = (snap.focusMode ? 0.026F : 0.020F) * (0.45F + 0.55F * fade);
                m_vfx.QueueSocketBeam(muzzlePos, snap.targetPos, eye, beamWidth,
                                      glm::vec4{startCol, 0.92F * fade},
                                      glm::vec4{endCol, 0.85F * fade}, true);
            }
        }
    }

    // #05 Vanguard phantom steed trailing airflow streaks (enhances charge readability without white washout).
    for (std::size_t i = 0; i < m_snapshotVisuals.m_steedSnaps.size() && i < m_snapshotVisuals.steedRoots.size(); ++i) {
        const auto& steed = m_snapshotVisuals.m_steedSnaps[i];
        const float fade = glm::smoothstep(0.0F, 0.25F, steed.lifeRatio);
        const glm::vec3 pos = glm::vec3(m_snapshotVisuals.steedRoots[i][3]);
        const glm::vec3 fwd = glm::normalize(glm::vec3(-m_snapshotVisuals.steedRoots[i][2]));
        const glm::vec3 side = glm::normalize(glm::vec3(m_snapshotVisuals.steedRoots[i][0]));
        const float trailLen = steed.isSkillSteed ? 0.68F : 0.46F;
        const glm::vec3 streakCol = (steed.horseIndex % 2 == 0)
            ? glm::vec3{0.24F, 0.84F, 1.25F}
            : glm::vec3{0.18F, 0.62F, 1.18F};
        for (float sgn : {-1.0F, 1.0F}) {
            const glm::vec3 p0 = pos + side * (0.14F * sgn) + glm::vec3{0.0F, 0.08F, 0.0F};
            const glm::vec3 p1 = p0 - fwd * trailLen + glm::vec3{0.0F, 0.04F, 0.0F};
            m_vfx.QueueSocketBeam(p0, p1, eye, 0.018F * fade,
                                  glm::vec4{streakCol, 0.72F * fade},
                                  glm::vec4{streakCol * 0.45F, 0.0F}, true);
        }
    }

    for (const auto& event : game.GetCombatVisualEvents()) {
        if (!VisualEventActive(event, now)) continue;
        const float age = std::clamp((now - event.spawnSimTime) / event.durationSec, 0.0F, 1.0F);
        const float fade = 1.0F - glm::smoothstep(0.0F, 1.0F, age);
        const bool skill = (event.flags & td::CombatVisualEvent::kSkill) != 0;
        const bool critical = (event.flags & td::CombatVisualEvent::kCritical) != 0;
        const bool variant = (event.flags & td::CombatVisualEvent::kVariant) != 0;

        if (event.kind == td::CombatVfxKind::MedicHealBeam || event.kind == td::CombatVfxKind::CasterSkillBeam) {
            const bool medic = event.kind == td::CombatVfxKind::MedicHealBeam;
            glm::vec3 from = event.startPos;
            const auto visual = m_m1TowerVisuals.find(event.sourceId);
            const auto source = std::find_if(game.Towers().begin(), game.Towers().end(),
                [&event](const auto& tower) { return tower.m1Combat && tower.combat.id == event.sourceId; });
            if (source != game.Towers().end() && visual != m_m1TowerVisuals.end()) {
                if (const auto* item = m_gallery.FindClassItem(source->cls)) {
                    const auto& sockets = item->sockets;
                    const int node = medic && skill && event.slotIndex < 3 ? sockets.crown[event.slotIndex] : sockets.muzzle;
                    const auto root = PlacedTowerFrame(game, *source, beat);
                    from = WorldSocket(root, visual->second.world, node).value_or(from);
                }
            }
            if (medic) {
                const float strength = critical ? 1.32F : 1.0F;
                const bool pureCleanse = !skill && variant;
                // Strong Bloom hue separation: normal = warm amber-gold; skill 3+1 = high-saturation emerald-cyan; pure-cleanse = white-mint.
                const glm::vec3 startCol = skill
                    ? glm::vec3{0.08F, 1.56F, 0.88F}
                    : (pureCleanse ? glm::vec3{0.92F, 1.48F, 1.24F} : glm::vec3{1.58F, 0.94F, 0.16F});
                const glm::vec3 endCol = skill
                    ? glm::vec3{0.06F, 1.28F, 0.58F}
                    : (pureCleanse ? glm::vec3{0.48F, 1.38F, 1.06F} : glm::vec3{1.36F, 0.68F, 0.12F});
                const float width = (critical ? 0.056F : 0.036F) * (0.36F + 0.64F * fade);
                if (event.targetId == event.sourceId) {
                    // Self-heal: route an external orbital healing arc outside the crystal cage to prevent clipping.
                    const glm::vec3 towerOrigin = source != game.Towers().end()
                        ? game.TowerBase(source->placement.cell) : glm::vec3{event.endPos.x, event.endPos.y - 0.53F, event.endPos.z};
                    const glm::vec2 outXZ{from.x - towerOrigin.x, from.z - towerOrigin.z};
                    const glm::vec3 outDir = glm::dot(outXZ, outXZ) > 1.0e-5F
                        ? glm::normalize(glm::vec3{outXZ.x, 0.0F, outXZ.y}) : glm::vec3{1.0F, 0.0F, 0.0F};
                    const glm::vec3 tangent{-outDir.z, 0.0F, outDir.x};
                    const float baseAngle = static_cast<float>(event.slotIndex) * 2.0944F;
                    constexpr int kOrbitSegs = 6;
                    glm::vec3 prevPt = from;
                    for (int s = 1; s <= kOrbitSegs; ++s) {
                        const float u = static_cast<float>(s) / static_cast<float>(kOrbitSegs);
                        const float ang = baseAngle + u * 2.45F;
                        const float r = glm::mix(0.36F, 0.44F, std::sin(u * kPi));
                        const glm::vec3 pt = towerOrigin +
                            (std::cos(ang) * outDir + std::sin(ang) * tangent) * r +
                            glm::vec3{0.0F, glm::mix(from.y - towerOrigin.y, 0.16F, u) + 0.12F * std::sin(u * kPi), 0.0F};
                        m_vfx.QueueSocketBeam(prevPt, pt, eye, width * 0.92F,
                            glm::vec4{glm::mix(startCol, endCol, u - 1.0F / kOrbitSegs) * strength, 0.90F * fade},
                            glm::vec4{glm::mix(startCol, endCol, u) * strength, 0.86F * fade}, true);
                        prevPt = pt;
                    }
                } else {
                    // External target: arched trajectory stratified by slotIndex so 3+1 crown beams never cross/clip.
                    const glm::vec3 delta = event.endPos - from;
                    const glm::vec2 flat{delta.x, delta.z};
                    const glm::vec3 side = glm::dot(flat, flat) > 1.0e-5F
                        ? glm::normalize(glm::vec3{-flat.y, 0.0F, flat.x}) : glm::vec3{1.0F, 0.0F, 0.0F};
                    const float slotFan = skill ? (static_cast<float>(event.slotIndex) - 1.0F) * 0.14F : 0.0F;
                    const float lift = 0.14F + 0.11F * static_cast<float>(event.slotIndex);
                    const glm::vec3 mid = (from + event.endPos) * 0.5F +
                        glm::vec3{0.0F, lift, 0.0F} + side * slotFan;
                    constexpr int kSegs = 6;
                    glm::vec3 prevPt = from;
                    for (int s = 1; s <= kSegs; ++s) {
                        const float u = static_cast<float>(s) / static_cast<float>(kSegs);
                        const float inv = 1.0F - u;
                        const glm::vec3 pt = inv * inv * from + 2.0F * inv * u * mid + u * u * event.endPos;
                        m_vfx.QueueSocketBeam(prevPt, pt, eye, width,
                            glm::vec4{glm::mix(startCol, endCol, u - 1.0F / kSegs) * strength, 0.92F * fade},
                            glm::vec4{glm::mix(startCol, endCol, u) * strength, 0.86F * fade}, true);
                        prevPt = pt;
                    }
                }
            } else {
                // #02 Caster skill beams: Focus (kVariant) = thick deep astral-violet lock beam;
                // Disperse (!kVariant) = luminous cyan-violet arched dispersal beams.
                const glm::vec3 start = variant ? glm::vec3{0.82F, 0.24F, 1.85F} : glm::vec3{0.28F, 0.84F, 1.75F};
                const glm::vec3 finish = variant ? glm::vec3{1.25F, 0.62F, 1.90F} : glm::vec3{0.62F, 0.32F, 1.55F};
                const float width = (variant ? 0.056F : 0.042F) * (0.38F + 0.62F * fade);
                if (variant) {
                    m_vfx.QueueSocketBeam(from, event.endPos, eye, width,
                                          glm::vec4{start, 0.94F * fade}, glm::vec4{finish, 0.90F * fade}, true);
                } else {
                    const glm::vec3 mid = (from + event.endPos) * 0.5F +
                        glm::vec3{0.0F, 0.26F + 0.08F * static_cast<float>(event.slotIndex), 0.0F};
                    constexpr int kSegs = 6;
                    glm::vec3 prevPt = from;
                    for (int s = 1; s <= kSegs; ++s) {
                        const float u = static_cast<float>(s) / static_cast<float>(kSegs);
                        const float inv = 1.0F - u;
                        const glm::vec3 pt = inv * inv * from + 2.0F * inv * u * mid + u * u * event.endPos;
                        m_vfx.QueueSocketBeam(prevPt, pt, eye, width,
                            glm::vec4{glm::mix(start, finish, u - 1.0F / kSegs), 0.90F * fade},
                            glm::vec4{glm::mix(start, finish, u), 0.86F * fade}, true);
                        prevPt = pt;
                    }
                }
            }
        } else if (event.kind == td::CombatVfxKind::SniperPierceBeam) {
            // #01 Sniper Pierce railgun beam (+ overload plasma sheath).
            glm::vec3 from = event.startPos;
            const auto visual = m_m1TowerVisuals.find(event.sourceId);
            const auto source = std::find_if(game.Towers().begin(), game.Towers().end(),
                [&event](const auto& tower) { return tower.m1Combat && tower.combat.id == event.sourceId; });
            if (source != game.Towers().end() && visual != m_m1TowerVisuals.end()) {
                if (const auto* item = m_gallery.FindClassItem(source->cls)) {
                    from = WorldSocket(PlacedTowerFrame(game, *source, beat),
                                       visual->second.world, item->sockets.muzzle).value_or(from);
                }
            }
            const float coreW = (skill ? 0.072F : 0.048F) * (0.30F + 0.70F * fade);
            const glm::vec3 beamCol = skill ? glm::vec3{0.82F, 0.98F, 1.35F} : glm::vec3{0.34F, 0.88F, 1.30F};
            m_vfx.QueueSocketBeam(from, event.endPos, eye, coreW,
                                  glm::vec4{beamCol * 1.15F, 0.96F * fade},
                                  glm::vec4{beamCol * 0.95F, 0.82F * fade}, true);
            if (skill) {
                m_vfx.QueueSocketBeam(from, event.endPos, eye, coreW * 1.85F,
                                      {0.58F, 0.36F, 1.35F, 0.44F * fade},
                                      {0.26F, 0.82F, 1.30F, 0.24F * fade}, false);
            }
        } else if (event.kind == td::CombatVfxKind::GuardSkillBurst) {
            // #03 Guard 10f unsheathe burst: wide fiery horizontal crescent slash arc.
            const glm::vec3 dir = glm::length(glm::vec2{event.normal.x, event.normal.z}) > 1e-4F
                ? glm::normalize(glm::vec3{event.normal.x, 0.0F, event.normal.z})
                : glm::vec3{0, 0, 1};
            const glm::vec3 right{-dir.z, 0.0F, dir.x};
            const float radius = glm::mix(0.65F, critical ? 1.85F : 1.48F, glm::smoothstep(0.0F, 0.72F, age));
            const float thickness = glm::mix(0.36F, 0.10F, age);
            const glm::vec3 colLead = critical ? glm::vec3{2.4F, 1.55F, 0.48F} : glm::vec3{2.2F, 0.92F, 0.24F};
            const glm::vec3 colTrail = {1.85F, 0.36F, 0.06F};
            constexpr int kArcSegs = 8;
            const float halfAngle = 1.15F;
            for (int s = 0; s < kArcSegs; ++s) {
                const float u0 = static_cast<float>(s) / static_cast<float>(kArcSegs);
                const float u1 = static_cast<float>(s + 1) / static_cast<float>(kArcSegs);
                const float a0 = glm::mix(-halfAngle, halfAngle, u0);
                const float a1 = glm::mix(-halfAngle, halfAngle, u1);
                const glm::vec3 r0 = std::cos(a0) * dir + std::sin(a0) * right;
                const glm::vec3 r1 = std::cos(a1) * dir + std::sin(a1) * right;
                const float e0 = std::sin(u0 * kPi);
                const float e1 = std::sin(u1 * kPi);
                m_vfx.QueueBladeStrip(
                    event.startPos + r0 * std::max(0.15F, radius - thickness * e0),
                    event.startPos + r0 * radius,
                    event.startPos + r1 * std::max(0.15F, radius - thickness * e1),
                    event.startPos + r1 * radius,
                    glm::vec4{glm::mix(colTrail, colLead, e0), 0.92F * fade * (0.25F + 0.75F * e0)},
                    glm::vec4{glm::mix(colTrail, colLead, e1), 0.92F * fade * (0.25F + 0.75F * e1)});
            }
        } else if (event.kind == td::CombatVfxKind::GuardSwordWave) {
            // #03 Guard traveling solid crescent sword-wave across the 3x3 strike corridor.
            const glm::vec3 dir = glm::length(event.normal) > 1e-4F ? glm::normalize(event.normal) : glm::vec3{0, 0, 1};
            const glm::vec3 right{-dir.z, 0.0F, dir.x};
            const glm::vec3 center = glm::mix(event.startPos, event.endPos, glm::smoothstep(0.0F, 1.0F, age));
            const float halfSpan = 0.88F + 0.20F * age;
            const float curveDepth = 0.42F;
            const float bladeThickness = glm::mix(0.32F, 0.14F, age);
            constexpr int kWaveSegs = 7;
            for (int s = 0; s < kWaveSegs; ++s) {
                const float u0 = static_cast<float>(s) / static_cast<float>(kWaveSegs);
                const float u1 = static_cast<float>(s + 1) / static_cast<float>(kWaveSegs);
                const float x0 = (u0 - 0.5F) * 2.0F;
                const float x1 = (u1 - 0.5F) * 2.0F;
                const float env0 = std::max(0.0F, 1.0F - x0 * x0);
                const float env1 = std::max(0.0F, 1.0F - x1 * x1);
                const glm::vec3 tip0 = center + right * (x0 * halfSpan) + dir * (curveDepth * env0);
                const glm::vec3 tip1 = center + right * (x1 * halfSpan) + dir * (curveDepth * env1);
                const glm::vec3 base0 = tip0 - dir * (bladeThickness * (0.25F + 0.75F * env0));
                const glm::vec3 base1 = tip1 - dir * (bladeThickness * (0.25F + 0.75F * env1));
                const glm::vec4 c0{glm::mix(glm::vec3{1.95F, 0.40F, 0.08F}, glm::vec3{2.45F, 1.55F, 0.48F}, env0),
                                   0.94F * fade * (0.20F + 0.80F * env0)};
                const glm::vec4 c1{glm::mix(glm::vec3{1.95F, 0.40F, 0.08F}, glm::vec3{2.45F, 1.55F, 0.48F}, env1),
                                   0.94F * fade * (0.20F + 0.80F * env1)};
                m_vfx.QueueBladeStrip(base0, tip0, base1, tip1, c0, c1);
            }
        } else if (event.kind == td::CombatVfxKind::DefenderRecall) {
            // #04 Defender spatial recall: crisp jade-platinum vertical pillars + parabolic connecting warp arc.
            const glm::vec3 p0 = event.startPos + glm::vec3{0.0F, 0.36F, 0.0F};
            const glm::vec3 p1 = event.endPos + glm::vec3{0.0F, 0.36F, 0.0F};
            const float dist = glm::distance(p0, p1);
            const float archLift = 0.55F + std::min(dist * 0.16F, 0.75F);
            const glm::vec3 mid = (p0 + p1) * 0.5F + glm::vec3{0.0F, archLift, 0.0F};
            const glm::vec3 jade{0.28F, 0.96F, 0.88F};
            const glm::vec3 platinum{0.92F, 0.99F, 1.00F};
            // Vertical warp beacons at departure and arrival points.
            const float pillarH = 0.88F * fade;
            m_vfx.QueueSocketBeam(event.startPos + glm::vec3{0, 0.04F, 0},
                                  event.startPos + glm::vec3{0, 0.04F + pillarH, 0}, eye, 0.036F * fade,
                                  glm::vec4{jade, 0.88F * fade}, glm::vec4{platinum, 0.15F * fade}, true);
            m_vfx.QueueSocketBeam(event.endPos + glm::vec3{0, 0.04F, 0},
                                  event.endPos + glm::vec3{0, 0.04F + pillarH * 1.15F, 0}, eye, 0.042F * fade,
                                  glm::vec4{platinum, 0.94F * fade}, glm::vec4{jade, 0.18F * fade}, true);
            // Parabolic connecting arc with traveling head pulse from start -> end.
            constexpr int kArcSegs = 10;
            const float head = glm::smoothstep(0.0F, 0.78F, age);
            glm::vec3 prevPt = p0;
            for (int s = 1; s <= kArcSegs; ++s) {
                const float u0 = static_cast<float>(s - 1) / static_cast<float>(kArcSegs);
                const float u1 = static_cast<float>(s) / static_cast<float>(kArcSegs);
                const float inv = 1.0F - u1;
                const glm::vec3 pt = inv * inv * p0 + 2.0F * inv * u1 * mid + u1 * u1 * p1;
                const float pulse0 = 0.45F + 0.55F * std::exp(-14.0F * (u0 - head) * (u0 - head));
                const float pulse1 = 0.45F + 0.55F * std::exp(-14.0F * (u1 - head) * (u1 - head));
                const glm::vec3 col0 = glm::mix(jade, platinum, pulse0);
                const glm::vec3 col1 = glm::mix(jade, platinum, pulse1);
                m_vfx.QueueSocketBeam(prevPt, pt, eye, (0.022F + 0.022F * pulse1) * (0.35F + 0.65F * fade),
                                      glm::vec4{col0 * 1.15F, 0.92F * fade},
                                      glm::vec4{col1 * 1.15F, 0.92F * fade}, true);
                prevPt = pt;
            }
        } else if (event.kind == td::CombatVfxKind::VanguardSlamWave) {
            // #05 Vanguard 18f leaping steed slam shockwave arc from Socket_VFX_Impact.
            glm::vec3 impactPos = event.startPos + glm::vec3{0.0F, 0.14F, 0.0F};
            if (const auto vis = m_m1TowerVisuals.find(event.sourceId); vis != m_m1TowerVisuals.end()) {
                const auto src = std::find_if(game.Towers().begin(), game.Towers().end(),
                    [&event](const auto& t) { return t.m1Combat && t.combat.id == event.sourceId; });
                if (src != game.Towers().end()) {
                    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Vanguard)) {
                        impactPos = WorldSocket(PlacedTowerFrame(game, *src, beat),
                                                vis->second.world, item->sockets.impact).value_or(impactPos);
                    }
                }
            }
            const glm::vec3 dir = glm::length(glm::vec2{event.normal.x, event.normal.z}) > 1e-4F
                ? glm::normalize(glm::vec3{event.normal.x, 0.0F, event.normal.z}) : glm::vec3{0, 0, 1};
            const glm::vec3 right{-dir.z, 0.0F, dir.x};
            const float radius = glm::mix(0.32F, 1.18F, glm::smoothstep(0.0F, 0.82F, age));
            const float thickness = glm::mix(0.22F, 0.07F, age);
            constexpr int kSegs = 6;
            for (int s = 0; s < kSegs; ++s) {
                const float u0 = static_cast<float>(s) / static_cast<float>(kSegs);
                const float u1 = static_cast<float>(s + 1) / static_cast<float>(kSegs);
                const float a0 = glm::mix(-1.10F, 1.10F, u0);
                const float a1 = glm::mix(-1.10F, 1.10F, u1);
                const glm::vec3 r0 = std::cos(a0) * dir + std::sin(a0) * right;
                const glm::vec3 r1 = std::cos(a1) * dir + std::sin(a1) * right;
                const float e0 = std::sin(u0 * kPi);
                const float e1 = std::sin(u1 * kPi);
                m_vfx.QueueBladeStrip(
                    impactPos + r0 * std::max(0.10F, radius - thickness * e0),
                    impactPos + r0 * radius,
                    impactPos + r1 * std::max(0.10F, radius - thickness * e1),
                    impactPos + r1 * radius,
                    {0.28F, 0.90F, 1.65F, 0.88F * fade * (0.30F + 0.70F * e0)},
                    {0.62F, 0.96F, 1.85F, 0.88F * fade * (0.30F + 0.70F * e1)});
            }
        } else if (event.kind == td::CombatVfxKind::VanguardSkillCall) {
            // #05 Vanguard 24f golden tower-top flare & +3 cost radiance column.
            const glm::vec3 basePos = event.startPos + glm::vec3{0.0F, 0.08F, 0.0F};
            const glm::vec3 topPos = event.endPos + glm::vec3{0.0F, 0.35F * age, 0.0F};
            m_vfx.QueueSocketBeam(basePos, topPos, eye, 0.052F * (0.35F + 0.65F * fade),
                                  {1.05F, 0.72F, 0.14F, 0.92F * fade},
                                  {1.45F, 1.24F, 0.56F, 0.25F * fade}, true);
            const float flareR = 0.26F + 0.36F * glm::smoothstep(0.0F, 0.65F, age);
            for (int k = 0; k < 4; ++k) {
                const float ang = static_cast<float>(k) * 1.5708F + age * 1.2F;
                const glm::vec3 spoke{std::cos(ang) * flareR, 0.12F * (1.0F - age), std::sin(ang) * flareR};
                m_vfx.QueueSocketBeam(topPos - spoke * 0.25F, topPos + spoke, eye, 0.022F * fade,
                                      {1.40F, 1.12F, 0.42F, 0.94F * fade},
                                      {1.00F, 0.66F, 0.14F, 0.0F}, true);
            }
        } else if (event.kind == td::CombatVfxKind::SupporterAttackRipple) {
            // #07 Supporter 14f bell-chime energy thread from Socket_VFX_Aura to target.
            glm::vec3 from = event.startPos + glm::vec3{0.0F, 0.82F, 0.0F};
            if (const auto vis = m_m1TowerVisuals.find(event.sourceId); vis != m_m1TowerVisuals.end()) {
                const auto src = std::find_if(game.Towers().begin(), game.Towers().end(),
                    [&event](const auto& t) { return t.m1Combat && t.combat.id == event.sourceId; });
                if (src != game.Towers().end()) {
                    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Supporter)) {
                        from = WorldSocket(PlacedTowerFrame(game, *src, beat),
                                           vis->second.world, item->sockets.aura).value_or(from);
                    }
                }
            }
            const glm::vec3 col = variant ? glm::vec3{1.32F, 0.88F, 0.24F} : glm::vec3{0.82F, 0.36F, 1.38F};
            const glm::vec3 to = event.endPos + glm::vec3{0.0F, 0.42F, 0.0F};
            m_vfx.QueueSocketBeam(from, to, eye, 0.026F * (0.35F + 0.65F * fade),
                                  glm::vec4{col, 0.88F * fade},
                                  glm::vec4{glm::mix(col, glm::vec3{0.42F, 0.92F, 1.25F}, 0.45F), 0.72F * fade}, true);
        } else if (event.kind == td::CombatVfxKind::SpecialistWindWave) {
            // #08 Specialist 8f normal & 10f 3x3 skill directional push/pull wind pressure waves & airflow streaks.
            const glm::vec3 dir = glm::length(glm::vec2{event.normal.x, event.normal.z}) > 1e-4F
                ? glm::normalize(glm::vec3{event.normal.x, 0.0F, event.normal.z}) : glm::vec3{0, 0, 1};
            const glm::vec3 right{-dir.z, 0.0F, dir.x};
            glm::vec3 muzzlePos = event.startPos + glm::vec3{0.0F, 0.56F, 0.0F};
            glm::vec3 leftTip = muzzlePos - right * 0.28F;
            glm::vec3 rightTip = muzzlePos + right * 0.28F;
            if (const auto vis = m_m1TowerVisuals.find(event.sourceId); vis != m_m1TowerVisuals.end()) {
                const auto src = std::find_if(game.Towers().begin(), game.Towers().end(),
                    [&event](const auto& t) { return t.m1Combat && t.combat.id == event.sourceId; });
                if (src != game.Towers().end()) {
                    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Specialist)) {
                        const glm::mat4 root = PlacedTowerFrame(game, *src, beat);
                        muzzlePos = WorldSocket(root, vis->second.world, item->sockets.muzzle).value_or(muzzlePos);
                        leftTip = WorldSocket(root, vis->second.world, item->sockets.sideBladeL).value_or(leftTip);
                        rightTip = WorldSocket(root, vis->second.world, item->sockets.sideBladeR).value_or(rightTip);
                    }
                }
            }
            const float progress = glm::smoothstep(0.0F, 1.0F, age);
            if (!variant) {
                // Push: sweeping cyan pressure wave blade + directional airflow streaks.
                const float reach = skill ? 2.15F : 1.38F;
                const glm::vec3 waveCenter = muzzlePos + dir * (0.28F + reach * progress);
                const float halfSpan = (skill ? 1.38F : 0.78F) * (0.72F + 0.36F * progress);
                const float bladeThick = glm::mix(skill ? 0.34F : 0.24F, 0.08F, age);
                constexpr int kWaveSegs = 6;
                for (int s = 0; s < kWaveSegs; ++s) {
                    const float u0 = static_cast<float>(s) / static_cast<float>(kWaveSegs);
                    const float u1 = static_cast<float>(s + 1) / static_cast<float>(kWaveSegs);
                    const float x0 = (u0 - 0.5F) * 2.0F;
                    const float x1 = (u1 - 0.5F) * 2.0F;
                    const float e0 = std::max(0.0F, 1.0F - x0 * x0);
                    const float e1 = std::max(0.0F, 1.0F - x1 * x1);
                    const glm::vec3 tip0 = waveCenter + right * (x0 * halfSpan) + dir * (0.34F * e0);
                    const glm::vec3 tip1 = waveCenter + right * (x1 * halfSpan) + dir * (0.34F * e1);
                    m_vfx.QueueBladeStrip(
                        tip0 - dir * (bladeThick * (0.25F + 0.75F * e0)), tip0,
                        tip1 - dir * (bladeThick * (0.25F + 0.75F * e1)), tip1,
                        {0.22F, 0.92F, 1.55F, 0.86F * fade * (0.25F + 0.75F * e0)},
                        {0.58F, 0.98F, 1.75F, 0.86F * fade * (0.25F + 0.75F * e1)});
                }
                const std::array<glm::vec3, 3> origins{leftTip, muzzlePos, rightTip};
                for (std::size_t k = 0; k < origins.size(); ++k) {
                    const float lane = static_cast<float>(k) - 1.0F;
                    const glm::vec3 p0 = origins[k] + dir * (reach * std::max(0.0F, progress - 0.35F));
                    const glm::vec3 p1 = origins[k] + dir * (reach * std::min(1.0F, progress + 0.25F)) +
                                         right * (lane * (skill ? 0.52F : 0.22F) * progress);
                    m_vfx.QueueSocketBeam(p0, p1, eye, (skill ? 0.030F : 0.022F) * fade,
                                          {0.18F, 0.88F, 1.45F, 0.88F * fade},
                                          {0.74F, 0.98F, 1.65F, 0.12F * fade}, true);
                }
            } else {
                // Pull: converging astral-violet inward airflow streams & swirling gather vortex toward anchor cell.
                const glm::vec3 anchorCenter = event.endPos + glm::vec3{0.0F, 0.38F, 0.0F};
                const int streamCount = skill ? 6 : 3;
                const float outerR = skill ? 1.75F : 1.18F;
                for (int k = 0; k < streamCount; ++k) {
                    const float baseAng = skill
                        ? (static_cast<float>(k) * (2.0F * kPi / 6.0F) + age * 1.4F)
                        : (std::atan2(dir.x, dir.z) + (static_cast<float>(k) - 1.0F) * 0.62F);
                    const glm::vec3 radial{std::sin(baseAng), 0.0F, std::cos(baseAng)};
                    const glm::vec3 tangent{radial.z, 0.0F, -radial.x};
                    const float rOuter = glm::mix(outerR, 0.18F, progress);
                    const float rInner = glm::mix(outerR * 0.42F, 0.06F, progress);
                    const glm::vec3 p0 = anchorCenter + radial * rOuter + tangent * (0.28F * (1.0F - progress)) +
                                         glm::vec3{0.0F, 0.14F * (1.0F - progress), 0.0F};
                    const glm::vec3 p1 = anchorCenter + radial * rInner;
                    m_vfx.QueueSocketBeam(p0, p1, eye, (skill ? 0.032F : 0.024F) * fade,
                                          {0.72F, 0.42F, 1.55F, 0.90F * fade},
                                          {0.34F, 0.92F, 1.50F, 0.25F * fade}, true);
                }
            }
        } else if (event.kind == td::CombatVfxKind::SpecialistWallSlam) {
            // 2B-2 high-contrast wall slam arc + wall impact sparks for bright clear_daylight legibility.
            const glm::vec3 normal = glm::length(event.normal) > 1e-4F ? glm::normalize(event.normal) : glm::vec3{0, 0, 1};
            const glm::vec3 side{-normal.z, 0.0F, normal.x};
            const glm::vec3 center = event.startPos + normal * 0.038F;
            const float radius = 0.18F + 0.56F * glm::smoothstep(0.0F, 0.85F, age);
            constexpr int kSegs = 6;
            glm::vec3 prevPt = center - side * radius;
            for (int s = 1; s <= kSegs; ++s) {
                const float u = static_cast<float>(s) / static_cast<float>(kSegs);
                const float ang = glm::mix(-1.42F, 1.42F, u);
                const glm::vec3 pt = center + side * (std::sin(ang) * radius) +
                                     glm::vec3{0.0F, std::cos(ang) * radius * 0.82F, 0.0F};
                // Outer dark-backed deep-cyan rim + bright amber-red/white inner flash.
                m_vfx.QueueSocketBeam(prevPt, pt, eye, 0.034F * (0.40F + 0.60F * fade),
                                      {0.08F, 0.54F, 0.88F, 0.96F * fade},
                                      {1.38F, 0.44F, 0.14F, 0.96F * fade}, true);
                prevPt = pt;
            }
            for (int k = 0; k < 4; ++k) {
                const float ang = glm::mix(-1.1F, 1.1F, static_cast<float>(k) / 3.0F);
                const glm::vec3 ray = side * std::sin(ang) + glm::vec3{0.0F, std::cos(ang), 0.0F} + normal * 0.35F;
                m_vfx.QueueSocketBeam(center + ray * (0.10F + 0.25F * age),
                                      center + ray * (0.34F + 0.52F * age), eye, 0.018F * fade,
                                      {1.55F, 0.92F, 0.42F, 0.95F * fade},
                                      {1.35F, 0.32F, 0.10F, 0.0F}, true);
            }
        } else if (event.kind == td::CombatVfxKind::EnemyRangedShot) {
            // B4 sniper bolt / E3 heavy crimson-gold spear streak.
            const float head = glm::smoothstep(0.0F, 0.62F, age);
            const float tail = glm::smoothstep(0.18F, 0.95F, age);
            const glm::vec3 p0 = glm::mix(event.startPos, event.endPos, tail);
            const glm::vec3 p1 = glm::mix(event.startPos, event.endPos, head);
            const float w = (variant ? 0.038F : 0.024F) * (0.35F + 0.65F * fade);
            const glm::vec4 c0 = variant ? glm::vec4{1.45F, 0.22F, 0.14F, 0.92F * fade}
                                         : glm::vec4{1.35F, 0.48F, 0.16F, 0.88F * fade};
            const glm::vec4 c1 = variant ? glm::vec4{1.75F, 0.86F, 0.32F, 0.96F * fade}
                                         : glm::vec4{1.65F, 0.82F, 0.36F, 0.92F * fade};
            m_vfx.QueueSocketBeam(p0, p1, eye, w, c0, c1, true);
        } else if (event.kind == td::CombatVfxKind::EnemyOpeningStrike) {
            // E4 ambush opening strike: razor X-slash crimson-gold cross at target tower.
            const glm::vec3 c = event.endPos + glm::vec3{0.0F, 0.56F, 0.0F};
            const float span = 0.22F + 0.44F * glm::smoothstep(0.0F, 0.65F, age);
            const glm::vec3 diagA{span, span * 0.65F, span * 0.45F};
            const glm::vec3 diagB{-span, span * 0.65F, span * 0.45F};
            m_vfx.QueueSocketBeam(c - diagA, c + diagA, eye, 0.036F * fade,
                                  {1.45F, 0.14F, 0.38F, 0.96F * fade}, {1.80F, 0.86F, 0.32F, 0.96F * fade}, true);
            m_vfx.QueueSocketBeam(c - diagB, c + diagB, eye, 0.036F * fade,
                                  {1.80F, 0.86F, 0.32F, 0.96F * fade}, {1.45F, 0.14F, 0.38F, 0.96F * fade}, true);
        } else if (event.kind == td::CombatVfxKind::EnemyExecuteStrike) {
            // E5 judgment execution: towering crimson-white beam + locking strike tether.
            const glm::vec3 dst = event.endPos + glm::vec3{0.0F, 0.06F, 0.0F};
            const float pillarW = glm::mix(0.085F, 0.022F, age);
            m_vfx.QueueSocketBeam(dst, dst + glm::vec3{0.0F, 3.6F, 0.0F}, eye, pillarW,
                                  {1.65F, 0.14F, 0.38F, 0.98F * fade}, {1.85F, 0.86F, 0.92F, 0.28F * fade}, true);
            m_vfx.QueueSocketBeam(event.startPos + glm::vec3{0.0F, 0.62F, 0.0F}, dst + glm::vec3{0.0F, 0.62F, 0.0F},
                                  eye, 0.032F * fade, {1.50F, 0.16F, 0.44F, 0.92F * fade},
                                  {1.85F, 0.72F, 0.80F, 0.92F * fade}, true);
        } else if (event.kind == td::CombatVfxKind::EnemyMeleeSplash) {
            // E7 orthogonal melee splash: 4 blazing amber-crimson ground cross arms.
            const glm::vec3 c = event.startPos + glm::vec3{0.0F, 0.14F, 0.0F};
            const float reach = glm::mix(0.28F, 1.18F, glm::smoothstep(0.0F, 0.78F, age));
            for (const glm::vec3 arm : {glm::vec3{1, 0, 0}, glm::vec3{-1, 0, 0},
                                        glm::vec3{0, 0, 1}, glm::vec3{0, 0, -1}}) {
                m_vfx.QueueSocketBeam(c + arm * 0.18F, c + arm * reach, eye, 0.042F * fade,
                                      {1.55F, 0.52F, 0.12F, 0.94F * fade},
                                      {1.85F, 0.88F, 0.32F, 0.20F * fade}, true);
            }
        } else if (event.kind == td::CombatVfxKind::EnemyDeflectTrigger) {
            // E11 3D deflection: crisp directional golden-cyan hex facet & ricochet streak facing incoming shot.
            const glm::vec3 n = glm::length(event.normal) > 1.0e-4F ? glm::normalize(event.normal) : glm::vec3{0, 0, 1};
            const glm::vec3 side = glm::length(glm::vec2{n.x, n.z}) > 1.0e-4F
                ? glm::normalize(glm::vec3{-n.z, 0.0F, n.x}) : glm::vec3{1, 0, 0};
            const glm::vec3 up = glm::normalize(glm::cross(side, n));
            const glm::vec3 center = event.startPos + glm::vec3{0.0F, 0.46F, 0.0F} + n * 0.30F;
            const float r = 0.24F + 0.16F * glm::smoothstep(0.0F, 0.75F, age);
            for (int k = 0; k < 6; ++k) {
                const float a0 = static_cast<float>(k) * (kPi / 3.0F);
                const float a1 = static_cast<float>(k + 1) * (kPi / 3.0F);
                const glm::vec3 p0 = center + (side * std::cos(a0) + up * std::sin(a0)) * r;
                const glm::vec3 p1 = center + (side * std::cos(a1) + up * std::sin(a1)) * r;
                m_vfx.QueueSocketBeam(p0, p1, eye, 0.022F * fade,
                                      {1.55F, 0.96F, 0.24F, 0.96F * fade},
                                      {0.34F, 0.94F, 1.45F, 0.96F * fade}, true);
            }
            // Ricochet deflection streak bouncing off the barrier.
            const glm::vec3 bounce = glm::normalize(n * 0.55F + side * 0.65F + up * 0.45F);
            m_vfx.QueueSocketBeam(center, center + bounce * (0.35F + 0.55F * age), eye, 0.024F * fade,
                                  {1.70F, 0.95F, 0.34F, 0.95F * fade}, {0.36F, 0.95F, 1.45F, 0.0F}, true);
        } else if (event.kind == td::CombatVfxKind::ObstacleBreak) {
            // Directional rock/pillar smash kinetic streaks along collapse/breach vector.
            const glm::vec3 dir = glm::length(glm::vec2{event.normal.x, event.normal.z}) > 1.0e-4F
                ? glm::normalize(glm::vec3{event.normal.x, 0.0F, event.normal.z}) : glm::vec3{0, 0, 1};
            const glm::vec3 right{-dir.z, 0.0F, dir.x};
            const glm::vec3 origin = event.startPos + glm::vec3{0.0F, 0.34F, 0.0F};
            const float spread = glm::smoothstep(0.0F, 0.85F, age);
            for (int k = -2; k <= 2; ++k) {
                const float lat = static_cast<float>(k) * 0.24F;
                const glm::vec3 ray = glm::normalize(dir + right * lat + glm::vec3{0.0F, 0.35F + 0.12F * std::abs(lat), 0.0F});
                m_vfx.QueueSocketBeam(origin + ray * (0.14F + 0.55F * spread),
                                      origin + ray * (0.48F + 1.15F * spread), eye, 0.026F * fade,
                                      {1.55F, 0.72F, 0.22F, 0.92F * fade},
                                      {0.78F, 0.64F, 0.48F, 0.0F}, true);
            }
        }
    }

    // Phase 2D-2 persistent high-contrast enemy & obstacle socket beams (strictly AnimationTime-bound).
    for (const auto& enemy : game.Enemies()) {
        if (enemy.health <= 0 || enemy.inStasis) continue;
        const glm::vec3 pos = game.EnemyDisplayPosition(enemy);
        const float scale = enemy.visualScale;
        // 1. B6 Airdrop twin contrail streaks during descent.
        if (enemy.IsAirdropping()) {
            const float trailLen = 0.95F;
            const glm::vec3 side{0.16F * scale, 0.0F, 0.0F};
            m_vfx.QueueSocketBeam(pos + side, pos + side + glm::vec3{0.0F, trailLen, 0.0F}, eye, 0.026F,
                                  {1.55F, 0.74F, 0.22F, 0.92F}, {1.00F, 0.36F, 0.10F, 0.0F}, true);
            m_vfx.QueueSocketBeam(pos - side, pos - side + glm::vec3{0.0F, trailLen, 0.0F}, eye, 0.026F,
                                  {1.55F, 0.74F, 0.22F, 0.92F}, {1.00F, 0.36F, 0.10F, 0.0F}, true);
            continue;
        }
        // 2. Blocked enemy tactical lock tether to blocking ground tower.
        if (enemy.blockedBy) {
            const glm::vec3 towerPos = game.TowerBase(*enemy.blockedBy) + glm::vec3{0.0F, 0.07F, 0.0F};
            const glm::vec3 enemyFoot = pos + glm::vec3{0.0F, 0.07F, 0.0F};
            if (glm::distance(towerPos, enemyFoot) > 0.06F) {
                const float pulse = 0.72F + 0.28F * std::sin(now * 6.0F + static_cast<float>(enemy.id));
                m_vfx.QueueSocketBeam(enemyFoot, towerPos, eye, 0.020F,
                                      {1.10F * pulse, 0.68F * pulse, 0.18F, 0.84F},
                                      {0.26F, 0.86F, 1.15F, 0.84F}, true);
            }
        }
        // 3. E5 Execute live lock-on laser & target reticle cross-beams.
        if (enemy.executeTargetCell) {
            const float progress = enemy.executeChargeSeconds > 1.0e-4F
                ? std::clamp(enemy.executeChargeElapsed / enemy.executeChargeSeconds, 0.0F, 1.0F) : 1.0F;
            const glm::vec3 src = pos + glm::vec3{0.0F, 0.66F * scale, 0.0F};
            const glm::vec3 dst = game.TowerBase(*enemy.executeTargetCell) + glm::vec3{0.0F, 0.68F, 0.0F};
            const float flicker = 0.78F + 0.22F * std::sin(now * (10.0F + 18.0F * progress));
            const float width = glm::mix(0.018F, 0.044F, progress);
            m_vfx.QueueSocketBeam(src, dst, eye, width,
                                  {1.55F * flicker, 0.14F, 0.42F, 0.92F},
                                  {1.85F * flicker, 0.34F + 0.56F * progress, 0.58F + 0.36F * progress, 0.96F}, true);
            // Converging vertical lock spire over E5.
            const float spireH = 0.55F + 0.95F * progress;
            m_vfx.QueueSocketBeam(src, src + glm::vec3{0.0F, spireH, 0.0F}, eye, 0.022F + 0.020F * progress,
                                  {1.65F, 0.18F, 0.44F, 0.94F}, {1.85F, 0.86F, 0.92F, 0.18F}, true);
        }
        // 4. E11 Totem active vertical beacon spire & crisp thin tactical perimeter ring (suppressed if silenced).
        if (enemy.totemAura != TotemAuraKind::None && !enemy.silenced &&
            enemy.ActiveWaveTime(game.WaveClock()) >= static_cast<double>(enemy.abilityActivationTime)) {
            const glm::vec3 col = enemy.totemAura == TotemAuraKind::Haste
                ? glm::vec3{0.24F, 1.35F, 0.52F}
                : (enemy.totemAura == TotemAuraKind::Stealth
                    ? glm::vec3{0.62F, 0.30F, 1.48F}
                    : glm::vec3{1.45F, 1.04F, 0.24F});
            const glm::vec3 topCol = enemy.totemAura == TotemAuraKind::Deflect
                ? glm::vec3{0.34F, 1.18F, 1.55F} : col * 1.15F;
            const float pulse = 0.85F + 0.15F * std::sin(now * 4.2F + static_cast<float>(enemy.id));
            const glm::vec3 base = pos + glm::vec3{0.0F, 0.14F, 0.0F};
            m_vfx.QueueSocketBeam(base, base + glm::vec3{0.0F, 1.45F * scale * pulse, 0.0F}, eye, 0.030F,
                                  glm::vec4{col, 0.92F}, glm::vec4{topCol, 0.22F}, true);
            if (enemy.auraRadius > 0.0F) {
                constexpr int kPerimSegs = 24;
                const float r = enemy.auraRadius;
                const float yPerim = pos.y + 0.06F;
                const float spin = now * 0.32F;
                for (int s = 0; s < kPerimSegs; ++s) {
                    const float a0 = spin + static_cast<float>(s) * (2.0F * kPi / static_cast<float>(kPerimSegs));
                    const float a1 = spin + static_cast<float>(s + 1) * (2.0F * kPi / static_cast<float>(kPerimSegs));
                    const glm::vec3 p0{pos.x + std::cos(a0) * r, yPerim, pos.z + std::sin(a0) * r};
                    const glm::vec3 p1{pos.x + std::cos(a1) * r, yPerim, pos.z + std::sin(a1) * r};
                    const glm::vec4 cA{col, 0.78F * pulse};
                    const glm::vec4 cB{topCol, 0.78F * pulse};
                    m_vfx.QueueSocketBeam(p0, p1, eye, 0.022F, cA, cB, true);
                }
            }
        }
        // 4B. E1_Explode crisp thin blast-radius warning perimeter (constant slim width regardless of radius).
        if (enemy.deathrattle == DeathrattleKind::Explode && !enemy.silenced) {
            const float hpFrac = static_cast<float>(enemy.health) / static_cast<float>(std::max(1, enemy.MaxHealth()));
            const float urgency = 1.0F - hpFrac;
            const float fastPulse = 0.65F + 0.35F * std::sin(now * (5.5F + 9.0F * urgency));
            const float r = std::clamp(enemy.explodeRadius, 0.6F, 3.2F);
            const float yWarn = pos.y + 0.055F;
            constexpr int kWarnSegs = 18;
            const float spin = -now * 0.55F;
            for (int s = 0; s < kWarnSegs; ++s) {
                if ((s & 1) && urgency < 0.35F) continue; // Dashed when healthy, solid when low HP!
                const float a0 = spin + static_cast<float>(s) * (2.0F * kPi / static_cast<float>(kWarnSegs));
                const float a1 = spin + (static_cast<float>(s) + 0.78F) * (2.0F * kPi / static_cast<float>(kWarnSegs));
                const glm::vec3 p0{pos.x + std::cos(a0) * r, yWarn, pos.z + std::sin(a0) * r};
                const glm::vec3 p1{pos.x + std::cos(a1) * r, yWarn, pos.z + std::sin(a1) * r};
                const float alpha = (0.48F + 0.44F * urgency) * fastPulse;
                m_vfx.QueueSocketBeam(p0, p1, eye, 0.020F + 0.010F * urgency,
                                      {1.45F, 0.34F, 0.08F, alpha}, {1.75F, 0.68F, 0.16F, alpha}, true);
            }
        }
    }

    // 5. Damaged BreachableRock & Pillar exterior glowing amber-orange fracture cracks (tightly hugging surface).
    const auto drawCracks = [&](glm::vec3 center, float radiusBottom, float radiusTop, float height, float damageFrac, int seed) {
        if (damageFrac <= 0.01F) return;
        const int crackCount = damageFrac >= 0.65F ? 6 : (damageFrac >= 0.30F ? 4 : 2);
        const float pulse = 0.80F + 0.20F * std::sin(now * (damageFrac >= 0.65F ? 8.5F : 4.0F) + static_cast<float>(seed));
        const glm::vec4 colA{1.45F * pulse, 0.42F * pulse, 0.08F, 0.94F};
        const glm::vec4 colB{1.85F * pulse, 0.88F * pulse, 0.28F, 0.96F};
        const float width = damageFrac >= 0.65F ? 0.026F : 0.018F;
        for (int c = 0; c < crackCount; ++c) {
            const float ang0 = static_cast<float>(c) * (2.0F * kPi / static_cast<float>(crackCount)) +
                               static_cast<float>(seed % 11) * 0.45F;
            const float angMid = ang0 + ((c & 1) ? 0.30F : -0.30F);
            const float angTop = angMid + ((c & 1) ? -0.18F : 0.18F);
            const float f0 = 0.12F + 0.08F * static_cast<float>(c % 2);
            const float f1 = 0.46F + 0.08F * static_cast<float>((c + 1) % 2);
            const float f2 = 0.80F - 0.06F * static_cast<float>(c % 2);
            const float r0 = glm::mix(radiusBottom, radiusTop, f0);
            const float r1 = glm::mix(radiusBottom, radiusTop, f1);
            const float r2 = glm::mix(radiusBottom, radiusTop, f2);
            const glm::vec3 p0 = center + glm::vec3{std::cos(ang0) * r0, height * f0, std::sin(ang0) * r0};
            const glm::vec3 p1 = center + glm::vec3{std::cos(angMid) * r1, height * f1, std::sin(angMid) * r1};
            const glm::vec3 p2 = center + glm::vec3{std::cos(angTop) * r2, height * f2, std::sin(angTop) * r2};
            m_vfx.QueueSocketBeam(p0, p1, eye, width, colA, colB, true);
            m_vfx.QueueSocketBeam(p1, p2, eye, width * 0.85F, colB, colA, true);
        }
    };
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health <= 0 || rock.maxHealth <= 0) continue;
        const float dmg = 1.0F - static_cast<float>(rock.health) / static_cast<float>(rock.maxHealth);
        if (dmg > 0.01F) {
            const glm::vec3 c = game.Grid().CellCenter(rock.cell) + ObstacleMicroShake(rock.cell, now);
            drawCracks(c, 0.39F, 0.21F, 0.64F, dmg, rock.cell.x * 13 + rock.cell.z * 29);
        }
    }
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed || pillar.fallStep) continue;
        const float dmg = 1.0F - static_cast<float>(pillar.health) / static_cast<float>(Game::kPillarHealth);
        if (dmg > 0.01F) {
            const glm::vec3 c = game.Grid().CellCenter(pillar.cell) + ObstacleMicroShake(pillar.cell, now);
            drawCracks(c, 0.20F, 0.19F, Game::kPillarHeight * 0.88F, dmg,
                       pillar.cell.x * 17 + pillar.cell.z * 31);
        }
    }
}

void SceneRenderer::SnapshotVisuals::OnResetHistory() {
    m_goldenTileSnaps.clear();
    m_steedSnaps.clear();
    m_droneSnaps.clear();
    droneRoots.clear();
    dronePrevRoots.clear();
    steedRoots.clear();
    steedPrevRoots.clear();
    motionCache.Reset();
    arrows.clear();
    previousArrows.clear();
    dronesDeployed = false;
}

void SceneRenderer::SnapshotVisuals::OnLevelRebuilt(const Game& game) {
    Reserve(game.Grid());
}

void SceneRenderer::SnapshotVisuals::Reserve(const MapGrid& grid) {
    const auto cells = static_cast<std::size_t>(grid.CellsX()) * grid.CellsZ();
    m_goldenTileSnaps.reserve(cells * 2);
    m_steedSnaps.reserve(cells * 5);
    m_droneSnaps.reserve(cells * 3);
    droneRoots.reserve(cells * 3);
    dronePrevRoots.reserve(cells * 3);
    const std::size_t maxSteedPoses = std::min<std::size_t>(cells * 5, 256);
    steedRoots.reserve(maxSteedPoses);
    steedPrevRoots.reserve(maxSteedPoses);
    motionCache.Reserve(cells * 8 + maxSteedPoses);
    droneWorld.resize(cells * 3 * droneScratch.size());
    steedWorld.resize(maxSteedPoses * steedScratch.size());
    // Several volleys per cell, plus one visual-only piercing trace per sniper.
    arrows.reserve(cells * 32);
    previousArrows.reserve(cells * 32);
}

void SceneRenderer::PrepareSnapshotVisuals(const Game& game, const BeatFrame& beat) {
    auto& visual = m_snapshotVisuals;
    visual.motionCache.BeginFrame();
    game.CollectGoldenTileSnapshots(visual.m_goldenTileSnaps);
    game.CollectPhantomSteedSnapshots(visual.m_steedSnaps);
    game.CollectCasterDroneSnapshots(visual.m_droneSnaps);
    visual.droneRoots.assign(visual.m_droneSnaps.size(), glm::mat4{1.0F});
    visual.dronePrevRoots.assign(visual.m_droneSnaps.size(), glm::mat4{1.0F});
    visual.dronesDeployed = false;
    if (const auto* item = m_gallery.FindDroneItem()) {
        const auto* casterItem = m_gallery.FindClassItem(td::TowerClass::Caster);
        const auto stride = visual.droneScratch.size();
        for (std::size_t i = 0; i < visual.m_droneSnaps.size(); ++i) {
            const auto& drone = visual.m_droneSnaps[i];
            if (!drone.deployed || stride == 0) continue;
            glm::vec3 anchorPos = drone.worldPos;
            const auto parent = m_m1TowerVisuals.find(drone.ownerId);
            if (parent != m_m1TowerVisuals.end()) {
                parent->second.deployedDocks |= static_cast<std::uint8_t>(1U << drone.slotIndex);
                // Blend smoothly from the real Socket_Drone_Dock_1..3 world position so undock/dock has zero jump/ghosting.
                if (casterItem && drone.slotIndex < casterItem->sockets.droneDocks.size()) {
                    const auto ownerIt = std::find_if(game.Towers().begin(), game.Towers().end(),
                        [&drone](const auto& t) { return t.m1Combat && t.combat.id == drone.ownerId; });
                    if (ownerIt != game.Towers().end()) {
                        const glm::mat4 ownerRoot = PlacedTowerFrame(game, *ownerIt, beat);
                        if (const auto dockWorld = WorldSocket(ownerRoot, parent->second.world,
                                                               casterItem->sockets.droneDocks[drone.slotIndex])) {
                            anchorPos = glm::mix(*dockWorld, drone.worldPos, drone.flightRatio);
                        }
                    }
                }
            }
            glm::mat4 currRoot = glm::translate(glm::mat4{1.0F}, anchorPos);
            currRoot = glm::rotate(currRoot, drone.yawRad, glm::vec3{0.0F, 1.0F, 0.0F});
            currRoot = glm::rotate(currRoot, drone.pitchRad, glm::vec3{1.0F, 0.0F, 0.0F});
            currRoot = glm::rotate(currRoot, drone.bankRad, glm::vec3{0.0F, 0.0F, 1.0F});
            const std::uint64_t motionKey = (1ULL << 60U) |
                                            (static_cast<std::uint64_t>(drone.ownerId) << 8U) |
                                            static_cast<std::uint64_t>(drone.slotIndex);
            visual.droneRoots[i] = currRoot;
            visual.dronePrevRoots[i] = visual.motionCache.Step(motionKey, currRoot, true);

            const int clip = drone.attacking && item->attackClip >= 0 ? item->attackClip : item->idleClip;
            item->rig.SampleWorld(clip, drone.animTimeSec, clip == item->idleClip,
                                  visual.droneWorld.data() + i * stride, visual.droneScratch);
            visual.dronesDeployed = true;
        }
    }
    // #05 Vanguard phantom steeds: reuse MotionSlotCache for TAA prevModel split + live gallop pose sampling.
    const float steedNow = game.GetEnvironment().AnimationTime();
    const std::size_t steedCount = std::min(visual.m_steedSnaps.size(), visual.steedRoots.capacity());
    visual.steedRoots.assign(steedCount, glm::mat4{1.0F});
    visual.steedPrevRoots.assign(steedCount, glm::mat4{1.0F});
    if (const auto* vanguard = m_gallery.FindClassItem(td::TowerClass::Vanguard)) {
        const auto stride = visual.steedScratch.size();
        const int gallopClip = vanguard->attackClip >= 0 ? vanguard->attackClip : vanguard->idleClip;
        for (std::size_t i = 0; i < steedCount; ++i) {
            const auto& steed = visual.m_steedSnaps[i];
            const float laneOffset = steed.isSkillSteed
                ? (static_cast<float>(steed.horseIndex) - 1.5F) * 0.13F : 0.0F;
            const glm::vec3 rightVec{std::cos(steed.yawRad), 0.0F, -std::sin(steed.yawRad)};
            const float rise = 0.22F + (steed.isSkillSteed ? 0.04F * static_cast<float>(steed.horseIndex % 2) : 0.0F) +
                               0.075F * std::sin(steedNow * 9.0F + 1.57F * static_cast<float>(steed.horseIndex) +
                                                 5.0F * steed.lifeRatio);
            glm::mat4 currRoot = glm::translate(glm::mat4{1.0F},
                steed.worldPos + rightVec * laneOffset + glm::vec3{0.0F, rise, 0.0F});
            currRoot = glm::rotate(currRoot, steed.yawRad, glm::vec3{0.0F, 1.0F, 0.0F});
            currRoot = glm::rotate(currRoot, 0.16F * (1.0F - steed.lifeRatio), glm::vec3{1.0F, 0.0F, 0.0F});
            currRoot = glm::scale(currRoot, glm::vec3{steed.isSkillSteed ? (0.86F - 0.03F * static_cast<float>(steed.horseIndex)) : 0.64F});
            const std::uint64_t steedKey = (2ULL << 60U) | (steed.steedKey != 0 ? steed.steedKey : static_cast<std::uint64_t>(i));
            visual.steedRoots[i] = currRoot;
            visual.steedPrevRoots[i] = visual.motionCache.Step(steedKey, currRoot, true);
            if (stride > 0 && (i + 1) * stride <= visual.steedWorld.size()) {
                vanguard->rig.SampleWorld(gallopClip, steed.animTimeSec, true,
                                          visual.steedWorld.data() + i * stride, visual.steedScratch);
            }
        }
    }
    visual.motionCache.Prune();

    visual.arrows.swap(visual.previousArrows);
    visual.arrows.clear();
    const auto transform = [](glm::vec3 point, glm::vec3 direction) {
        const glm::vec3 z = -glm::normalize(direction); // Arrow prefabs point down local -Z.
        const glm::vec3 up = std::abs(z.y) > 0.98F ? glm::vec3{1, 0, 0} : glm::vec3{0, 1, 0};
        const glm::vec3 x = glm::normalize(glm::cross(up, z));
        return glm::mat4{glm::vec4{x, 0.0F}, glm::vec4{glm::cross(z, x), 0.0F},
                         glm::vec4{z, 0.0F}, glm::vec4{point, 1.0F}};
    };
    auto previous = visual.previousArrows.begin();
    for (const auto& shot : game.Projectiles()) {
        if (shot.arrowVisualId == 0) continue;
        if (visual.arrows.size() == visual.arrows.capacity()) break;
        while (previous != visual.previousArrows.end() && previous->id && previous->id < shot.arrowVisualId) ++previous;
        const bool matched = previous != visual.previousArrows.end() && previous->id == shot.arrowVisualId;
        const TileCoord facing = ForwardStep(shot.source.facing);
        glm::vec3 direction{static_cast<float>(facing.x), 0.0F, static_cast<float>(facing.z)};
        if (matched) {
            const glm::vec3 delta = shot.position - glm::vec3(previous->model[3]);
            direction = glm::dot(delta, delta) > 1.0e-8F ? delta : -glm::vec3(previous->model[2]);
        } else if (const auto* enemy = game.FindEnemy(shot.targetId)) {
            const auto delta = game.EnemyDisplayPosition(*enemy) + glm::vec3{0, Game::kEnemyCenterHeight, 0} -
                               shot.position;
            if (glm::dot(delta, delta) > 1.0e-8F) direction = delta;
        }
        const auto model = transform(shot.position, direction);
        visual.arrows.push_back({shot.arrowVisualId, shot.arrowKind, model, matched ? previous->model : model});
    }
    constexpr float chargedTime = 0.24F;
    const float now = game.GetEnvironment().AnimationTime();
    for (const auto& tower : game.Towers()) {
        if (!tower.m1Combat || tower.cls != td::TowerClass::Sniper) continue;
        const auto& trace = tower.attackVisual;
        const float elapsed = now - trace.startTime;
        const glm::vec3 direction = trace.to - trace.from;
        if (trace.startTime < 0.0F || elapsed < 0.0F || elapsed >= chargedTime ||
            glm::dot(direction, direction) <= 1.0e-8F) continue;
        if (visual.arrows.size() == visual.arrows.capacity()) break;
        const auto model = transform(glm::mix(trace.from, trace.to, elapsed / chargedTime), direction);
        const float previousElapsed = m_prevAnimTime - trace.startTime;
        const auto prev = m_hasPrevFrame && previousElapsed >= 0.0F
            ? transform(glm::mix(trace.from, trace.to, std::min(previousElapsed / chargedTime, 1.0F)), direction)
            : model;
        visual.arrows.push_back({0, td::SniperArrowKind::Charged, model, prev});
    }
}

void SceneRenderer::Draw(const Game& game, const Camera& camera, const Deployment& deployment,
                         std::optional<TileCoord> hoveredCell, const HudLayout& hud, glm::vec2 cursor,
                         int windowWidth, int windowHeight, glm::ivec2 framebufferSize, bool showFields,
                         const BeatFrame& beat, const RenderSettings& controls, bool previewDepth,
                         float deltaSeconds, GpuTimer& timer, bool photoMode, const LevelEditorView* editor) {
    if (framebufferSize.x <= 0 || framebufferSize.y <= 0) {
        return;
    }
    RingSsbo::Frame uploads;
    ResizeModules(RenderPipeline::RenderSizeFor(framebufferSize, controls));
    auto settings = controls;
    const auto preset = game.Level().defaultAtmosphere.preset;
    const auto visualState = VisualEnvironment(preset, game.GetEnvironment().State());
    settings.pbr.enabled = settings.path != RenderPath::Legacy;
    if (!settings.pbr.enabled) settings.combatVfx = {};
    m_useStaticModels = settings.useStaticModels;
    m_pbrActive = settings.pbr.enabled;
    const bool deferred = settings.path == RenderPath::DeferredPbr;
    if (deferred && settings.gbufferView != 0) {
        settings.pbr.debugView = settings.gbufferView;
    }
    settings.ltc.enabled = settings.ltc.enabled && settings.pbr.enabled;
    const bool inspectLtc = settings.ltc.enabled && settings.ltc.viewOnly && settings.pbr.debugView == 0;
    if (inspectLtc) {
        settings.giMode = GiMode::Off;
        settings.pbr.skybox = false;
        settings.ssr.opaqueEnabled = false;
        settings.ssr.waterEnabled = false;
        settings.ssr.viewOnly = false;
        settings.ssr.viewConfidence = false;
    }
    const bool outerSpacePreset = (preset == AtmospherePreset::ClearDaylight);
    settings.clouds.enabled = settings.clouds.enabled && settings.pbr.enabled && settings.pbr.skybox && !outerSpacePreset;
    settings.clouds.shadows = settings.clouds.shadows && settings.pbr.enabled && !outerSpacePreset;
    const bool inspectCloudShadow = settings.clouds.shadows && settings.clouds.viewShadow && settings.UsesHdr();
    const bool tiled = deferred && settings.deferredMode == DeferredMode::Tiled;
    const bool heatmap = deferred && settings.tileHeatmap;
    const bool inspectSsao = deferred && settings.ssao.view != SsaoView::Final;
    const bool inspectSsr = settings.ssr.Inspect() && settings.UsesHdr() && settings.pbr.debugView == 0 && !inspectSsao;
    const bool giAvailable = deferred && settings.pbr.debugView == 0 && !inspectSsao && !inspectSsr;
    const bool runSsgi = giAvailable && settings.giMode == GiMode::Ssgi;
    const bool vxgiAvailable = giAvailable && settings.giMode == GiMode::Vxgi;
    const bool inspectGi = (runSsgi && settings.ssgi.viewOnly) || (vxgiAvailable && settings.vxgi.viewOnly);
    const bool inspectVol = settings.volumetric.viewOnly && settings.UsesHdr() && settings.pbr.debugView == 0 &&
                            !inspectSsao && !inspectSsr && !inspectGi;
    const bool inspectDof = settings.dof.viewCoC && settings.UsesHdr() && settings.pbr.debugView == 0 &&
                            !inspectSsao && !inspectSsr && !inspectGi && !inspectVol;
    const bool inspectVel = settings.taa.viewVelocity && deferred && settings.UsesHdr() && settings.pbr.debugView == 0 &&
                            !inspectSsao && !inspectSsr && !inspectGi && !inspectVol && !inspectDof;
    const bool inspectMbTile = settings.motionBlur.viewTileVelocity && deferred && settings.UsesHdr() &&
                               settings.pbr.debugView == 0 && !inspectSsao && !inspectSsr && !inspectGi &&
                               !inspectVol && !inspectDof && !inspectVel;
    const bool inspectContact = settings.contactShadows.viewOnly && deferred && settings.UsesHdr() &&
                                settings.pbr.debugView == 0 && !inspectSsao && !inspectSsr && !inspectGi &&
                                !inspectVol && !inspectDof && !inspectVel && !inspectMbTile;
    const bool inspectWetness = settings.terrain.viewWetness && settings.pbr.enabled &&
                                settings.pbr.debugView == 0 && !inspectSsao && !inspectSsr && !inspectGi &&
                                !inspectVol && !inspectDof && !inspectVel && !inspectMbTile && !inspectContact;
    const bool runSsss = deferred && settings.UsesHdr() && settings.pbr.debugView == 0 && !inspectSsao &&
                         !inspectContact && !inspectWetness && !inspectLtc &&
                         (settings.ssss.enabled || settings.ssss.debugView != 0);
    const bool inspectSsss = runSsss && settings.ssss.debugView != 0;
    const bool runVxgi = vxgiAvailable && !inspectWetness && !inspectContact && !inspectVol && !inspectDof &&
                         !inspectVel && !inspectMbTile && !inspectSsss;
    const bool ao = deferred && (inspectSsao || (settings.ssao.enabled && settings.pbr.debugView == 0 && !inspectWetness));
    const bool bloom = settings.pbr.enabled && settings.UsesHdr() && settings.bloom.enabled &&
                       settings.pbr.debugView == 0 && !inspectSsao && !inspectSsr && !inspectGi &&
                       !inspectVol && !inspectDof && !inspectVel && !inspectMbTile && !inspectContact && !inspectWetness &&
                       !inspectCloudShadow && !inspectLtc && !inspectSsss;
    const bool inspectPostEffect = inspectSsao || inspectSsr || inspectGi || inspectVol || inspectDof ||
                                   inspectVel || inspectMbTile || inspectContact || inspectWetness ||
                                   inspectCloudShadow || inspectLtc || inspectSsss || (bloom && settings.bloom.only);
    const bool runClouds = settings.clouds.enabled && settings.UsesHdr() &&
                           settings.pbr.debugView == 0 && !inspectPostEffect;
    const bool inspectReactive = settings.taa.viewRejection && deferred && settings.UsesHdr() &&
                                 settings.aaMode == AaMode::Taa && !inspectPostEffect && settings.pbr.debugView == 0;
    settings.taa.viewRejection = inspectReactive;
    settings.taa.viewVelocity = inspectVel && !inspectReactive;
    const bool taaActive = settings.aaMode == AaMode::Taa && deferred && settings.UsesHdr() &&
                           settings.pbr.debugView == 0 && !inspectPostEffect;
    const glm::mat4 view = camera.View();
    const glm::mat4 unjitteredProjection = camera.Projection();
    const glm::mat4 unjitteredViewProj = unjitteredProjection * view;
    const glm::vec3 camPos = camera.Position();
    const glm::vec3 camTarget = camera.Target();
    if (m_hasPrevFrame && (glm::length(camPos - m_prevCameraPos) > 3.5F ||
                          glm::length(camTarget - m_prevCameraTarget) > 3.5F ||
                          game.GetEnvironment().AnimationTime() < m_prevAnimTime)) {
        ResetHistory();
    }
    const glm::mat4 prevViewProj = m_hasPrevFrame ? m_prevUnjitteredViewProj : unjitteredViewProj;
    const bool cameraMoved = !m_hasPrevFrame ||
                             glm::length(camPos - m_prevCameraPos) > 1.0e-4F ||
                             glm::length(camTarget - m_prevCameraTarget) > 1.0e-4F;
    const float depthRange = glm::length(camPos) + 12.0F;

    const float simDt = m_hasPrevFrame && !game.IsPaused() ? std::max(0.0F, game.SimTime() - m_prevAnimTime) : 0.0F;
    UpdateDeathGhosts(game, simDt);
    UpdateCombatFeedback(game, simDt);
    if (m_enemyPoses.size() < game.Enemies().size()) {
        m_enemyPoses.resize(game.Enemies().size());
    }
    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        PrepareEnemyPose(m_enemyPoses[i], game, game.Enemies()[i], beat);
    }
    PrepareTowerPoses(game, simDt);
    PrepareSnapshotVisuals(game, beat);
    PrepareSocketEffects(game, camera, beat, simDt);
    m_shadowMap.SetLight(settings.shadows, view, unjitteredProjection);
    m_pbr.Update(visualState, deltaSeconds, game.IsPaused(), preset);
    if (settings.pbr.enabled) {
        UpdateGroundEffects(game);
        m_lights.Update(game, settings.lights);
        if (settings.lights.enabled) {
            auto& lights = m_lights.MutableLights();
            int spots = static_cast<int>(std::count_if(lights.begin(), lights.end(), [](const auto& light) {
                return light.coneType.y > 0.5F;
            }));
            for (const auto& prop : game.Level().sceneProps) {
                if (spots >= SpotShadowAtlas::kMaxSlots) break;
                if (prop.kind != ScenePropKind::Searchlight) continue;
                const auto model = ScenePropModel(game.Grid(), prop);
                const auto origin = model * glm::vec4{kSearchlightHead + kSearchlightDirection * 0.12F, 1.0F};
                const auto direction = glm::normalize(glm::mat3(model) * kSearchlightDirection);
                lights.push_back({{glm::vec3{origin}, 5.2F * prop.scale},
                                  {prop.color * glm::vec3{1.0F, 0.89F, 0.69F}, 11.0F},
                                  {direction, 0.88F}, {0.95F, 1.0F, -1.0F, 0.0F}});
                ++spots;
            }
        }
        if (settings.lights.enabled && !game.Level().fungiProps.empty() &&
            settings.fungi.emissionScale > 0.01F) {
            auto& dynLights = m_lights.MutableLights();
            for (const auto& prop : game.Level().fungiProps) {
                if (!prop.emitPointLight || prop.kind == FungiKind::StainedGlass) continue;
                const bool nearThinWall = game.CurrentLevel() == LevelId::FungiOldDam && prop.cell.x == 7 &&
                                          prop.cell.z >= 2 && prop.cell.z <= 4;
                const float yOff = (prop.kind == FungiKind::Jelly ? 0.76F : 0.42F) * prop.scale;
                glm::vec3 pos = game.Grid().CellCenter(prop.cell) +
                                glm::vec3{prop.offsetXZ.x + (nearThinWall ? -0.22F : 0.0F), yOff, prop.offsetXZ.y};
                // Delicate firefly-like local colored glow pools so Darkness truly stays night!
                const float radius = nearThinWall ? 1.15F : (prop.kind == FungiKind::Jelly ? 1.45F : 1.05F);
                const float power = (prop.kind == FungiKind::Jelly ? 0.55F : 0.35F) * settings.fungi.emissionScale;
                DynamicLights::Light l{};
                l.positionRadius = {pos, radius};
                l.colorIntensity = {prop.color, power};
                l.directionOuter = {0.0F, -1.0F, 0.0F, -1.0F};
                l.coneType = {-1.0F, 0.0F, -1.0F, 0.0F};
                dynLights.push_back(l);
            }
        }
        if (settings.lights.enabled && m_backdrop.Active()) {
            auto& dynLights = m_lights.MutableLights();
            const float animTime = game.GetEnvironment().AnimationTime();
            int spotIndex = 0;
            for (const auto& spot : m_backdrop.SpotLights()) {
                const glm::vec3 dir = EvaluateBackdropSpotDirection(
                    spot.direction, animTime, spotIndex, spot.sweepMode, spot.sweepSpeed, spot.sweepPhase);
                glm::vec3 spotPos = spot.position;
                if (spot.emitterOffset > 0.0F) {
                    const glm::vec3 horiz{dir.x, 0.0F, dir.z};
                    const float hLen = glm::length(horiz);
                    spotPos += (hLen > 1e-4F ? (horiz / hLen) : dir) * spot.emitterOffset;
                }
                const float innerCos = std::cos(glm::radians(spot.innerConeDegrees));
                const float outerCos = std::cos(glm::radians(spot.outerConeDegrees));
                DynamicLights::Light l{};
                l.positionRadius = {spotPos, spot.range};
                l.colorIntensity = {spot.color, spot.intensity};
                l.directionOuter = {dir, outerCos};
                l.coneType = {innerCos, 1.0F, -1.0F, spot.castShadow ? 0.0F : 1.0F};
                dynLights.push_back(l);
                ++spotIndex;
            }
            const float backdropPulseTime = (preset == AtmospherePreset::FrozenTundra)
                                                ? (animTime * 0.45F)
                                                : animTime;
            for (const auto& pt : m_backdrop.PointLights()) {
                const float pulse = EvaluateBackdropPulse(pt.pulseMode, backdropPulseTime, pt.pulsePhase);
                DynamicLights::Light l{};
                l.positionRadius = {pt.position, pt.range};
                l.colorIntensity = {pt.color, pt.intensity * pulse};
                l.directionOuter = {0.0F, -1.0F, 0.0F, -1.0F};
                l.coneType = {-1.0F, 0.0F, -1.0F, 0.0F};
                dynLights.push_back(l);
            }
        }
        m_spotShadows.PrepareSlots(m_lights, settings.spotShadows);
    } else {
        LightSettings disabled;
        disabled.enabled = false;
        m_lights.Update(game, disabled);
        SpotShadowSettings disabledSpot;
        disabledSpot.enabled = false;
        m_spotShadows.PrepareSlots(m_lights, disabledSpot);
    }
    m_lights.Upload();
    UpdateLtcLights(game, beat, settings.ltc);

    const int spotSlots = m_spotShadows.ActiveSlotCount();
    timer.Begin(settings.UsesHdr(), settings.shadows.enabled ? m_shadowMap.PassCount() : 0,
                settings.path, settings.deferredMode, m_lights.Count(), spotSlots, runSsgi, runVxgi,
                runClouds || settings.clouds.shadows, m_ltc.Count());
    if (settings.pbr.enabled) {
        m_pbr.UpdateAtmosphere(visualState, deltaSeconds, game.IsPaused(),
                               m_shadowMap.LightDirection(), settings.atmosphere, preset);
    }
    timer.Mark(GpuTimer::AtmosphereEnd);
    if (!runClouds || settings.path != m_cloudPath) m_clouds.Invalidate();
    m_cloudPath = settings.path;
    const float backdropTime = game.GetEnvironment().AnimationTime();
    m_backdrop.UpdateIris(backdropTime, m_hasPrevFrame ? m_prevAnimTime : backdropTime);
    const bool useMdi = deferred && settings.useStaticModels && settings.gpuDriven.enabled && m_gpuDriven.IsReady();
    if (useMdi) {
        BuildStaticInstances(game, beat, settings);
        m_gpuDriven.UploadAndCullPass1(unjitteredViewProj, m_prevHiZViewProj, m_hizPyramid, settings.gpuDriven);
        if (m_backdrop.MdiReady()) {
            m_backdrop.PrepareMdiFrame(game.GetEnvironment().AnimationTime(),
                                       unjitteredViewProj, m_prevHiZViewProj, m_hizPyramid,
                                       settings.gpuDriven);
        }
    }
    timer.Mark(GpuTimer::GpuCullEnd);
    if (settings.shadows.enabled) {
        DrawShadow(game, beat, settings, useMdi);
    }
    timer.Mark(GpuTimer::ShadowEnd);
    if (spotSlots > 0) {
        DrawSpotShadow(game, beat, settings, useMdi);
    }
    timer.Mark(GpuTimer::SpotShadowEnd);
    m_clouds.Prepare(settings.clouds, game.GetEnvironment(), m_shadowMap.LightDirection(), game.IsPaused(), timer);
    if (runVxgi && (!editor || !editor->painting)) {
        InjectVoxels(game, beat, settings, previewDepth);
    }
    timer.Mark(GpuTimer::VxgiInjectEnd);
    // Terrain wetness and water sample the same SWE frame.
    const auto& env = game.GetEnvironment();
    bool fluidWork = false;
    if (settings.water.resetFluidEpoch != m_lastFluidResetEpoch) {
        m_fluidSim.Reset();
        fluidWork = true;
        m_lastFluidResetEpoch = settings.water.resetFluidEpoch;
    }
    const bool useSweWater = settings.water.mode == WaterMode::ShallowWaterTess && m_fluidSim.Ready();
    if ((!editor || !editor->painting) && useSweWater && (!deferred || settings.gbufferView == 0) && !inspectSsao && !inspectGi && !inspectSsss) {
        fluidWork |= m_fluidSim.Update(game, settings.water, settings.terrain);
    }
    timer.Mark(GpuTimer::FluidEnd, fluidWork);
    if (!game.Portals().empty() && settings.portal.mode == PortalRenderMode::TruePerspective &&
        settings.pbr.debugView == 0 && !inspectSsao && !inspectGi && !inspectWetness && !inspectLtc && !inspectSsss) {
        RenderPortals(game, view, unjitteredProjection, camPos, beat, settings);
    }
    timer.Mark(GpuTimer::PortalEnd);
    m_pipeline.BeginScene(framebufferSize.x, framebufferSize.y, settings, bloom);

    // Apply 16-frame Halton (2, 3) subpixel jitter ONLY to main scene rendering when TAA is active.
    // Picking, ShadowPass, SpotShadowPass, 3D overlays, and 2D HUD strictly use unjitteredProjection.
    glm::mat4 projection = unjitteredProjection;
    if (taaActive) {
        const glm::ivec2 renderSize = m_pipeline.Size();
        if (renderSize.x > 0 && renderSize.y > 0) {
            const std::uint32_t sampleIdx = (m_haltonIndex % 16U) + 1U;
            const float jx = (Halton(sampleIdx, 2U) - 0.5F) * 2.0F / static_cast<float>(renderSize.x);
            const float jy = (Halton(sampleIdx, 3U) - 0.5F) * 2.0F / static_cast<float>(renderSize.y);
            projection[2][0] += jx;
            projection[2][1] += jy;
        }
    }
    const glm::vec2 taaJitter{projection[2][0] - unjitteredProjection[2][0],
                              projection[2][1] - unjitteredProjection[2][1]};
    const glm::mat4 viewProjection = projection * view;

    DrawOpaque(game, camera, viewProjection, unjitteredViewProj, prevViewProj, beat, settings, useMdi);
    const auto renderSize = m_pipeline.Size();
    const bool retest = useMdi && m_gpuDriven.NeedsRetest();
    const bool backdropRetest = useMdi && m_backdrop.NeedsMdiRetest();
    const bool anyRetest = retest || backdropRetest;
    timer.Mark(GpuTimer::RetestHiZStart);
    if (anyRetest) {
        m_hizPyramid.Build(m_pipeline.GBufferDepth(), renderSize.x, renderSize.y);
    }
    timer.Mark(GpuTimer::RetestHiZEnd);
    if (retest) {
        m_gpuDriven.CullPass2(viewProjection, m_hizPyramid);
    }
    if (backdropRetest) {
        m_backdrop.CullMdiPass2(viewProjection, m_hizPyramid);
    }
    timer.Mark(GpuTimer::RetestCullEnd);
    if (retest) {
        m_gpuDriven.DrawGeometryPass2(viewProjection, unjitteredViewProj, prevViewProj, settings.pbr.normalStrength);
    }
    if (backdropRetest) {
        const float backdropWet = preset == AtmospherePreset::NeonRainNight
            ? 0.72F
            : (preset == AtmospherePreset::TidalDam ? 0.44F : 0.0F);
        m_backdrop.DrawMdiGeometryPass2(viewProjection, unjitteredViewProj, prevViewProj,
                                        settings.pbr.normalStrength, backdropWet, env.AnimationTime());
    }
    if (useMdi) {
        m_gpuDriven.CommitStatsReadback();
        if (m_backdrop.MdiReady()) {
            m_backdrop.CommitMdiStatsReadback();
        }
    }
    timer.Mark(GpuTimer::OpaqueEnd);
    const bool resetDecalHistory = !m_hasPrevFrame || (env.AnimationTime() < m_prevAnimTime);
    UpdateDecalList(game, settings.decals, resetDecalHistory);
    const bool runDecals = deferred && settings.decals.enabled && !m_frameDecals.empty() &&
                           settings.pbr.debugView == 0 && !inspectWetness;
    const bool hierarchicalSsr = settings.ssr.opaqueEnabled || settings.ssr.waterEnabled || settings.ssr.Inspect();
    const bool needHiZ = deferred && ((useMdi && settings.gpuDriven.occlusionCulling) || hierarchicalSsr);
    if (needHiZ) {
        const GLuint retestStats = (retest && !backdropRetest) ? m_gpuDriven.RetestStatsForRefresh() : 0;
        m_hizPyramid.Build(m_pipeline.GBufferDepth(), renderSize.x, renderSize.y, retestStats);
        m_prevHiZViewProj = viewProjection;
    } else {
        m_hizPyramid.Invalidate();
    }
    timer.Mark(GpuTimer::HiZBuildEnd);
    if (previewDepth && needHiZ) {
        m_hizPyramid.UpdatePreview(settings.gpuDriven.hizPreviewMip);
    }
    const GLuint gbufDepthCopy = runDecals ? m_pipeline.CopyGBufferDepth() : 0;
    if (runDecals && gbufDepthCopy != 0) {
        DrawDecals(viewProjection, gbufDepthCopy, game.GetEnvironment().AnimationTime());
    }
    timer.Mark(GpuTimer::DecalEnd);
    m_lights.Bind();
    if (tiled || heatmap) {
        m_pipeline.CullScene(view, projection, m_lights.Count(), settings.collectTileHistogram);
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
        m_ltc.Configure(lighting, settings.ltc);
        m_shadowMap.ConfigureLighting(lighting, settings.shadows);
        m_spotShadows.BindForSampling(lighting, 10, settings.spotShadows);
        lighting.SetVec3("uEye", camera.Position());
        lighting.SetInt("uStormAtmosphere", game.GetEnvironment().State() == EnvironmentState::OriginiumStorm);
        if (inspectLtc) {
            glClearColor(0.0F, 0.0F, 0.0F, 1.0F);
        } else if (settings.pbr.debugView != 0) {
            glClearColor(0.024F, 0.030F, 0.042F, 1.0F);
        }
        m_pipeline.ResolveScene(view, viewProjection, projection, depthRange, tiled,
                                ao ? &settings.ssao : nullptr, &settings.contactShadows, runSsss);
        glBindTextureUnit(10, 0);
    }
    timer.Mark(GpuTimer::DeferredEnd);
    if (runSsss) {
        m_pipeline.DrawSsss(projection, settings.ssss);
    }
    timer.Mark(GpuTimer::SsssEnd);
    if (settings.pbr.enabled && settings.pbr.skybox && settings.pbr.debugView == 0 &&
        !inspectSsao && !inspectContact && !inspectSsss) {
        m_pbr.DrawSky(viewProjection, camera.Position(), settings.atmosphere, game.GetEnvironment().AnimationTime());
    }
    timer.Mark(GpuTimer::SkyboxEnd);
    if (runClouds) {
        const auto& atmosphere = m_pbr.Atmosphere();
        const bool physicalSky = settings.atmosphere.mode == SkyMode::Hillaire2020;
        m_clouds.Draw(m_pipeline.FullscreenVao(), m_pipeline.SceneFramebuffer(), renderSize,
                      unjitteredViewProj, prevViewProj, atmosphere.TransmittanceTexture(),
                      physicalSky ? atmosphere.SkyViewTexture() : 0, m_pbr.UnattenuatedSun(settings.pbr),
                      cameraMoved, game.IsPaused(), settings.clouds);
    }
    timer.Mark(GpuTimer::CloudTraceEnd);
    if (runVxgi) {
        if (taaActive && !game.IsPaused()) m_vxgiSamplePhase = static_cast<int>(m_haltonIndex);
        m_pipeline.DrawVxgi(m_vxgi, viewProjection, camera.Position(), settings.vxgi,
                            taaActive ? m_vxgiSamplePhase : 0);
    }
    timer.Mark(GpuTimer::VxgiTraceEnd);

    const bool transparentView = (!deferred || settings.gbufferView == 0) &&
                                 !inspectSsao && !inspectGi && !inspectWetness && !inspectSsss;
    const bool waterVisible = (inspectLtc || transparentView) &&
        (useSweWater ? m_fluidSim.ShouldRender() :
         env.State() == EnvironmentState::Tide && env.WaterHeight() > 0.0F);
    const bool runOpaqueSsr = deferred && settings.UsesHdr() && settings.pbr.debugView == 0 &&
                              !inspectSsao && !inspectGi && !inspectWetness && !inspectSsss &&
                              (settings.ssr.opaqueEnabled || settings.ssr.Inspect());
    // SSR and SSGI consume the same pre-reflection image.
    GLuint opaqueColor = 0;
    GLuint sceneDepthCopy = 0;
    if (runOpaqueSsr || runSsgi) {
        opaqueColor = m_pipeline.CopySceneColor();
        sceneDepthCopy = m_pipeline.CopySceneDepth(true);
        if (runOpaqueSsr) {
            m_pbr.Ibl().BindLighting(m_pbr.UsesDynamicIbl());
            m_pipeline.DrawOpaqueSsr(view, projection, camera.Position(), settings.pbr,
                                     m_pbr.EnvironmentRadiance(settings.pbr), settings.ssr,
                                     opaqueColor, sceneDepthCopy,
                                     m_hizPyramid.IsValid() ? m_hizPyramid.Texture() : 0,
                                     m_hizPyramid.IsValid() ? m_hizPyramid.MipCount() : 0);
        }
    }
    timer.Mark(GpuTimer::SsrEnd);
    if (runSsgi && !inspectSsss) {
        m_pipeline.DrawSsgi(view, projection, opaqueColor, sceneDepthCopy, settings.ssgi, ao);
    }
    timer.Mark(GpuTimer::SsgiEnd);

    m_pipeline.PrepareReactiveMask(taaActive && (settings.taa.temporalRejection || inspectReactive));
    m_pipeline.BeginTransparency();
    m_shader.Use();
    m_shader.SetInt("uWriteGBuffer", 0);
    timer.Mark(GpuTimer::WaterStart);
    if (waterVisible) {
        // Snapshot after both opaque composites, even when only opaque SSR ran.
        const bool waterHdr = useSweWater && settings.UsesHdr() && settings.pbr.debugView == 0 && !inspectLtc;
        const bool waterSsr = m_hizPyramid.IsValid() && (settings.ssr.waterEnabled || inspectSsr);
        const GLuint waterColor = waterHdr ? m_pipeline.CopySceneColor(waterSsr) : 0;
        if (useSweWater && !sceneDepthCopy) sceneDepthCopy = m_pipeline.CopySceneDepth(settings.UsesHdr());
        glDepthMask(GL_FALSE);
        m_pipeline.SetReactiveOutput(true);
        DrawWater(env, camera, view, projection, viewProjection, settings, waterColor, sceneDepthCopy);
        m_pipeline.SetReactiveOutput(false);
        m_shader.Use();
    }
    timer.Mark(GpuTimer::WaterEnd, waterVisible);
    if (!inspectLtc && transparentView) {
        const bool showDeploymentHints = !editor && !photoMode && !m_gallery.Active() &&
            (!deferred || settings.gbufferView == 0) && !inspectPostEffect && !inspectReactive;
        DrawTransparent(game, camera, deployment, hoveredCell, showDeploymentHints, view, projection,
                        viewProjection, unjitteredViewProj, beat, m_pipeline.Size().y, settings,
                        sceneDepthCopy, timer);
    } else {
        timer.Mark(GpuTimer::VfxComputeEnd);
        timer.Mark(GpuTimer::WboitStart);
        timer.Mark(GpuTimer::WboitEnd);
        timer.Mark(GpuTimer::TransparentEnd);
        timer.Mark(GpuTimer::ParticleComputeEnd);
        timer.Mark(GpuTimer::ParticleDrawEnd);
    }
    const VolumetricMode volMode = settings.volumetric.mode;
    const bool runVolumetric = settings.UsesHdr() && settings.pbr.enabled && settings.pbr.debugView == 0 && !inspectLtc &&
                               !inspectSsao && !inspectSsr && !inspectGi && !inspectContact && !inspectWetness && !inspectSsss &&
                               (volMode != VolumetricMode::Off || settings.volumetric.viewOnly);
    if (runVolumetric) {
        float envFog = 0.0F;
        glm::vec3 ambientFog{0.18F, 0.24F, 0.32F};
        switch (visualState) {
            case EnvironmentState::Normal:
                envFog = 0.0F;
                ambientFog = {0.18F, 0.24F, 0.32F};
                break;
            case EnvironmentState::Tide:
                envFog = 0.05F;
                ambientFog = {0.10F, 0.22F, 0.28F};
                break;
            case EnvironmentState::Freeze:
                envFog = 0.35F;
                ambientFog = {0.18F, 0.28F, 0.38F};
                break;
            case EnvironmentState::Darkness:
                envFog = 0.75F;
                ambientFog = {0.014F, 0.024F, 0.058F};
                break;
            case EnvironmentState::OriginiumStorm:
                envFog = 1.15F;
                ambientFog = {0.28F, 0.12F, 0.24F};
                break;
        }
        if (preset == AtmospherePreset::DuskRuins) ambientFog = {0.215F, 0.242F, 0.280F};
        if (preset == AtmospherePreset::NeonRainNight) ambientFog = {0.008F, 0.015F, 0.036F};
        if (preset == AtmospherePreset::TidalDam) ambientFog = {0.038F, 0.072F, 0.105F};
        if (preset == AtmospherePreset::FrozenTundra) ambientFog = {0.068F, 0.125F, 0.215F};
        if (preset == AtmospherePreset::ClearDaylight) ambientFog = {0.003F, 0.005F, 0.012F};
        const float snowWeight = std::clamp(game.GetSnowSkillWeight(), 0.0F, 1.0F);
        ambientFog = glm::mix(ambientFog, glm::vec3{0.18F, 0.33F, 0.50F}, snowWeight * 0.65F);
        float effectiveEnv = settings.volumetric.overrideEnvDensity
            ? settings.volumetric.manualDensity
            : envFog * settings.volumetric.froxelDensityScale;
        if (preset == AtmospherePreset::ClearDaylight) {
            // Outer-space vacuum transparency: eliminate milky atmospheric haze while keeping optional snow skill visible.
            effectiveEnv *= 0.08F;
        }
        const float prayerFog = 0.42F * snowWeight * settings.volumetric.froxelDensityScale;
        const auto& props = game.Level().sceneProps;
        const bool searchlights = settings.lights.enabled && settings.volumetric.spotShadowBeams &&
            (preset != AtmospherePreset::ClearDaylight) &&
            (std::any_of(props.begin(), props.end(), [](const auto& p) { return p.kind == ScenePropKind::Searchlight; }) ||
             !m_backdrop.SpotLights().empty());
        const float debugDensity = settings.volumetric.viewOnly ? 0.35F : 0.0F;
        const float baseSigmaT =
            (std::max({effectiveEnv, debugDensity, searchlights ? 0.18F : 0.0F}) + prayerFog) * 0.055F;
        if (baseSigmaT > 1e-4F || settings.volumetric.viewOnly) {
            if (sceneDepthCopy == 0) {
                sceneDepthCopy = m_pipeline.CopySceneDepth(true);
            }
            FroxelParams fp;
            fp.view = view;
            fp.projection = unjitteredProjection;
            fp.prevView = m_hasPrevFrame ? m_prevView : view;
            fp.prevProjection = m_hasPrevFrame ? m_prevUnjitteredProj : unjitteredProjection;
            fp.eye = camera.Position();
            fp.sunRadiance = m_pbr.SunRadiance(settings.pbr);
            fp.ambientScattering = ambientFog;
            fp.windDir = glm::normalize(env.WindAt({0.0F, 0.0F}));
            fp.time = env.AnimationTime();
            fp.baseDensity = baseSigmaT;
            fp.lightCount = m_lights.Count();
            fp.darknessMode = visualState == EnvironmentState::Darkness;
            fp.resetHistory = !m_hasPrevFrame ||
                              (m_lastVolumetricMode != VolumetricMode::Froxel3D) ||
                              (env.AnimationTime() < m_prevAnimTime);
            fp.advanceJitter = !game.IsPaused() || cameraMoved;
            fp.shadowMap = &m_shadowMap;
            fp.shadowSettings = &settings.shadows;
            fp.spotShadows = &m_spotShadows;
            fp.spotSettings = &settings.spotShadows;
            VolumetricSettings volSettings = settings.volumetric;
            if (preset == AtmospherePreset::DuskRuins) {
                // Keep ink-wash mist hovering cleanly across Feibai peak waists without muddying the courtyard.
                volSettings.heightFalloff = std::min(volSettings.heightFalloff, 0.18F);
                volSettings.anisotropy = std::max(volSettings.anisotropy, 0.66F);
            } else if (preset == AtmospherePreset::FrozenTundra) {
                // Crisp low-lying glacial mist across valley basins while keeping polar aurora sky crystal-clear.
                volSettings.heightFalloff = std::max(volSettings.heightFalloff, 0.34F);
                volSettings.anisotropy = std::max(volSettings.anisotropy, 0.62F);
            } else if (preset == AtmospherePreset::ClearDaylight) {
                // Vacuum clarity: steep falloff so orbital station & deep-space galaxy stay 100% haze-free.
                volSettings.heightFalloff = std::max(volSettings.heightFalloff, 0.65F);
                volSettings.anisotropy = std::max(volSettings.anisotropy, 0.68F);
            }
            m_pipeline.DrawFroxelVolumetric(sceneDepthCopy, fp, volSettings);
        } else {
            m_pipeline.ResetFroxelHistory();
        }
    } else if (m_lastVolumetricMode == VolumetricMode::Froxel3D) {
        m_pipeline.ResetFroxelHistory();
    }
    timer.Mark(GpuTimer::VolumetricEnd);
    const bool runDof = settings.UsesHdr() && settings.pbr.enabled && settings.pbr.debugView == 0 && !inspectLtc &&
                        !inspectSsao && !inspectSsr && !inspectGi && !inspectVol && !inspectWetness && !inspectSsss &&
                        (settings.dof.enabled || settings.dof.viewCoC);
    if (runDof) {
        float focusDist = camera.FocusDistance();
        float dofIntensity = 1.0F;
        if (settings.dof.mode == DofMode::AutoFocusTower) {
            dofIntensity = camera.FocusWeight();
        } else if (settings.dof.mode == DofMode::Manual) {
            focusDist = settings.dof.manualFocusDistance;
        }
        if (dofIntensity > 0.001F || settings.dof.viewCoC) {
            if (sceneDepthCopy == 0) {
                sceneDepthCopy = m_pipeline.CopySceneDepth(true);
            }
            m_pipeline.DrawDof(projection, focusDist, dofIntensity, sceneDepthCopy, settings.dof);
        }
    }
    timer.Mark(GpuTimer::DofEnd);
    const bool resetTaa = !m_hasPrevFrame ||
                          (settings.ssr.smoothConfidence != m_lastSsrConfidence) ||
                          (settings.aaMode != m_lastAaMode) ||
                          (env.AnimationTime() < m_prevAnimTime);
    if (taaActive || inspectVel) {
        if (sceneDepthCopy == 0) {
            sceneDepthCopy = m_pipeline.CopySceneDepth(true);
        }
        const bool advanceTaaHistory = !game.IsPaused() || cameraMoved || taaJitter != m_prevTaaJitter;
        m_pipeline.DrawTaa(glm::inverse(unjitteredViewProj), prevViewProj,
                           {projection[2][2], projection[3][2]}, (taaJitter - m_prevTaaJitter) * 0.5F,
                           taaJitter, resetTaa, advanceTaaHistory, waterVisible, sceneDepthCopy, settings.taa);
    } else if (m_lastAaMode == AaMode::Taa) {
        m_pipeline.ResetTaaHistory();
    }
    timer.Mark(GpuTimer::TaaEnd);
    const bool runMotionBlur = deferred && settings.UsesHdr() && settings.pbr.debugView == 0 && !inspectLtc &&
                               !inspectSsao && !inspectSsr && !inspectGi && !inspectVol &&
                               !inspectDof && !inspectVel && !inspectReactive && !inspectContact && !inspectWetness &&
                               !inspectSsss &&
                               (settings.motionBlur.enabled || settings.motionBlur.viewTileVelocity);
    if (runMotionBlur) {
        if (sceneDepthCopy == 0) {
            sceneDepthCopy = m_pipeline.CopySceneDepth(true);
        }
        m_pipeline.DrawMotionBlur(unjitteredProjection, glm::inverse(unjitteredViewProj), prevViewProj,
                                  sceneDepthCopy, settings.motionBlur);
    }
    timer.Mark(GpuTimer::MotionBlurEnd);

    const bool runAutoExposure = settings.UsesHdr() && settings.autoExposure.enabled &&
                                 settings.pbr.debugView == 0 && !inspectPostEffect && !inspectReactive;
    if (runAutoExposure) {
        const bool resetAutoExp = !m_autoExposureInitialized || (env.AnimationTime() < m_prevAnimTime);
        const float adaptDt = game.IsPaused() ? 0.0F : deltaSeconds;
        AutoExposureSettings autoExp = settings.autoExposure;
        if (preset == AtmospherePreset::NeonRainNight) {
            // Preserve true midnight contrast so neon signs stay saturated and puddles reflect cleanly.
            autoExp.evBias -= 0.45F;
            autoExp.maxExposure = std::min(autoExp.maxExposure, 1.15F);
        } else if (preset == AtmospherePreset::DuskRuins) {
            // Preserve ink-wash Xuan-paper negative space: luminous white plaster walls, deep pine-soot roofs, vivid crimson maples.
            autoExp.evBias -= 0.16F;
            autoExp.maxExposure = std::min(autoExp.maxExposure, 1.38F);
        } else if (preset == AtmospherePreset::FrozenTundra) {
            // Preserve sub-arctic polar twilight depth so snow stays crisp icy blue while aurora & hearths shine.
            autoExp.evBias -= 0.18F;
            autoExp.maxExposure = std::min(autoExp.maxExposure, 1.24F);
        } else if (preset == AtmospherePreset::ClearDaylight) {
            // Preserve true pitch-black outer-space contrast so sunlit warm ceramic beige hulls stay rich and sculpted.
            autoExp.evBias -= 0.36F;
            autoExp.maxExposure = std::min(autoExp.maxExposure, 1.08F);
        }
        m_pipeline.UpdateAutoExposure(adaptDt, resetAutoExp, autoExp);
        m_autoExposureInitialized = true;
    } else if (!settings.autoExposure.enabled) {
        m_autoExposureInitialized = false;
    }
    timer.Mark(GpuTimer::AutoExposureEnd);

    if (bloom && !inspectReactive) {
        m_pipeline.DrawBloom(settings.bloom);
    }
    timer.Mark(GpuTimer::BloomEnd);

    const int targetLutEnv = preset == AtmospherePreset::DuskRuins ? 5
                           : (preset == AtmospherePreset::FrozenTundra ? 6
                           : (preset == AtmospherePreset::ClearDaylight ? 7 : static_cast<int>(visualState)));
    if (!m_hasPrevFrame) {
        m_lutEnvA = targetLutEnv;
        m_lutEnvB = targetLutEnv;
        m_lutBlend = 1.0F;
    } else if (targetLutEnv != m_lutEnvB) {
        m_lutEnvA = m_lutEnvB;
        m_lutEnvB = targetLutEnv;
        m_lutBlend = 0.0F;
    } else if (m_lutBlend < 1.0F && !game.IsPaused()) {
        m_lutBlend = std::min(1.0F, m_lutBlend + deltaSeconds / 0.60F);
    }

    auto present = settings;
    if (inspectCloudShadow) {
        m_clouds.ShowShadow(m_pipeline.FullscreenVao(), m_pipeline.SceneFramebuffer(), renderSize);
        present.exposure = 1.0F;
        present.aces = false;
        present.autoExposure.enabled = false;
        present.colorGrading.lutEnabled = false;
        present.colorGrading.vignetteIntensity = 0.0F;
    }
    if (inspectReactive || (inspectSsr && settings.ssr.viewConfidence)) {
        present.exposure = 1.0F;
        present.aces = false;
        present.autoExposure.enabled = false;
        present.colorGrading.lutEnabled = false;
        present.colorGrading.vignetteIntensity = 0.0F;
    }
    if (settings.pbr.enabled && (settings.pbr.debugView != 0 || inspectSsao || inspectGi || inspectDof || inspectVel || inspectMbTile || inspectContact || inspectWetness || inspectLtc || inspectSsss)) {
        present.exposure = 1.0F;
        present.aces = false;
        present.autoExposure.enabled = false;
        present.colorGrading.lutEnabled = false;
        present.colorGrading.vignetteIntensity = 0.0F;
    }
    m_pipeline.Present(present, unjitteredProjection, depthRange, previewDepth, bloom && !inspectReactive,
                       m_lutEnvA, m_lutEnvB, m_lutBlend);
    timer.Mark(GpuTimer::PresentEnd);

    m_pipeline.BeginOverlay();
    glBindTextureUnit(0, m_terrainTexture);
    if (editor) {
        DrawEditorOverlay(game, unjitteredViewProj, *editor);
    } else if (!photoMode && (!deferred || settings.gbufferView == 0) && !inspectPostEffect && !inspectReactive) {
        DrawWorldOverlay(game, deployment, hoveredCell, view, unjitteredViewProj, showFields, beat);
        if (settings.decals.enabled && settings.decals.showBounds && !m_frameDecals.empty()) {
            m_shader.Use();
            m_shader.SetMat4("uViewProjection", unjitteredViewProj);
            DrawDecalBounds();
        }
    }
    const bool fxaa = (settings.aaMode == AaMode::Fxaa || settings.fxaa.enabled) &&
                      settings.aaMode != AaMode::Taa && !inspectPostEffect;
    m_pipeline.EncodeDisplay(fxaa);
    timer.Mark(GpuTimer::PreFxaaEnd);
    if (fxaa) {
        m_pipeline.DrawFxaa(settings.fxaa);
    }
    timer.Mark(GpuTimer::FxaaEnd);
    // The light heatmap is a diagnostic image, independent of the battle HUD.
    if (!editor && heatmap && settings.heatmapOpacity > 0.0F && !inspectPostEffect && !inspectReactive) {
        m_pipeline.DrawTileHeatmap(settings.heatmapOpacity);
    }
    if (!editor && !photoMode) m_hud.Draw(game, deployment, hud, cursor, windowWidth, windowHeight, beat.Status());
    if (!editor && settings.pbr.calibration && previewDepth) {
        m_pbr.DrawCalibration(controls.pbr, m_shadowMap.LightDirection(), settings.aces, settings.exposure,
                              framebufferSize, deferred, m_pipeline, m_ltc, settings.ltc);
    }

    // Advance Halton jitter index only when running or camera moves (preserves 0.0000 pause freeze).
    if (taaActive && (!game.IsPaused() || cameraMoved)) {
        m_haltonIndex = (m_haltonIndex + 1U) % 16U;
    }
    m_prevUnjitteredViewProj = unjitteredViewProj;
    m_prevView = view;
    m_prevUnjitteredProj = unjitteredProjection;
    m_prevCameraPos = camPos;
    m_prevCameraTarget = camTarget;
    m_prevAnimTime = env.AnimationTime();
    m_prevTaaJitter = taaJitter;
    m_lastSsrConfidence = settings.ssr.smoothConfidence;
    m_lastAaMode = settings.aaMode;
    m_lastVolumetricMode = volMode;
    m_hasPrevFrame = true;
    UpdateMotionHistory(game, beat);
}

void SceneRenderer::UpdateDecalList(const Game& game, const DecalSettings& settings, bool resetHistory) {
    m_frameDecals.clear();
    for (const auto& decal : game.Level().surfaceDecals) {
        m_frameDecals.push_back({SurfaceDecalModel(game.Grid(), decal),
                                 kFirstAuthoredDecal + static_cast<int>(decal.kind), 1.0F, 0.0F, decal.mirrored});
    }
    if (resetHistory) {
        m_scorchMarks.clear();
        m_prevEnemyPositions.clear();
        m_prevKills = game.Kills();
    }

    // Read-only combat observer: detect newly killed enemies and spawn persistent scorch decals (ring buffer cap 48).
    constexpr std::size_t kMaxScorchMarks = 48;
    const float animTime = game.GetEnvironment().AnimationTime();
    std::unordered_map<std::uint32_t, glm::vec3> currEnemies;
    currEnemies.reserve(game.Enemies().size());
    for (const auto& enemy : game.Enemies()) {
        currEnemies.emplace(enemy.id, enemy.position);
    }
    if (!resetHistory && game.Kills() > m_prevKills) {
        for (const auto& [id, pos] : m_prevEnemyPositions) {
            if (currEnemies.find(id) == currEnemies.end()) {
                if (m_scorchMarks.size() >= kMaxScorchMarks) {
                    m_scorchMarks.erase(m_scorchMarks.begin());
                }
                const float seed = static_cast<float>((id * 2654435761U) & 0xFFFFU) / 65535.0F;
                m_scorchMarks.push_back(ScorchMark{pos, 0.85F, seed, animTime});
            }
        }
    }
    m_prevEnemyPositions = std::move(currEnemies);
    m_prevKills = game.Kills();

    if (!settings.enabled) {
        return;
    }

    const MapGrid& grid = game.Grid();
    const EnvironmentState envState = game.GetEnvironment().State();
    const auto makeModel = [](const glm::vec3& center, float widthX, float heightY, float depthZ, float yawRad) {
        glm::mat4 m = glm::translate(glm::mat4{1.0F}, center);
        if (std::abs(yawRad) > 1e-4F) {
            m = glm::rotate(m, yawRad, glm::vec3{0.0F, 1.0F, 0.0F});
        }
        return glm::scale(m, glm::vec3{widthX, heightY, depthZ});
    };

    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            const TileKind kind = grid.At(cell).kind;
            if (kind == TileKind::Void) continue;
            const glm::vec3 top = grid.CellCenter(cell);
            const float cellSeed = static_cast<float>((x * 73 + z * 151) % 97) / 97.0F;

            // 1) Resonance Cracks Decal
            if (settings.resonance && game.HasResonance(cell)) {
                m_frameDecals.push_back(DecalBox{
                    makeModel(top + glm::vec3{0.0F, 0.02F, 0.0F}, 1.08F, 0.42F, 1.08F, cellSeed * 6.283185F),
                    0, 1.05F, cellSeed
                });
            }

            // 2) Frost Ice Fractures Decal (in Freeze environment on checkerboard ground/road tiles)
            if (settings.frost && envState == EnvironmentState::Freeze) {
                if ((kind == TileKind::Path || kind == TileKind::Build || kind == TileKind::Ground ||
                     kind == TileKind::NoDeployGround || kind == TileKind::NoDeployHighGround) &&
                    ((x + z) % 2 == 0)) {
                    m_frameDecals.push_back(DecalBox{
                        makeModel(top + glm::vec3{0.0F, 0.02F, 0.0F}, 1.24F, 0.45F, 1.24F, cellSeed * 6.283185F),
                        1, 0.92F, cellSeed
                    });
                }
            }

            // 3) Collapsed Stone Pillar Impact Decal
            if (settings.scorch && game.HasRock(cell)) {
                m_frameDecals.push_back(DecalBox{
                    makeModel(top + glm::vec3{0.0F, 0.02F, 0.0F}, 1.32F, 0.48F, 1.32F, cellSeed * 6.283185F),
                    2, 1.05F, cellSeed
                });
            }
        }
    }

    // Frozen tower base frost fractures
    if (settings.frost) {
        for (const auto& tower : game.Towers()) {
            if (tower.IsFrozen()) {
                const glm::vec3 base = game.TowerBase(tower.placement.cell);
                const float seed = static_cast<float>((tower.placement.cell.x * 31 + tower.placement.cell.z * 59) % 89) / 89.0F;
                m_frameDecals.push_back(DecalBox{
                    makeModel(base + glm::vec3{0.0F, 0.02F, 0.0F}, 1.28F, 0.48F, 1.28F, seed * 6.283185F),
                    1, 1.05F, seed
                });
            }
        }
    }

    // Persistent combat scorch marks from enemy kills
    if (settings.scorch) {
        for (const auto& mark : m_scorchMarks) {
            const float age = std::max(0.0F, animTime - mark.createdTime);
            const float emberBoost = std::max(0.0F, 1.0F - age * 0.25F) * 0.45F;
            m_frameDecals.push_back(DecalBox{
                makeModel(glm::vec3{mark.position.x, mark.position.y, mark.position.z},
                          mark.radius, 0.48F, mark.radius, mark.seed * 6.283185F),
                2, 0.85F + emberBoost, mark.seed
            });
        }
    }
}

void SceneRenderer::DrawDecals(const glm::mat4& viewProjection, GLuint depthCopy, float animTime) const {
    const glm::ivec2 extent = m_pipeline.Size();
    if (extent.x <= 0 || extent.y <= 0 || depthCopy == 0 || m_frameDecals.empty()) {
        return;
    }
    m_pipeline.BeginDecalPass();
    m_decalShader.Use();
    m_decalShader.SetMat4("uViewProj", viewProjection);
    m_decalShader.SetMat4("uInvViewProj", glm::inverse(viewProjection));
    glUniform2i(glGetUniformLocation(m_decalShader.Id(), "uExtent"), extent.x, extent.y);
    m_decalShader.SetFloat("uTime", animTime);
    m_decalShader.SetInt("uPlanar", 0);
    glBindTextureUnit(0, depthCopy);

    for (const auto& decal : m_frameDecals) {
        m_decalShader.SetMat4("uModel", decal.model);
        m_decalShader.SetMat4("uInvDecalModel", glm::inverse(decal.model));
        m_decalShader.SetInt("uDecalType", decal.type);
        m_decalShader.SetFloat("uIntensity", decal.intensity);
        m_decalShader.SetFloat("uSeed", decal.seed);
        m_decalShader.SetInt("uMirrored", decal.mirrored);
        m_cube.Draw();
    }

    glBindTextureUnit(0, 0);
    m_pipeline.EndDecalPass();
}

void SceneRenderer::DrawDecalBounds() const {
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    for (const auto& decal : m_frameDecals) {
        glm::vec4 color{0.85F, 0.35F, 1.0F, 0.90F};
        if (decal.type == 1) {
            color = {0.35F, 0.92F, 1.0F, 0.90F};
        } else if (decal.type == 2) {
            color = {1.0F, 0.55F, 0.20F, 0.90F};
        }
        DrawMesh(m_cube, decal.model, color);
    }
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void SceneRenderer::DrawSceneProps(const Game& game, bool pbr, const Shader* depth) const {
    if (game.Level().sceneProps.empty()) return;
    GLint previousVao = 0, frontFace = GL_CCW;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetIntegerv(GL_FRONT_FACE, &frontFace);
    const auto flipped = frontFace == GL_CCW ? GL_CW : GL_CCW;
    for (const auto& prop : game.Level().sceneProps) {
        if (!depth && pbr) {
            PbrMaterial material;
            material.factors.metallic = 0.0F;
            material.factors.roughness = 0.79F;
            if (prop.kind == ScenePropKind::Container || prop.kind == ScenePropKind::Searchlight ||
                prop.kind == ScenePropKind::BeaconTower) {
                material.factors.metallic = 0.24F;
                material.factors.roughness = 0.62F;
            }
            if (prop.kind == ScenePropKind::OriginiumCrystal) material.factors.emission = kOriginiumGlow;
            m_pbr.Materials().Bind(m_shader, material);
        }
        const auto model = ScenePropModel(game.Grid(), prop);
        if (prop.mirrored) glFrontFace(flipped);
        if (prop.kind == ScenePropKind::IceCrystal) {
            const auto base = glm::scale(glm::translate(model, {0, 0.026F, 0.045F}), {0.58F, 0.052F, 0.45F});
            DrawMesh(m_cube, base, {prop.color * glm::vec3{0.22F, 0.33F, 0.40F}, 1.0F}, depth);
        }
        if (depth || prop.kind != ScenePropKind::IceCrystal) {
            DrawMesh(m_scenePropMeshes[static_cast<std::size_t>(prop.kind)], model, {prop.color, 1.0F}, depth);
        }
        if (!depth && prop.kind == ScenePropKind::BeaconTower) {
            m_shader.SetFloat("uEmission", 0.25F);
            const auto lens = glm::scale(glm::translate(model, {0, 1.15F, 0}), {0.135F, 0.115F, 0.135F});
            DrawMesh(m_cube, lens, {prop.color * glm::vec3{0.82F, 0.39F, 0.09F}, 1.0F});
            m_shader.SetFloat("uEmission", 0.0F);
        }
        if (prop.mirrored) glFrontFace(static_cast<GLenum>(frontFace));
    }
    if (!depth && pbr) m_pbr.Materials().Bind(m_shader, Surface::Stone);
    if (!depth) m_shader.SetVec4("uTint", glm::vec4{1.0F});
    glBindVertexArray(static_cast<GLuint>(previousVao));
}

void SceneRenderer::DrawIceProps(const Game& game, const Shader& shader) const {
    GLint frontFace = GL_CCW, vao = 0;
    glGetIntegerv(GL_FRONT_FACE, &frontFace);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    shader.SetFloat("uIceDetail", 0.0F);
    for (const auto& prop : game.Level().sceneProps) {
        if (prop.kind != ScenePropKind::IceCrystal) continue;
        const auto model = ScenePropModel(game.Grid(), prop);
        shader.SetMat4("uModel", model);
        shader.SetMat3("uNormal", glm::inverseTranspose(glm::mat3(model)));
        shader.SetVec3("uIceTint", prop.color);
        if (prop.mirrored) glFrontFace(frontFace == GL_CCW ? GL_CW : GL_CCW);
        m_scenePropMeshes[static_cast<std::size_t>(prop.kind)].Draw();
        if (prop.mirrored) glFrontFace(static_cast<GLenum>(frontFace));
    }
    shader.SetVec3("uIceTint", glm::vec3{1.0F});
    shader.SetFloat("uIceDetail", 0.065F);
    glBindVertexArray(static_cast<GLuint>(vao));
}

void SceneRenderer::DrawPortalDecorations(const Game& game, const glm::mat4& viewProjection,
                                          glm::vec3 eye, const RenderSettings& settings) const {
    const bool decals = settings.decals.enabled && !game.Level().surfaceDecals.empty();
    const bool ice = HasIceProps(game);
    if (!decals && !ice) return;

    GLint program = 0, vao = 0, srcRgb = 0, dstRgb = 0, srcAlpha = 0, dstAlpha = 0, eqRgb = 0, eqAlpha = 0;
    GLboolean depthMask = GL_TRUE;
    const GLboolean blend = glIsEnabledi(GL_BLEND, 0);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegeri_v(GL_BLEND_SRC_RGB, 0, &srcRgb);
    glGetIntegeri_v(GL_BLEND_DST_RGB, 0, &dstRgb);
    glGetIntegeri_v(GL_BLEND_SRC_ALPHA, 0, &srcAlpha);
    glGetIntegeri_v(GL_BLEND_DST_ALPHA, 0, &dstAlpha);
    glGetIntegeri_v(GL_BLEND_EQUATION_RGB, 0, &eqRgb);
    glGetIntegeri_v(GL_BLEND_EQUATION_ALPHA, 0, &eqAlpha);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    glDepthMask(GL_FALSE);
    glEnablei(GL_BLEND, 0);
    glBlendEquationi(0, GL_FUNC_ADD);
    glBlendFunci(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (decals) {
        GLint activeTexture = 0, original = 0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &original);
        glBindTexture(GL_TEXTURE_2D, m_terrainTexture);
        m_decalShader.Use();
        m_decalShader.SetMat4("uViewProj", viewProjection);
        m_decalShader.SetInt("uPlanar", 1);
        m_decalShader.SetFloat("uIntensity", 1.0F);
        m_decalShader.SetVec3("uTerrainGrid", m_gridTransform);
        for (const auto& decal : game.Level().surfaceDecals) {
            auto model = SurfaceDecalModel(game.Grid(), decal);
            model[3].y += 0.009F;
            m_decalShader.SetMat4("uModel", model);
            m_decalShader.SetInt("uDecalType", kFirstAuthoredDecal + static_cast<int>(decal.kind));
            m_decalShader.SetInt("uMirrored", decal.mirrored);
            m_quad.Draw();
        }
        m_decalShader.SetInt("uPlanar", 0);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(original));
        glActiveTexture(static_cast<GLenum>(activeTexture));
    }
    if (ice) {
        const auto& shader = m_vfx.Ice(viewProjection, eye, m_shadowMap.LightDirection(),
                                       0, 0, false, settings.combatVfx);
        DrawIceProps(game, shader);
    }
    glBlendFuncSeparatei(0, static_cast<GLenum>(srcRgb), static_cast<GLenum>(dstRgb),
                        static_cast<GLenum>(srcAlpha), static_cast<GLenum>(dstAlpha));
    glBlendEquationSeparatei(0, static_cast<GLenum>(eqRgb), static_cast<GLenum>(eqAlpha));
    if (blend == GL_FALSE) glDisablei(GL_BLEND, 0);
    glDepthMask(depthMask);
    glBindVertexArray(static_cast<GLuint>(vao));
    glUseProgram(static_cast<GLuint>(program));
}

GpuDrivenStats SceneRenderer::GpuDrivenStatsNow(const RenderSettings& settings) const {
    const bool useMdi = settings.path == RenderPath::DeferredPbr && settings.useStaticModels &&
                        settings.gpuDriven.enabled && m_gpuDriven.IsReady();
    if (useMdi) {
        GpuDrivenStats combined = m_gpuDriven.Stats();
        if (m_backdrop.MdiReady()) {
            const GpuDrivenStats& bd = m_backdrop.MdiStats();
            combined.totalObjectInstances += bd.totalObjectInstances;
            combined.totalSubmeshInstances += bd.totalSubmeshInstances;
            combined.frustumCulledInstances += bd.frustumCulledInstances;
            combined.occlusionCulledInstances += bd.occlusionCulledInstances;
            combined.visibleSubmeshInstances += bd.visibleSubmeshInstances;
            combined.pass2VisibleInstances += bd.pass2VisibleInstances;
            combined.staticDrawCalls += bd.staticDrawCalls;
            combined.cullRatioPercent = combined.totalSubmeshInstances > 0
                ? 100.0F * static_cast<float>(combined.totalSubmeshInstances - combined.visibleSubmeshInstances) /
                      static_cast<float>(combined.totalSubmeshInstances)
                : 0.0F;
        }
        return combined;
    }
    GpuDrivenStats s;
    s.totalObjectInstances = m_lastCpuStaticObjects;
    s.totalSubmeshInstances = m_lastCpuStaticSubmeshes;
    s.visibleSubmeshInstances = m_lastCpuStaticSubmeshes;
    s.staticDrawCalls = m_lastCpuStaticDrawCalls;
    s.cullRatioPercent = 0.0F;
    return s;
}

namespace {

// Deterministic peripheral ring layout strictly outside the 16x8 playable board (pure visual stress test).
void PeripheralStressPose(int index, const MapGrid& grid, StaticAssetId& outAsset, glm::mat4& outModel) {
    const glm::vec3 mn = grid.Min();
    const glm::vec3 mx = grid.Max();
    const float halfX = 0.5F * (mx.x - mn.x);
    const float halfZ = 0.5F * (mx.z - mn.z);
    const float cx = 0.5F * (mn.x + mx.x);
    const float cz = 0.5F * (mn.z + mx.z);

    // Arrange in expanding perimeter rings with 1.35 unit spacing starting 2.2 units outside the board.
    int remaining = index;
    int ring = 0;
    float rx = halfX + 2.2F;
    float rz = halfZ + 2.2F;
    constexpr float step = 1.35F;
    while (true) {
        const int nx = std::max(2, static_cast<int>(std::floor((2.0F * rx) / step)));
        const int nz = std::max(2, static_cast<int>(std::floor((2.0F * rz) / step)));
        const int perim = 2 * (nx + nz);
        if (remaining < perim) {
            float x = 0.0F;
            float z = 0.0F;
            if (remaining < nx) {
                x = -rx + (static_cast<float>(remaining) + 0.5F) * (2.0F * rx / static_cast<float>(nx));
                z = -rz;
            } else if (remaining < nx + nz) {
                const int k = remaining - nx;
                x = rx;
                z = -rz + (static_cast<float>(k) + 0.5F) * (2.0F * rz / static_cast<float>(nz));
            } else if (remaining < 2 * nx + nz) {
                const int k = remaining - (nx + nz);
                x = rx - (static_cast<float>(k) + 0.5F) * (2.0F * rx / static_cast<float>(nx));
                z = rz;
            } else {
                const int k = remaining - (2 * nx + nz);
                x = -rx;
                z = rz - (static_cast<float>(k) + 0.5F) * (2.0F * rz / static_cast<float>(nz));
            }
            const bool isPillar = ((index + ring) % 2) == 0;
            outAsset = isPillar ? StaticAssetId::Pillar : StaticAssetId::RouteBox;
            const float yaw = static_cast<float>((index * 37) % 360) * 0.01745329F;
            const float scale = isPillar ? (0.65F + 0.25F * static_cast<float>((index * 13) % 5) / 4.0F) : 0.88F;
            glm::mat4 m = glm::translate(glm::mat4{1.0F}, glm::vec3{cx + x, MapGrid::kBaseHeight, cz + z});
            m = glm::rotate(m, yaw, glm::vec3{0.0F, 1.0F, 0.0F});
            outModel = glm::scale(m, glm::vec3{scale});
            return;
        }
        remaining -= perim;
        ++ring;
        rx += step;
        rz += step;
    }
}

StaticAssetId AssetForTowerPreset(TowerPreset preset) {
    switch (preset) {
        case TowerPreset::Line: return StaticAssetId::TowerLinear;
        case TowerPreset::Fan: return StaticAssetId::TowerFan;
        case TowerPreset::Push: return StaticAssetId::TowerPusher;
        case TowerPreset::Pull: return StaticAssetId::TowerPuller;
        case TowerPreset::Slow: return StaticAssetId::TowerLinear;
    }
    return StaticAssetId::TowerLinear;
}

} // namespace

void SceneRenderer::UpdateLtcLights(const Game& game, const BeatFrame& beat, const LtcSettings& settings) {
    m_ltc.Clear();
    if (!settings.enabled) {
        m_ltc.Upload();
        return;
    }

    if (settings.demo) {
        m_ltc.Add(LtcAreaLights::kDemoCenter, LtcAreaLights::kDemoHorizontal * settings.panelSize,
                  LtcAreaLights::kDemoVertical * settings.panelSize, LtcAreaLights::kDemoColor,
                  settings.panelPower, 8.0F, settings.twoSided);
    }
    const auto& grid = game.Grid();
    for (const auto spawn : game.GroundSpawns()) {
        if (m_ltc.Count() >= LtcAreaLights::kMaxLights) break;
        m_ltc.Add(grid.CellCenter(spawn) + glm::vec3{-0.34F, 0.50F, 0},
                  {0, 0, -0.34F}, {0, 0.40F, 0}, {1.0F, 0.14F, 0.08F}, 3.8F, 3.0F, settings.twoSided);
    }
    for (const auto goal : game.Goals()) {
        if (m_ltc.Count() >= LtcAreaLights::kMaxLights) break;
        m_ltc.Add(grid.CellCenter(goal) + glm::vec3{0.34F, 0.50F, 0},
                  {0, 0, 0.34F}, {0, 0.40F, 0}, {0.16F, 1.0F, 0.38F}, 3.8F, 3.0F, settings.twoSided);
    }
    for (const auto airSpawn : game.AirSpawns()) {
        if (m_ltc.Count() >= LtcAreaLights::kMaxLights) break;
        const auto c = grid.CellCenter(airSpawn);
        const float y = game.FlyingCruiseHeight(c.x, c.z) - 0.10F;
        m_ltc.Add({c.x, y, c.z}, {0.36F, 0, 0}, {0, 0, 0.36F}, {0.18F, 0.88F, 1.00F}, 3.4F, 3.2F, true);
    }

    // Inject rectangular LTC area lights at every active portal aperture so wet concrete & water reflect them!
    for (const auto& portal : game.Portals()) {
        for (const auto& [cell, facing] : std::array<std::pair<TileCoord, Facing>, 2>{
                 {{portal.entryCell, portal.entryFacing}, {portal.exitCell, portal.exitFacing}}}) {
            if (m_ltc.Count() >= LtcAreaLights::kMaxLights) break;
            const glm::mat4 frame = PortalRenderer::PortalFrame(grid, cell, facing);
            const glm::vec3 center = glm::vec3(frame[3]);
            const glm::vec3 right = glm::vec3(frame[0]) * 0.36F;
            const glm::vec3 up = glm::vec3(frame[1]) * 0.46F;
            m_ltc.Add(center, right, up, portal.color, 1.85F, 3.2F, true);
        }
    }

    const auto addResonance = [&](TileCoord cell) {
        const auto& tile = game.ResonanceAt(cell);
        if (!tile.nextSpread && tile.washRemaining <= 0.0F) return;
        const float opacity = tile.nextSpread ? 1.0F : tile.washRemaining / Game::kResonanceWashSeconds;
        m_ltc.Add(grid.CellCenter(cell) + glm::vec3{0, 0.014F, 0}, {0.37F, 0, 0}, {0, 0, -0.37F},
                  {0.24F, 0.16F, 1.0F}, opacity * (game.IsResonanceSuppressed(cell) ? 0.10F : 0.42F),
                  1.75F, settings.twoSided);
    };
    const auto& seeds = game.Level().resonanceSeeds;
    for (const auto cell : seeds) addResonance(cell);
    // Sample every second tile so a broad resonance field does not displace tower lights.
    for (int z = 0; z < grid.CellsZ() && m_ltc.Count() < 10; z += 2) {
        for (int x = 0; x < grid.CellsX() && m_ltc.Count() < 10; x += 2) {
            const TileCoord cell{x, z};
            if (std::find(seeds.begin(), seeds.end(), cell) == seeds.end()) {
                addResonance(cell);
            }
        }
    }
    for (const auto& tower : game.Towers()) {
        if (m_ltc.Count() == LtcAreaLights::kMaxLights) break;
        const glm::mat4 frame = PlacedTowerFrame(game, tower.placement, beat);
        const glm::vec3 center = frame * glm::vec4{0, 0.69F, 0.42F, 1};
        const glm::mat3 axes(frame);
        const bool impaired = tower.IsFrozen() || tower.IsStunned();
        m_ltc.Add(center, axes * glm::vec3{0.20F, 0, 0}, axes * glm::vec3{0, 0.135F, 0.035F},
                  TowerEmissionColor(tower.placement.preset), impaired ? 2.2F : 7.2F, 2.45F, settings.twoSided);
    }
    // Fill remaining LTC area-light budget (strictly after gameplay lights) with priority-sorted backdrop neon signs.
    if (m_backdrop.Active()) {
        const float animTime = game.GetEnvironment().AnimationTime();
        const float backdropPulseTime = (game.Level().defaultAtmosphere.preset == AtmospherePreset::FrozenTundra)
                                            ? (animTime * 0.45F)
                                            : animTime;
        for (const auto& area : m_backdrop.AreaLights()) {
            if (m_ltc.Count() >= LtcAreaLights::kMaxLights) break;
            const float pulse = EvaluateBackdropPulse(area.pulseMode, backdropPulseTime, area.pulsePhase);
            m_ltc.Add(area.center, area.halfWidth, area.halfHeight, area.color,
                      area.intensity * pulse, area.range, area.twoSided || settings.twoSided);
        }
    }
    m_ltc.Upload();
}

void SceneRenderer::InjectVoxels(const Game& game, const BeatFrame& beat, const RenderSettings& settings, bool preview) {
    m_vxgi.ClearProxies();
    const auto add = [this](const glm::mat4& transform, glm::vec3 lo, glm::vec3 hi, glm::vec3 color,
                            glm::vec3 emission = glm::vec3{0}, bool cylinder = false) {
        glm::vec3 min{1.0e9F}, max{-1.0e9F};
        for (int i = 0; i < 8; ++i) {
            glm::vec3 corner{(i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z};
            glm::vec3 p = transform * glm::vec4{corner, 1};
            min = glm::min(min, p);
            max = glm::max(max, p);
        }
        m_vxgi.AddProxy(min, max, color, emission, cylinder);
    };
    const auto translated = [](glm::vec3 p) { return glm::translate(glm::mat4{1}, p); };
    const auto& grid = game.Grid();
    const auto addTower = [&](const glm::mat4& frame, TowerPreset preset, float power) {
        const auto glow = TowerEmissionColor(preset);
        add(frame, {-0.29F, 0, -0.29F}, {0.29F, 0.68F, 0.29F}, {0.20F, 0.24F, 0.28F});
        add(frame, {-0.16F, 0.61F, 0.03F}, {0.16F, 0.92F, 0.41F}, glow * 0.24F, glow * power);
    };
    for (const auto& tower : game.Towers()) {
        const float power = tower.IsFrozen() || tower.IsStunned() ? 2.8F : 7.0F;
        addTower(PlacedTowerFrame(game, tower.placement, beat), tower.placement.preset, power);
    }
    for (const auto cell : game.Boxes()) {
        add(translated(grid.CellCenter(cell)), {-0.32F, 0, -0.32F}, {0.32F, 0.58F, 0.32F}, {0.21F, 0.34F, 0.36F});
    }
    for (const auto cell : game.Pads()) {
        add(translated(game.TowerBase(cell)), {-0.44F, -kPadThickness, -0.44F}, {0.44F, 0.0F, 0.44F}, {0.23F, 0.35F, 0.38F});
    }
    for (const auto cell : game.Rocks()) {
        add(RockTransform(grid.CellCenter(cell)), -0.5F * kRockSize, 0.5F * kRockSize, {0.26F, 0.22F, 0.29F});
    }
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health <= 0) continue;
        const float dmg = rock.maxHealth > 0 ? 1.0F - static_cast<float>(rock.health) / static_cast<float>(rock.maxHealth) : 0.0F;
        add(translated(grid.CellCenter(rock.cell)), {-0.38F, 0.0F, -0.38F}, {0.38F, 0.76F, 0.38F},
            {0.44F, 0.37F, 0.31F}, glm::vec3{0.32F, 0.11F, 0.02F} * dmg, true);
    }
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed) continue;
        add(PillarTransform(grid.CellCenter(pillar.cell), pillar), {-Game::kPillarRadius, 0, -Game::kPillarRadius},
            {Game::kPillarRadius, Game::kPillarHeight, Game::kPillarRadius}, {0.42F, 0.38F, 0.32F},
            glm::vec3{0}, !pillar.fallStep);
    }
    for (const auto& enemy : game.Enemies()) {
        if (enemy.inStasis) continue;
        const bool pinkSheep = UsesPinkSheepModel(enemy);
        const bool lamb = UsesLambModel(enemy);
        const bool furry = !pinkSheep && !lamb && UsesFurModel(enemy);
        const float radius = pinkSheep ? 0.45F : lamb ? 0.28F : furry ? 0.38F : 0.23F;
        const float height = pinkSheep ? 0.72F : lamb ? 0.58F : furry ? 0.62F : 0.72F;
        const glm::vec3 color = pinkSheep ? glm::vec3{0.88F, 0.52F, 0.61F}
                              : lamb ? glm::vec3{0.90F, 0.86F, 0.83F}
                              : furry ? glm::vec3{0.72F, 0.46F, 0.06F}
                              : glm::vec3{0.66F, 0.075F, 0.055F};
        add(EnemyFrame(game, enemy, beat, true), {-radius, 0, -radius},
            {radius, height, radius}, color,
            glm::vec3{0.35F * HitFlash(enemy.hitFlashRemaining)}, true);
    }
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            if (grid.At(cell).effect == TileEffect::Heal) {
                add(translated(grid.CellCenter(cell)), {-0.46F, -0.125F, -0.46F}, {0.46F, 0, 0.46F},
                    {0.18F, 0.44F, 0.24F}, {0.018F, 0.17F, 0.055F});
            }
        }
    }
    if (!game.Level().fungiProps.empty()) {
        const float emScale = settings.fungi.emissionScale;
        for (const auto& prop : game.Level().fungiProps) {
            const glm::mat4 frame = FungiModelMatrix(grid, prop, beat);
            if (prop.kind == FungiKind::StainedGlass) {
                // Wide-canopy NON-EMISSIVE warm-orange giant umbrella: broad opaque sky occluder & warm bounce (emissive = 0!)
                add(frame, {-0.23F, 0.0F, -0.23F}, {0.23F, 0.98F, 0.23F}, {0.72F, 0.66F, 0.58F}, glm::vec3{0.0F}, true);
                add(frame, {-0.86F, 0.90F, -0.86F}, {0.86F, 1.50F, 0.86F}, {0.84F, 0.44F, 0.15F}, glm::vec3{0.0F}, true);
            } else if (prop.kind == FungiKind::Jelly) {
                add(frame, {-0.46F, 0.45F, -0.46F}, {0.46F, 1.04F, 0.46F}, prop.color * 0.32F,
                    prop.color * (1.15F * emScale), true);
            } else {
                add(frame, {-0.34F, 0.04F, -0.34F}, {0.34F, 0.56F, 0.34F}, prop.color * 0.32F,
                    prop.color * (0.40F * emScale), true);
            }
        }
    }
    for (const auto& prop : game.Level().sceneProps) {
        const auto model = ScenePropModel(grid, prop);
        switch (prop.kind) {
            case ScenePropKind::Searchlight:
                add(model, {-0.071F, 0.0F, -0.071F}, {0.071F, 0.93F, 0.071F}, prop.color * 0.23F, {}, true);
                break;
            case ScenePropKind::Container:
                add(model, {-0.46F, 0.04F, -0.31F}, {0.46F, 0.55F, 0.31F}, prop.color * glm::vec3{0.33F, 0.47F, 0.45F});
                break;
            case ScenePropKind::Barricade:
                add(model, {-0.45F, 0.0F, -0.20F}, {0.45F, 0.30F, 0.20F}, prop.color * 0.48F);
                break;
            case ScenePropKind::OriginiumCrystal:
                add(model, {-0.16F, 0.05F, -0.17F}, {0.24F, 0.69F, 0.15F},
                    prop.color * glm::vec3{0.63F, 0.26F, 0.12F}, prop.color * kOriginiumGlow, true);
                break;
            case ScenePropKind::IceCrystal:
                add(model, {-0.10F, 0.0F, -0.12F}, {0.20F, 0.51F, 0.09F}, prop.color * glm::vec3{0.34F, 0.52F, 0.59F}, {}, true);
                break;
            case ScenePropKind::BoulderCluster:
                add(model, {-0.34F, 0.0F, -0.31F}, {0.22F, 0.43F, 0.20F}, prop.color * 0.39F, {}, true);
                break;
            case ScenePropKind::BeaconTower:
                add(model, {-0.21F, 0.0F, -0.21F}, {0.21F, 0.088F, 0.21F}, prop.color * 0.23F);
                add(model, {-0.07F, 1.09F, -0.07F}, {0.07F, 1.21F, 0.07F}, prop.color * 0.38F,
                    prop.color * glm::vec3{0.28F, 0.11F, 0.023F});
                break;
            case ScenePropKind::Count: break;
        }
    }
    for (const auto& portal : game.Portals()) {
        for (const auto& [cell, facing] : std::array<std::pair<TileCoord, Facing>, 2>{
                 {{portal.entryCell, portal.entryFacing}, {portal.exitCell, portal.exitFacing}}}) {
            const glm::mat4 frame = PortalRenderer::PortalFrame(grid, cell, facing);
            add(frame, {-0.40F, -0.50F, -0.10F}, {0.40F, 0.52F, 0.10F}, portal.color * 0.40F, portal.color * 6.5F);
        }
    }
    // Hollow-cube gates: 12 thin beam proxies keep the open interior transparent
    // to VXGI while still casting a recognizable frame-shaped bounce/shadow.
    const auto addGateVoxels = [&](glm::vec3 center, glm::vec3 color) {
        const float h = 0.43F;
        const float t = 0.038F;
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                add(translated(center), {sx * h - t, -h, sz * h - t}, {sx * h + t, h, sz * h + t}, color);
            }
        }
        for (int sy = -1; sy <= 1; sy += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                add(translated(center), {-h, sy * h - t, sz * h - t}, {h, sy * h + t, sz * h + t}, color);
            }
        }
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                add(translated(center), {sx * h - t, sy * h - t, -h}, {sx * h + t, sy * h + t, h}, color);
            }
        }
        add(translated(center), {-0.10F, -0.14F, -0.10F}, {0.10F, 0.14F, 0.10F}, color * 1.15F, color * 0.35F);
    };
    for (const auto spawn : game.GroundSpawns()) {
        if (grid.Contains(spawn)) {
            addGateVoxels(grid.CellCenter(spawn) + glm::vec3{0.0F, 0.43F, 0.0F},
                          glm::vec3{0.949F, 0.282F, 0.357F});
        }
    }
    for (const auto airCell : game.AirSpawns()) {
        if (!grid.Contains(airCell)) continue;
        const glm::vec3 c = grid.CellCenter(airCell);
        addGateVoxels({c.x, game.FlyingCruiseHeight(c.x, c.z) - 0.34F, c.z},
                      glm::vec3{1.0F, 0.478F, 0.22F});
    }
    for (const auto goalCell : game.Goals()) {
        if (grid.Contains(goalCell)) {
            addGateVoxels(grid.CellCenter(goalCell) + glm::vec3{0.0F, 0.43F, 0.0F},
                          glm::vec3{0.169F, 0.737F, 0.910F});
        }
    }
    if (m_gallery.Active()) {
        const glm::vec3 platform = m_gallery.PlatformCenter();
        const glm::vec3 size = m_gallery.PlatformSize();
        add(translated(platform), -0.5F * size, 0.5F * size, {0.065F, 0.075F, 0.09F});
        for (const auto& item : m_gallery.Items()) {
            const float h = std::max(0.4F, (item.rig.BoundsMax().y - item.rig.BoundsMin().y) * item.scale);
            add(translated(item.basePosition), {-0.55F, 0.0F, -0.55F}, {0.55F, h, 0.55F},
                {0.22F, 0.24F, 0.30F}, glm::vec3{0.02F});
        }
    }
    // Fence railings: one low proxy per fence cell so VXGI sees the barrier and bounces
    // a hint of gunmetal/amber light instead of treating the cell as fully open floor.
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const TileCoord cell{x, z};
            if (grid.At(cell).kind != TileKind::Fence) continue;
            add(translated(grid.CellCenter(cell)), {-0.46F, 0.0F, -0.46F}, {0.46F, 0.34F, 0.46F},
                {0.20F, 0.18F, 0.14F});
        }
    }
    if (m_backdrop.Active()) {
        const float animTime = game.GetEnvironment().AnimationTime();
        const float backdropPulseTime = (game.Level().defaultAtmosphere.preset == AtmospherePreset::FrozenTundra)
                                            ? (animTime * 0.45F)
                                            : animTime;
        for (const auto& inst : m_backdrop.Instances()) {
            if (!inst.vxgiProxy) continue;
            const float pulse = EvaluateBackdropPulse(inst.pulseMode, backdropPulseTime, inst.pulsePhase);
            m_vxgi.AddProxy(inst.worldCenter - inst.worldHalfExtent,
                            inst.worldCenter + inst.worldHalfExtent,
                            inst.vxgiAlbedo, inst.vxgiEmissionBase * pulse, false);
        }
        for (const auto& inst : m_backdrop.FoliageInstances()) {
            if (!inst.vxgiProxy) continue;
            const float pulse = EvaluateBackdropPulse(inst.pulseMode, backdropPulseTime, inst.pulsePhase);
            m_vxgi.AddProxy(inst.worldCenter - inst.worldHalfExtent,
                            inst.worldCenter + inst.worldHalfExtent,
                            inst.vxgiAlbedo, inst.vxgiEmissionBase * pulse, false);
        }
        for (const auto& inst : m_backdrop.StargateInstances()) {
            if (!inst.vxgiProxy) continue;
            const float pulse = EvaluateBackdropPulse(inst.pulseMode, backdropPulseTime, inst.pulsePhase);
            m_vxgi.AddProxy(inst.worldCenter - inst.worldHalfExtent,
                            inst.worldCenter + inst.worldHalfExtent,
                            inst.vxgiAlbedo, inst.vxgiEmissionBase * pulse, false);
        }
    }
    m_vxgi.Inject(m_terrainTexture, m_groundEffects->Id(), m_terrainWeightTexture,
                  m_terrainMaterials.BaseColorArray(), m_pbr.SunRadiance(settings.pbr), m_shadowMap,
                  settings.shadows, m_lights, settings.vxgi, preview);
}

void SceneRenderer::BuildStaticInstances(const Game& game, const BeatFrame& beat, const RenderSettings& settings) {
    m_gpuDriven.BeginFrame();

    // 1) Towers
    for (const auto& tower : game.Towers()) {
        if (tower.m1Combat) {
            continue; // 阶段 2A：8 职业塔走 glTF 逐节点路径（DrawStructures），不提交 MDI 静态几何
        }
        const bool flooded = !tower.onPad && game.IsFlooded(tower.placement.cell);
        const float brightness = flooded ? 0.42F : ((tower.IsFrozen() || tower.IsStunned()) ? 0.68F : 1.0F);
        const glm::vec3 colorMod = tower.placement.preset == TowerPreset::Slow
            ? glm::vec3{0.55F, 1.15F, 1.02F} * brightness
            : glm::vec3{brightness};
        const glm::mat4 model = PlacedTowerFrame(game, tower.placement, beat);
        const auto prevIt = m_towerPrevModels.find(CellKey(tower.placement.cell));
        const glm::mat4 prevModel = (prevIt != m_towerPrevModels.end()) ? prevIt->second : model;
        m_gpuDriven.SubmitInstance(AssetForTowerPreset(tower.placement.preset), model, prevModel,
                                   colorMod, HitFlash(tower.hitFlashRemaining));
    }

    // 2) Route Boxes
    for (const auto cell : game.Boxes()) {
        const glm::mat4 model = glm::translate(glm::mat4{1.0F}, game.Grid().CellCenter(cell));
        m_gpuDriven.SubmitInstance(StaticAssetId::RouteBox, model, model, glm::vec3{1.0F});
    }

    // 3) Float Pads
    for (const auto cell : game.Pads()) {
        const glm::mat4 model = glm::translate(glm::mat4{1.0F}, game.TowerBase(cell));
        m_gpuDriven.SubmitInstance(StaticAssetId::FloatPad, model, model, glm::vec3{1.0F});
    }

    // 4) Collapsed Rocks / Rubble
    for (const auto cell : game.Rocks()) {
        const glm::mat4 model = glm::rotate(glm::translate(glm::mat4{1.0F}, game.Grid().CellCenter(cell)),
                                            0.32F, {0.0F, 1.0F, 0.0F});
        m_gpuDriven.SubmitInstance(StaticAssetId::Rubble, model, model, glm::vec3{1.0F});
    }

    // 4B) Formal Breachable Rocks (damage-graded tint + molten crack emission + hit flash & micro-shake)
    const float simNow = game.SimTime();
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health <= 0) continue;
        const glm::mat4 model = BreachableRockTransform(game, rock);
        const float hpRatio = rock.maxHealth > 0
            ? std::clamp(static_cast<float>(rock.health) / static_cast<float>(rock.maxHealth), 0.0F, 1.0F) : 1.0F;
        const float dmg = 1.0F - hpRatio;
        const float pulse = 0.80F + 0.20F * std::sin(simNow * (hpRatio <= 0.34F ? 8.0F : 3.5F));
        const glm::vec3 tint = glm::mix(glm::vec3{0.84F, 0.78F, 0.70F}, glm::vec3{0.92F, 0.68F, 0.54F}, dmg);
        const glm::vec3 crackEm = dmg > 0.01F ? glm::vec3{0.24F, 0.07F, 0.015F} * (dmg * dmg * pulse) : glm::vec3{0.0F};
        m_gpuDriven.SubmitInstance(StaticAssetId::Rubble, model, model, tint,
                                   ObstacleHitFlash(rock.cell, simNow), crackEm);
    }

    // 5) Standing & Falling Stone Pillars
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed) {
            continue;
        }
        const glm::vec3 shake = pillar.fallStep ? glm::vec3{0.0F} : ObstacleMicroShake(pillar.cell, simNow);
        const glm::mat4 model = PillarTransform(game.Grid().CellCenter(pillar.cell) + shake, pillar);
        const auto prevIt = m_pillarPrevModels.find(CellKey(pillar.cell));
        const glm::mat4 prevModel = (prevIt != m_pillarPrevModels.end()) ? prevIt->second : model;
        const float dmg = 1.0F - std::clamp(static_cast<float>(pillar.health) / static_cast<float>(Game::kPillarHealth), 0.0F, 1.0F);
        const float pulse = 0.82F + 0.18F * std::sin(simNow * (pillar.health == 0 ? 8.5F : 4.0F));
        const glm::vec3 tint = pillar.health == 0 ? glm::vec3{1.10F, 0.78F, 0.54F}
                                                  : glm::mix(glm::vec3{1.0F}, glm::vec3{1.04F, 0.90F, 0.78F}, dmg);
        const glm::vec3 crackEm = dmg > 0.01F ? glm::vec3{0.22F, 0.07F, 0.015F} * (dmg * dmg * pulse) : glm::vec3{0.0F};
        m_gpuDriven.SubmitInstance(StaticAssetId::Pillar, model, prevModel,
                                   tint, HitFlash(pillar.hitFlashRemaining), crackEm);
    }

    // 5B) Fungi Old Dam MDI Psychedelic Glowing Small Mushroom Clusters (zero extra draw calls + F8 beat velocity!)
    if (!game.Level().fungiProps.empty()) {
        const float emDelta = (settings.fungi.emissionScale - 1.0F) * 0.45F;
        const auto& props = game.Level().fungiProps;
        for (std::size_t i = 0; i < props.size(); ++i) {
            const auto& prop = props[i];
            if (prop.kind != FungiKind::Cluster) continue;
            const glm::mat4 model = FungiModelMatrix(game.Grid(), prop, beat);
            const glm::mat4& prevModel = (i < m_fungiPrevModels.size()) ? m_fungiPrevModels[i] : model;
            m_gpuDriven.SubmitInstance(StaticAssetId::MushroomCluster, model, prevModel,
                                       prop.color, 0.0F, prop.color * emDelta);
        }
    }

    // 6) Deterministic Peripheral Stress Instances (0 .. 2048, outside gameplay board)
    const int stressCount = std::clamp(settings.gpuDriven.stressInstances, 0, 2048);
    for (int i = 0; i < stressCount; ++i) {
        StaticAssetId assetId = StaticAssetId::Pillar;
        glm::mat4 model{1.0F};
        PeripheralStressPose(i, game.Grid(), assetId, model);
        m_gpuDriven.SubmitInstance(assetId, model, model, glm::vec3{0.88F, 0.90F, 0.95F});
    }
}

void SceneRenderer::DrawPeripheralStressCpu(const Game& game, int count, const Shader* depth, bool pbr) const {
    const int clamped = std::clamp(count, 0, 2048);
    for (int i = 0; i < clamped; ++i) {
        StaticAssetId assetId = StaticAssetId::Pillar;
        glm::mat4 model{1.0F};
        PeripheralStressPose(i, game.Grid(), assetId, model);
        const StaticMesh* mesh = (assetId == StaticAssetId::Pillar)
            ? m_staticAssets.pillar.get() : m_staticAssets.routeBox.get();
        if (m_useStaticModels && mesh) {
            DrawStaticMesh(*mesh, model, {0.88F, 0.90F, 0.95F, 1.0F}, depth, pbr);
            if (!depth) {
                ++m_lastCpuStaticObjects;
                m_lastCpuStaticSubmeshes += mesh->PartCount();
                m_lastCpuStaticDrawCalls += mesh->PartCount();
            }
        }
    }
}

void SceneRenderer::DrawShadow(const Game& game, const BeatFrame& beat, const RenderSettings& settings, bool useMdi) {
    m_shadowMap.Begin();
    for (int layer = 0; layer < m_shadowMap.PassCount(); ++layer) {
        m_shadowMap.BeginLayer(layer);
        DrawShadowCasters(game, beat, settings, useMdi, m_shadowMap.LayerMatrix(layer));
    }
    m_shadowMap.End();
}

void SceneRenderer::DrawSpotShadow(const Game& game, const BeatFrame& beat, const RenderSettings& settings, bool useMdi) {
    const int slots = m_spotShadows.ActiveSlotCount();
    if (slots <= 0) {
        return;
    }
    m_spotShadows.BeginPass();
    const auto& staticDepth = m_shadowMap.StaticShader();
    const auto& skinnedDepth = m_shadowMap.SkinnedShader();
    for (int slot = 0; slot < slots; ++slot) {
        m_spotShadows.BeginSlot(slot);
        const glm::mat4& lightSpace = m_spotShadows.SlotViewProj(slot);
        skinnedDepth.Use();
        skinnedDepth.SetMat4("uViewProjection", lightSpace);
        staticDepth.Use();
        staticDepth.SetMat4("uViewProjection", lightSpace);
        DrawShadowCasters(game, beat, settings, useMdi, lightSpace);
    }
    m_spotShadows.EndPass();
}

void SceneRenderer::DrawShadowCasters(const Game& game, const BeatFrame& beat, const RenderSettings& settings,
                                      bool useMdi, const glm::mat4& lightSpace) {
    const auto& depth = m_shadowMap.StaticShader();
    DrawMesh(m_map, glm::mat4{1.0F}, glm::vec4{1.0F}, &depth);
    if (useMdi) {
        m_gpuDriven.DrawShadow(lightSpace);
        if (m_backdrop.MdiReady()) {
            m_backdrop.DrawMdiShadow(lightSpace);
        }
        depth.Use();
        depth.SetMat4("uViewProjection", lightSpace);
        if (!m_m1TowerVisuals.empty()) DrawStructures(game, beat, &depth, false, true);
    } else {
        DrawStructures(game, beat, &depth);
        if (m_backdrop.Active()) {
            m_backdrop.DrawLegacyShadow(depth);
        }
        if (settings.gpuDriven.stressInstances > 0) {
            DrawPeripheralStressCpu(game, settings.gpuDriven.stressInstances, &depth, false);
        }
    }
    if (m_backdrop.HasFoliageSurfaces()) {
        m_backdrop.DrawFoliageShadow(lightSpace, game.GetEnvironment().AnimationTime(), m_pbr.Materials());
    }
    if (m_gallery.Active()) {
        depth.Use();
        depth.SetMat4("uViewProjection", lightSpace);
        DrawGalleryModels(&depth, false);
    }
    DrawDrones(&depth, false, false);
    DrawFallingEnemies(game, &depth);
    DrawBeacon(game, &depth);
    DrawGateMarkers(game, &depth);
    DrawFungiOpaque(game, beat, settings, &depth);
    DrawSceneProps(game, false, &depth);
    DrawPortalFrames(game, settings, &depth);

    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        if (game.Enemies()[i].inStasis) continue;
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
        if (game.Enemies()[i].inStasis) continue;
        const auto& pose = m_enemyPoses[i];
        if (pose.mesh) {
            SetEnemyPose(pose, skinnedDepth);
            pose.mesh->Draw();
        }
    }
}

void SceneRenderer::DrawDeathGhosts(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                                    const glm::mat4& unjitteredViewProj, const glm::mat4& prevViewProj,
                                    const RenderSettings& settings) const {
    if (!std::any_of(m_deathGhosts.begin(), m_deathGhosts.end(), [](const auto& ghost) { return ghost.active; })) return;
    const bool deferred = settings.path == RenderPath::DeferredPbr;
    const auto visualState = VisualEnvironment(game.Level().defaultAtmosphere.preset,
                                               game.GetEnvironment().State());
    const bool dark = visualState == EnvironmentState::Darkness;
    const bool storm = visualState == EnvironmentState::OriginiumStorm;
    const float now = game.GetEnvironment().AnimationTime();
    const auto configure = [&](const Shader& shader, bool skinned) {
        shader.Use();
        if (!deferred) m_shadowMap.ConfigureLighting(shader, settings.shadows);
        shader.SetInt("uPbr", deferred);
        shader.SetFloat("uNormalStrength", settings.pbr.normalStrength);
        shader.SetInt("uWriteGBuffer", deferred);
        shader.SetMat4("uViewProjection", viewProjection);
        shader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
        shader.SetMat4("uPrevViewProj", prevViewProj);
        shader.SetVec3("uGrid", m_gridTransform);
        shader.SetInt("uDarkness", dark);
        shader.SetInt("uStormAtmosphere", storm);
        shader.SetVec3("uEye", camera.Position());
        shader.SetInt("uLit", 1);
        shader.SetVec4("uResonance", glm::vec4{0.0F});
        shader.SetFloat("uSssParam", skinned ? -0.55F : 0.0F);
        shader.SetInt("uTowerTransparency", 0);
        shader.SetInt("uTowerOit", 0);
        shader.SetInt("uCombatFlat", 0);
        shader.SetInt("uGlowObject", 0);
        shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
        shader.SetVec4("uModeEmission", glm::vec4{0.0F});
        shader.SetFloat("uAnimationTime", now);
        shader.SetFloat("uEmission", 0.0F);
        shader.SetFloat("uLighten", 0.0F);
    };
    configure(m_deathGhostShader, false);
    configure(m_deathGhostSkinnedShader, true);

    for (const auto& ghost : m_deathGhosts) {
        if (!ghost.active) continue;
        const auto frame = td::EvaluateDeathGhostFrame(now - ghost.spawnTime, ghost.duration, ghost.style);
        glm::vec3 edgeColor{1.35F, 0.24F, 0.12F};
        if (ghost.style == 1) edgeColor = {0.42F, 1.05F, 1.55F};
        else if (ghost.style == 2) edgeColor = {0.52F, 0.10F, 1.30F};
        else if (ghost.style == 3) edgeColor = {1.40F, 0.62F, 0.18F};

        const Shader& shader = ghost.mesh ? static_cast<const Shader&>(m_deathGhostSkinnedShader)
                                          : static_cast<const Shader&>(m_deathGhostShader);
        shader.Use();
        shader.SetVec4("uTint", ghost.tint);
        shader.SetFloat("uHitFlash", frame.hitFlash);
        shader.SetFloat("uDeathDissolve", frame.dissolve);
        shader.SetFloat("uDeathSeed", static_cast<float>(ghost.seed));
        shader.SetVec3("uDeathEdgeColor", edgeColor);
        shader.SetInt("uFrostSurface", ghost.style == 1);
        shader.SetMat4("uModel", ghost.model);
        shader.SetMat4("uPrevModel", ghost.previousModel);
        shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(ghost.model)));
        shader.SetFloat("uLightenLift", ghost.lift);
        shader.SetFloat("uPrevLightenLift", ghost.lift);
        if (ghost.mesh) {
            shader.SetMat4Array("uJoints", ghost.joints.data(), ghost.jointCount);
            shader.SetMat4Array("uPrevJoints", ghost.joints.data(), ghost.jointCount);
            ghost.mesh->DrawMaterials(shader, m_pbr.Materials(), settings.pbr.enabled, ghost.mesh == m_bossMesh.get());
        } else {
            if (settings.pbr.enabled) m_pbr.Materials().Bind(shader, Surface::Stone);
            m_cube.Draw();
        }
    }
}

void SceneRenderer::DrawOpaque(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                               const glm::mat4& unjitteredViewProj, const glm::mat4& prevViewProj,
                              const BeatFrame& beat, const RenderSettings& settings, bool useMdi) {
    const Environment& environment = game.GetEnvironment();
    const auto preset = game.Level().defaultAtmosphere.preset;
    const auto visualState = VisualEnvironment(preset, environment.State());
    const bool dark = visualState == EnvironmentState::Darkness;
    const bool frost = visualState == EnvironmentState::Freeze;
    const bool storm = visualState == EnvironmentState::OriginiumStorm;
    if (dark) {
        glClearColor(0.019F, 0.027F, 0.052F, 1.0F);
        const auto& light = environment.LightMap();
        for (std::size_t i = 0; i < light.size(); ++i) {
            m_terrainData[i].y = light[i];
        }
        glTextureSubImage2D(m_terrainTexture, 0, 0, 0, game.Grid().CellsX(), game.Grid().CellsZ(),
                            GL_RGBA, GL_FLOAT, m_terrainData.data());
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
    // Step 13A: Draw tile map with dedicated 4-channel Height-Lerp PBR + SWE Dynamic Wetness shader.
    m_terrainShader.Use();
    m_terrainShader.SetInt("uWriteGBuffer", deferred);
    if (!deferred) m_shadowMap.ConfigureLighting(m_terrainShader, settings.shadows);
    m_terrainShader.SetVec3("uLightDirection", m_shadowMap.LightDirection());
    m_terrainShader.SetInt("uPbr", deferred);
    m_terrainShader.SetFloat("uNormalStrength", settings.pbr.normalStrength);
    m_terrainShader.SetMat4("uViewProjection", viewProjection);
    m_terrainShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_terrainShader.SetMat4("uPrevViewProj", prevViewProj);
    m_terrainShader.SetMat4("uModel", glm::mat4{1.0F});
    m_terrainShader.SetMat4("uPrevModel", glm::mat4{1.0F});
    m_terrainShader.SetMat3("uNormalMatrix", glm::mat3{1.0F});
    m_terrainShader.SetVec4("uTint", glm::vec4{1.0F});
    m_terrainShader.SetFloat("uLightenLift", 0.0F);
    m_terrainShader.SetFloat("uPrevLightenLift", 0.0F);
    m_terrainShader.SetVec3("uGrid", m_gridTransform);
    m_terrainShader.SetInt("uDarkness", dark);
    m_terrainShader.SetInt("uStormAtmosphere", storm);
    m_terrainShader.SetInt("uFrostSurface", frost);
    m_terrainShader.SetVec3("uEye", camera.Position());
    m_terrainShader.SetInt("uLit", 1);
    m_terrainShader.SetInt("uPomEnabled", settings.pom.enabled);
    m_terrainShader.SetInt("uPomSelfShadow", settings.pom.selfShadow);
    m_terrainShader.SetFloat("uPomDepth", settings.pom.depth);
    m_terrainShader.SetInt("uPomMinLayers", std::min(settings.pom.minLayers, settings.pom.maxLayers));
    m_terrainShader.SetInt("uPomMaxLayers", settings.pom.maxLayers);
    const float rainWetness = preset == AtmospherePreset::NeonRainNight ? 0.72F : 0.0F;
    m_terrainShader.SetFloat("uAnimationTime", environment.AnimationTime());
    m_terrainShader.SetInt("uPortalResonance", false);
    m_terrainShader.SetInt("uTerrainPbrEnabled", settings.terrain.enabled ? 1 : 0);
    m_terrainShader.SetFloat("uHeightBlendDepth", settings.terrain.heightBlendDepth);
    m_terrainShader.SetFloat("uMarkerPreserve", settings.terrain.markerPreserve);
    m_terrainShader.SetInt("uDynamicWetness", settings.terrain.dynamicWetness ? 1 : 0);
    m_terrainShader.SetFloat("uWetDarken", settings.terrain.wetDarken);
    m_terrainShader.SetFloat("uRainWetness", rainWetness);
    m_terrainShader.SetFloat("uWetMinRoughness", settings.terrain.wetMinRoughness);
    m_terrainShader.SetInt("uViewWetness", settings.terrain.viewWetness ? 1 : 0);
    const glm::vec2 waterMin = m_fluidSim.GridMin();
    const glm::vec2 waterSize = m_fluidSim.GridSize();
    glUniform2f(glGetUniformLocation(m_terrainShader.Id(), "uWaterGridMin"), waterMin.x, waterMin.y);
    glUniform2f(glGetUniformLocation(m_terrainShader.Id(), "uWaterGridSize"), waterSize.x, waterSize.y);
    m_terrainMaterials.Bind(7);
    glBindTextureUnit(1, m_groundEffects->Id());
    glBindTextureUnit(10, m_fluidSim.WetnessTexture());
    glBindTextureUnit(11, m_terrainWeightTexture);
    m_map.Draw();
    TerrainMaterials::Unbind(7);
    glBindTextureUnit(10, 0);
    glBindTextureUnit(11, 0);

    m_shader.Use();
    m_shader.SetInt("uWriteGBuffer", deferred);
    if (!deferred) m_shadowMap.ConfigureLighting(m_shader, settings.shadows);
    m_shader.SetInt("uPbr", deferred);
    m_shader.SetFloat("uNormalStrength", settings.pbr.normalStrength);
    m_shader.SetMat4("uViewProjection", viewProjection);
    m_shader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_shader.SetMat4("uPrevViewProj", prevViewProj);
    m_shader.SetFloat("uPrevLightenLift", 0.0F);
    m_shader.SetVec3("uGrid", m_gridTransform);
    m_shader.SetInt("uDarkness", dark);
    m_shader.SetInt("uStormAtmosphere", storm);
    m_shader.SetInt("uFrostSurface", 0);
    m_shader.SetVec3("uEye", camera.Position());
    m_shader.SetInt("uLit", 1);
    m_shader.SetFloat("uSssParam", 0.0F);
    if (settings.pbr.enabled) {
        m_pbr.Materials().Bind(m_shader, Surface::Stone);
    }
    DrawMesh(m_boxMarkers, glm::mat4{1.0F}, glm::vec4{1.0F});
    m_shader.SetInt("uFrostSurface", 0);
    m_shader.SetInt("uLit", dark && !settings.pbr.enabled ? 0 : 1);
    DrawMesh(m_floorMarkers, glm::mat4{1.0F}, glm::vec4{dark ? 0.82F : 1.0F, dark ? 0.82F : 1.0F,
                                                       dark ? 0.82F : 1.0F, 1.0F});
    m_shader.SetInt("uLit", 1);

    const float backdropWet = preset == AtmospherePreset::NeonRainNight
        ? 0.72F
        : (preset == AtmospherePreset::TidalDam ? 0.44F : 0.0F);
    if (useMdi) {
        m_gpuDriven.DrawGeometryPass1(viewProjection, unjitteredViewProj, prevViewProj, settings.pbr.normalStrength);
        if (m_backdrop.MdiReady()) {
            m_backdrop.DrawMdiGeometryPass1(viewProjection, unjitteredViewProj, prevViewProj,
                                            settings.pbr.normalStrength, backdropWet, environment.AnimationTime());
        }
        glBindTextureUnit(0, m_terrainTexture);
        glBindTextureUnit(1, m_groundEffects->Id());
        m_shader.Use();
        if (!m_m1TowerVisuals.empty()) DrawStructures(game, beat, nullptr, settings.pbr.enabled, true);
    } else {
        m_lastCpuStaticDrawCalls = 0;
        m_lastCpuStaticObjects = 0;
        m_lastCpuStaticSubmeshes = 0;
        DrawStructures(game, beat, nullptr, settings.pbr.enabled);
        if (m_backdrop.Active()) {
            m_backdrop.DrawLegacyOpaque(m_shader, m_pbr.Materials(), settings.pbr.enabled,
                                        environment.AnimationTime(),
                                        m_lastCpuStaticObjects, m_lastCpuStaticSubmeshes, m_lastCpuStaticDrawCalls,
                                        backdropWet);
        }
        // Count static object submesh draws for CPU vs MDI live comparison in F1 panel.
        for (const auto& tower : game.Towers()) {
            ++m_lastCpuStaticObjects;
            const int parts = (m_useStaticModels && TowerAsset(tower.placement.preset))
                ? TowerAsset(tower.placement.preset)->PartCount() : 4;
            m_lastCpuStaticSubmeshes += parts;
            m_lastCpuStaticDrawCalls += parts;
        }
        for (std::size_t i = 0; i < game.Boxes().size(); ++i) {
            ++m_lastCpuStaticObjects;
            const int parts = (m_useStaticModels && m_staticAssets.routeBox) ? m_staticAssets.routeBox->PartCount() : 3;
            m_lastCpuStaticSubmeshes += parts;
            m_lastCpuStaticDrawCalls += parts;
        }
        for (std::size_t i = 0; i < game.Pads().size(); ++i) {
            ++m_lastCpuStaticObjects;
            const int parts = (m_useStaticModels && m_staticAssets.floatPad) ? m_staticAssets.floatPad->PartCount() : 2;
            m_lastCpuStaticSubmeshes += parts;
            m_lastCpuStaticDrawCalls += parts;
        }
        for (std::size_t i = 0; i < game.Rocks().size(); ++i) {
            ++m_lastCpuStaticObjects;
            const int parts = (m_useStaticModels && m_staticAssets.rubble) ? m_staticAssets.rubble->PartCount() : 1;
            m_lastCpuStaticSubmeshes += parts;
            m_lastCpuStaticDrawCalls += parts;
        }
        for (const auto& pillar : game.Pillars()) {
            if (!pillar.collapsed) {
                ++m_lastCpuStaticObjects;
                const int parts = (m_useStaticModels && m_staticAssets.pillar) ? m_staticAssets.pillar->PartCount() : 3;
                m_lastCpuStaticSubmeshes += parts;
                m_lastCpuStaticDrawCalls += parts;
            }
        }
        if (settings.gpuDriven.stressInstances > 0) {
            DrawPeripheralStressCpu(game, settings.gpuDriven.stressInstances, nullptr, settings.pbr.enabled);
        }
    }
    if (m_backdrop.HasInkPeakSurfaces()) {
        m_backdrop.DrawInkPeaks(viewProjection, unjitteredViewProj, prevViewProj,
                                camera.Position(), m_shadowMap.LightDirection(),
                                m_pbr.Materials(), deferred,
                                useMdi ? nullptr : &m_lastCpuStaticObjects,
                                useMdi ? nullptr : &m_lastCpuStaticSubmeshes,
                                useMdi ? nullptr : &m_lastCpuStaticDrawCalls);
    }
    if (m_backdrop.HasFoliageSurfaces()) {
        m_backdrop.DrawFoliage(viewProjection, unjitteredViewProj, prevViewProj,
                               camera.Position(), m_shadowMap.LightDirection(),
                               environment.AnimationTime(), settings.pbr.normalStrength,
                               m_pbr.Materials(), deferred, true,
                               useMdi ? nullptr : &m_lastCpuStaticObjects,
                               useMdi ? nullptr : &m_lastCpuStaticSubmeshes,
                               useMdi ? nullptr : &m_lastCpuStaticDrawCalls);
    }
    if (m_backdrop.HasOceanSurfaces()) {
        m_backdrop.DrawOcean(viewProjection, unjitteredViewProj, prevViewProj,
                             camera.Position(), m_shadowMap.LightDirection(),
                             environment.AnimationTime(), settings.pbr.normalStrength,
                             deferred, true,
                             useMdi ? nullptr : &m_lastCpuStaticObjects,
                             useMdi ? nullptr : &m_lastCpuStaticSubmeshes,
                             useMdi ? nullptr : &m_lastCpuStaticDrawCalls);
    }
    if (m_backdrop.HasStargateSurfaces()) {
        m_backdrop.DrawStargates(viewProjection, unjitteredViewProj, prevViewProj,
                                 camera.Position(), m_shadowMap.LightDirection(),
                                 environment.AnimationTime(), deferred,
                                 useMdi ? nullptr : &m_lastCpuStaticObjects,
                                 useMdi ? nullptr : &m_lastCpuStaticSubmeshes,
                                 useMdi ? nullptr : &m_lastCpuStaticDrawCalls);
    }
    if (m_gallery.Active()) {
        m_shader.Use();
        m_shader.SetInt("uWriteGBuffer", deferred ? 1 : 0);
        m_shader.SetInt("uPbr", deferred ? 1 : 0);
        m_shader.SetInt("uLit", 1);
        m_shader.SetInt("uGlowObject", 0);
        m_shader.SetFloat("uSssParam", 0.0F);
        DrawGalleryModels(nullptr, settings.pbr.enabled);
    }
    const bool useMonster = HasSkinnedEnemy();
    if (useMonster) {
        m_skinnedShader.Use();
        if (!deferred) m_shadowMap.ConfigureLighting(m_skinnedShader, settings.shadows);
        m_skinnedShader.SetInt("uPbr", deferred);
        m_skinnedShader.SetFloat("uNormalStrength", settings.pbr.normalStrength);
        m_skinnedShader.SetInt("uWriteGBuffer", deferred);
        m_skinnedShader.SetMat4("uViewProjection", viewProjection);
        m_skinnedShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
        m_skinnedShader.SetMat4("uPrevViewProj", prevViewProj);
        m_skinnedShader.SetVec3("uGrid", m_gridTransform);
        m_skinnedShader.SetInt("uDarkness", dark);
        m_skinnedShader.SetInt("uStormAtmosphere", storm);
        m_skinnedShader.SetInt("uFrostSurface", 0);
        m_skinnedShader.SetVec3("uEye", camera.Position());
        m_skinnedShader.SetInt("uLit", 1);
        m_skinnedShader.SetVec4("uResonance", glm::vec4{0.0F});
        // Profile 1 (negative RT3.a): Organic skinned monster subsurface scattering mask.
        m_skinnedShader.SetFloat("uSssParam", -0.55F);
    }
    for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
        const auto& enemy = game.Enemies()[i];
        if (enemy.inStasis) continue;
        const auto& pose = m_enemyPoses[i];
        const auto& shader = pose.mesh ? m_skinnedShader : m_shader;
        shader.Use();
        const float animNow = environment.AnimationTime();
        const bool empowered = game.IsEmpowered(enemy);
        const bool originiumDot = enemy.originiumTickRemaining >= 0.0F || game.EnemyFloor(enemy) == TileEffect::Originium;
        const bool stealthed = enemy.IsStealthed();
        const bool overloading = enemy.overloadState == Game::Enemy::OverloadState::WarmingUp;
        const bool overloaded = enemy.IsOverloaded();
        const bool selfBleed = enemy.selfBleedPctPerSec > 0.0F;
        float emission = empowered ? 0.32F : (enemy.isFlying ? 0.08F : 0.0F);
        if (overloaded) {
            emission = std::max(emission, 0.44F + 0.10F * std::sin(animNow * 9.0F));
        } else if (overloading) {
            const float p = enemy.overloadWarmupSeconds > 1.0e-4F
                ? std::clamp(1.0F - enemy.overloadWarmupRemaining / enemy.overloadWarmupSeconds, 0.0F, 1.0F) : 1.0F;
            emission = std::max(emission, 0.14F + 0.38F * p * (0.65F + 0.35F * std::sin(animNow * 16.0F)));
        } else if (selfBleed) {
            const float hpRatio = static_cast<float>(enemy.health) / static_cast<float>(std::max(1, enemy.MaxHealth()));
            emission = std::max(emission, 0.12F + 0.20F * (1.0F - hpRatio));
        } else if (stealthed) {
            emission = std::max(emission, 0.10F);
        }
        shader.SetFloat("uEmission", emission);
        shader.SetFloat("uHitFlash", HitFlash(enemy.hitFlashRemaining));
        shader.SetFloat("uLighten", pose.lift > 0.0F ? 1.0F : 0.0F);
        const auto histIt = m_enemyHistory.find(enemy.id);
        // Zero motion vector on the exact teleport frame to prevent TAA / MotionBlur full-screen smearing!
        const EnemyHistory* prevEnemy = (histIt != m_enemyHistory.end() &&
                                         histIt->second.teleportGeneration == enemy.teleportGeneration)
            ? &histIt->second : nullptr;
        glm::vec4 customTint = EnemyModelTint(game, enemy);
        if (stealthed) {
            // Spectral shadowy blue-violet cloak so stealthed enemies stand out clearly in both day & night.
            customTint = glm::mix(customTint, glm::vec4{0.34F, 0.36F, 0.72F, 1.0F}, 0.68F);
        } else if (overloaded) {
            customTint = glm::mix(customTint, glm::vec4{1.00F, 0.54F, 0.22F, 1.0F}, 0.52F);
        } else if (overloading) {
            customTint = glm::mix(customTint, glm::vec4{1.00F, 0.72F, 0.32F, 1.0F}, 0.38F);
        }
        if (pose.mesh) {
            const auto baseTint = empowered ? glm::vec4{0.86F, 0.35F, 1.0F, 1.0F}
                                : originiumDot ? glm::vec4{0.92F, 0.52F, 0.56F, 1.0F}
                                               : glm::vec4{1.0F};
            shader.SetVec4("uTint", baseTint * customTint);
            shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(pose.model)));
            SetEnemyPose(pose, shader, prevEnemy);
            pose.mesh->DrawMaterials(shader, m_pbr.Materials(), settings.pbr.enabled, pose.mesh == m_bossMesh.get());
        } else {
            if (settings.pbr.enabled) {
                m_pbr.Materials().Bind(shader, Surface::Stone);
            }
            shader.SetFloat("uLightenLift", pose.lift);
            shader.SetFloat("uPrevLightenLift", prevEnemy ? prevEnemy->lift : pose.lift);
            const auto baseTint = empowered ? glm::vec4{0.86F, 0.35F, 1.0F, 1.0F}
                                : originiumDot ? glm::vec4{0.84F, 0.34F, 0.38F, 1.0F}
                                               : glm::vec4{0.91F, 0.27F, 0.22F, 1.0F};
            DrawMesh(m_cube, pose.model, baseTint * customTint, nullptr, prevEnemy ? &prevEnemy->model : nullptr);
        }
    }
    DrawDeathGhosts(game, camera, viewProjection, unjitteredViewProj, prevViewProj, settings);
    m_shader.Use();
    m_shader.SetFloat("uHitFlash", 0.0F);
    m_shader.SetFloat("uLighten", 0.0F);
    m_shader.SetFloat("uLightenLift", 0.0F);
    m_shader.SetFloat("uEmission", 0.0F);
    if (settings.pbr.enabled) {
        m_pbr.Materials().Bind(m_shader, Surface::Stone);
    }
    DrawFallingEnemies(game);
    m_shader.SetInt("uGlowObject", 0);
    m_shader.SetInt("uLit", 1);
    DrawFungiOpaque(game, beat, settings, nullptr);
    DrawSceneProps(game, settings.pbr.enabled);
    DrawPortalFrames(game, settings, nullptr);
    m_shader.SetInt("uGlowObject", settings.pbr.enabled);
    m_shader.SetInt("uLit", settings.pbr.enabled);
    DrawBeacon(game);
    // Procedural hollow-cube gates: ground spawn (crimson), air spawn (orange,
    // hovering) and defense goal (electric cyan). G-Buffer + CSM + VXGI + portals.
    DrawGateMarkers(game, nullptr);
    if (settings.pbr.enabled && !(settings.ltc.enabled && settings.ltc.viewOnly)) {
        // Match the visible gate strips to the emitting planes used by LTC.
        m_shader.SetFloat("uEmission", 1.0F);
        const float spin = static_cast<float>(game.GetEnvironment().AnimationTime()) * 1.1F;
        // Glowing cyan aerial halo ring beneath every flying enemy, plus orange-red landing warning ring for airdrops!
        for (const auto& enemy : game.Enemies()) {
            if (enemy.IsAirdropping()) {
                const glm::vec3 ground = game.Grid().CellCenter(enemy.airdropCell);
                const float progress = 1.0F - enemy.airdropRemaining / Game::kAirdropSeconds;
                const float outerR = 0.42F;
                const float innerR = glm::mix(0.40F, 0.14F, progress);
                const glm::vec4 warnOuter{1.00F, 0.28F, 0.12F, 1.0F};
                const glm::vec4 warnInner{1.00F, 0.72F, 0.20F, 1.0F};
                const glm::mat4 baseRing = glm::rotate(
                    glm::translate(glm::mat4{1.0F}, {ground.x, ground.y + 0.045F, ground.z}),
                    progress * 1.6F, {0.0F, 1.0F, 0.0F});
                for (int side = 0; side < 4; ++side) {
                    const float ang = side * 1.5707963F;
                    const glm::mat4 outerBar = glm::scale(
                        glm::translate(glm::rotate(baseRing, ang, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, outerR}),
                        {outerR * 2.0F, 0.042F, 0.055F});
                    DrawMesh(m_cube, outerBar, warnOuter);
                    const glm::mat4 innerBar = glm::scale(
                        glm::translate(glm::rotate(baseRing, ang + 0.785398F, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, innerR}),
                        {innerR * 2.0F, 0.036F, 0.042F});
                    DrawMesh(m_cube, innerBar, warnInner);
                }
                const float beamH = std::max(0.10F, enemy.position.y - ground.y);
                DrawBox({ground.x, ground.y + beamH * 0.5F, ground.z},
                        {0.055F, beamH, 0.055F}, {1.00F, 0.44F, 0.16F, 1.0F});
            }
            if (!enemy.isFlying) continue;
            const auto pos = game.EnemyDisplayPosition(enemy);
            const float bob = 0.10F * std::sin(static_cast<float>(game.GetEnvironment().AnimationTime()) * 3.8F +
                                               static_cast<float>(enemy.id) * 1.1F);
            const float haloY = pos.y + bob - 0.06F;
            const float r = 0.28F * enemy.visualScale;
            const glm::mat4 haloBase = glm::rotate(glm::translate(glm::mat4{1.0F}, {pos.x, haloY, pos.z}),
                                                   -spin * 1.8F + static_cast<float>(enemy.id), {0.0F, 1.0F, 0.0F});
            for (int side = 0; side < 4; ++side) {
                const glm::mat4 seg = glm::scale(
                    glm::translate(glm::rotate(haloBase, side * 1.5707963F, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, r}),
                    {r * 1.9F, 0.032F, 0.032F});
                DrawMesh(m_cube, seg, {0.22F, 0.95F, 1.00F, 1.0F});
            }
        }
        m_shader.SetFloat("uEmission", 0.0F);
    }
    if (settings.ltc.enabled && settings.ltc.demo && !settings.ltc.viewOnly) {
        const auto vertical = LtcAreaLights::kDemoVertical;
        auto model = glm::translate(glm::mat4{1}, LtcAreaLights::kDemoCenter);
        model = glm::rotate(model, std::atan2(vertical.z, vertical.y), {1, 0, 0});
        model = glm::scale(model, {2.0F * LtcAreaLights::kDemoHorizontal.x * settings.ltc.panelSize,
                                   2.0F * glm::length(vertical) * settings.ltc.panelSize, 0.035F});
        m_shader.SetFloat("uEmission", 1.0F);
        const auto color = LtcAreaLights::kDemoColor * std::min(5.0F, settings.ltc.panelPower * settings.ltc.intensity * 0.30F);
        DrawMesh(m_cube, model, {color, 1});
        m_shader.SetFloat("uEmission", 0.0F);
    }
    DrawDrones(nullptr, settings.pbr.enabled, false);
    DrawArrows(settings.pbr.enabled);
    for (const Game::Projectile& projectile : game.Projectiles()) {
        if ((projectile.arrowVisualId == 0 && !settings.combatVfx.enabled) ||
            (projectile.arrowVisualId != 0 && !m_gallery.FindArrowItem(projectile.arrowKind))) {
            DrawBox(projectile.position, glm::vec3{0.16F}, {1.0F, 0.85F, 0.25F, 1.0F});
        }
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

void SceneRenderer::DrawGateMarkers(const Game& game, const Shader* depth, float alpha) const {
    const auto& grid = game.Grid();
    const float anim = game.GetEnvironment().AnimationTime();
    const glm::vec3 groundColor{0.949F, 0.282F, 0.357F}; // #F2485B crimson
    const glm::vec3 airColor{1.000F, 0.478F, 0.220F};    // #FF7A38 orange-violet
    const glm::vec3 goalColor{0.169F, 0.737F, 0.910F};   // #2BBCE8 electric cyan
    const auto drawGate = [&](glm::vec3 center, glm::vec3 color, bool air, float spin) {
        glm::mat4 model = glm::translate(glm::mat4{1.0F}, center);
        if (air) model = glm::rotate(model, spin, {0.0F, 1.0F, 0.0F});
        if (!depth) m_shader.SetFloat("uEmission", 0.10F);
        DrawMesh(m_hollowGateFrame, model, glm::vec4{color, alpha}, depth);
        if (!depth) {
            m_shader.SetFloat("uEmission", 1.85F);
            const glm::mat4 core = glm::rotate(glm::translate(model, {0.0F, 0.02F, 0.0F}),
                                               spin * 1.9F, {0.0F, 1.0F, 0.0F});
            DrawMesh(m_hollowGateCore, core, glm::vec4{glm::min(color * 1.25F + 0.05F, glm::vec3{1.0F}), alpha},
                     depth);
            m_shader.SetFloat("uEmission", 0.0F);
        }
    };
    for (const auto spawn : game.GroundSpawns()) {
        if (!grid.Contains(spawn)) continue;
        const glm::vec3 center = grid.CellCenter(spawn) + glm::vec3{0.0F, 0.43F, 0.0F};
        drawGate(center, groundColor, false, 0.0F);
    }
    for (const auto airCell : game.AirSpawns()) {
        if (!grid.Contains(airCell)) continue;
        const glm::vec3 c = grid.CellCenter(airCell);
        const float bob = 0.05F * std::sin(anim * 2.3F);
        const float centerY = game.FlyingCruiseHeight(c.x, c.z) - 0.34F + bob;
        drawGate({c.x, centerY, c.z}, airColor, true, anim * 0.7F);
        const float beamBottom = c.y + 0.03F;
        const float beamTop = centerY - 0.43F;
        if (beamTop > beamBottom) {
            const float h = beamTop - beamBottom;
            DrawBox({c.x, beamBottom + h * 0.5F, c.z}, {0.032F, h, 0.032F},
                    glm::vec4{airColor * 0.78F, alpha}, depth);
        }
    }
    for (const auto goalCell : game.Goals()) {
        if (!grid.Contains(goalCell)) continue;
        const glm::vec3 center = grid.CellCenter(goalCell) + glm::vec3{0.0F, 0.43F, 0.0F};
        drawGate(center, goalColor, false, 0.0F);
    }
}

void SceneRenderer::DrawGateHoverPreview(const MapGrid& grid, TileCoord cell, int markerKind) const {
    if (!grid.Contains(cell)) return;
    const glm::vec3 color = markerKind == 1 ? glm::vec3{1.000F, 0.478F, 0.220F}
                           : markerKind == 2 ? glm::vec3{0.169F, 0.737F, 0.910F}
                                             : glm::vec3{0.949F, 0.282F, 0.357F};
    const float y = grid.CellCenter(cell).y + 0.43F + (markerKind == 1 ? 0.55F : 0.0F);
    const glm::mat4 model = glm::translate(glm::mat4{1.0F},
                                           glm::vec3{grid.CellCenter(cell).x, y, grid.CellCenter(cell).z});
    m_shader.SetFloat("uEmission", 0.55F);
    DrawMesh(m_hollowGateFrame, model, glm::vec4{color, 0.52F});
    m_shader.SetFloat("uEmission", 1.4F);
    DrawMesh(m_hollowGateCore, model, glm::vec4{glm::min(color * 1.3F, glm::vec3{1.0F}), 0.68F});
    m_shader.SetFloat("uEmission", 0.0F);
}

void SceneRenderer::DrawGalleryModels(const Shader* depth, bool pbr) const {
    if (!m_gallery.Active() || m_gallery.Items().empty()) return;
    if (depth != nullptr) {
        DrawBox(m_gallery.PlatformCenter(), m_gallery.PlatformSize(), glm::vec4{1.0F}, depth);
        m_gallery.DrawShadow(*depth, m_pbr.Materials());
        return;
    }
    if (pbr) m_pbr.Materials().Bind(m_shader, Surface::Box);
    DrawBox(m_gallery.PlatformCenter(), m_gallery.PlatformSize(),
            glm::vec4{0.055F, 0.070F, 0.090F, 1.0F});
    DrawBox(m_gallery.PlatformCenter() + glm::vec3{0.0F, 0.085F, 0.0F},
            {m_gallery.PlatformSize().x, 0.012F, m_gallery.PlatformSize().z},
            glm::vec4{0.06F, 0.26F, 0.34F, 1.0F});
    m_gallery.Draw(m_shader, m_pbr.Materials(), pbr);
}

// Gameplay overlays share one layer above water and below portals and WBOIT.
void SceneRenderer::DrawGroundHints(const Game& game, const Deployment& deployment,
                                    std::optional<TileCoord> hoveredCell, bool showDeploymentHints) const {
    DrawResonance(game);
    const float alpha = 0.20F + 0.07F * std::sin(game.GetEnvironment().AnimationTime() * 3.0F);
    for (const auto& tower : game.Towers()) {
        if (game.TowerFloor(tower) == TileEffect::Heal) {
            const auto top = game.TowerBase(tower.placement.cell) + glm::vec3{0.0F, 0.012F, 0.0F};
            DrawTileOverlay(top, game.Grid().TileHalfWidth() * 2.0F, {0.49F, 1.0F, 0.64F, alpha});
        }
    }
    if (!showDeploymentHints) {
        return;
    }
    if (deployment.Stage() == DeploymentStage::InspectingTower) {
        if (const auto inspected = deployment.InspectedCell()) {
            if (const auto* tower = game.FindTower(*inspected); tower && tower->m1Combat) {
                const bool skill = tower->combat.skillActive || tower->combat.state == td::TowerState::SkillStart;
                const auto mode = td::EffectiveTowerMode(tower->cls, skill ? tower->combat.activeSkillMode : tower->combat.mode);
                const bool dormant = tower->cls == td::TowerClass::Guard && !skill;
                DrawClassRange(game, tower->placement, tower->cls, mode, skill, dormant, false);
            }
        }
        return;
    }
    if (const auto cls = deployment.Class()) {
        const auto locked = deployment.Locked();
        if (!locked && !hoveredCell) {
            return;
        }
        const TowerPlacement preview = locked ? *locked
            : TowerPlacement{*hoveredCell, TowerPreset::Line, Facing::North};
        const bool legal = game.CheckPlacementM1(preview.cell, *cls) == Game::Placement::Allowed;
        const MapGrid& grid = game.Grid();
        const float width = 2.0F * grid.TileHalfWidth();
        const glm::vec3 tileTop = game.TowerBase(preview.cell);
        if (legal) {
            DrawClassRange(game, preview, *cls, td::TowerMode::Default, false,
                           *cls == td::TowerClass::Guard, locked.has_value());
        } else {
            DrawTileFrame(tileTop + glm::vec3{0.0F, 0.026F, 0.0F}, width,
                          {0.96F, 0.20F, 0.22F, 0.36F}, {1.00F, 0.36F, 0.36F, 0.92F}, 0.09F);
        }
    }
}

void SceneRenderer::DrawTransparent(const Game& game, const Camera& camera, const Deployment& deployment,
                                    std::optional<TileCoord> hoveredCell, bool showDeploymentHints,
                                    const glm::mat4& view, const glm::mat4& projection,
                                    const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                    const BeatFrame& beat, int framebufferHeight, const RenderSettings& settings,
                                    GLuint& sceneDepthCopy, GpuTimer& timer) {
    const auto& environment = game.GetEnvironment();
    const auto& pbr = settings.pbr;
    if (!settings.ssr.Inspect()) {
        const bool hasRangeHint = showDeploymentHints &&
            (deployment.Class().has_value() || deployment.Stage() == DeploymentStage::InspectingTower);
        if (hasRangeHint) m_pipeline.SetReactiveOutput(true);
        DrawGroundHints(game, deployment, hoveredCell, showDeploymentHints);
        if (hasRangeHint) m_pipeline.SetReactiveOutput(false);
    }
    if (!game.Portals().empty() && !settings.ssr.Inspect() && pbr.debugView == 0) {
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        m_pipeline.SetReactiveOutput(true);
        DrawPortalSurfaces(game, viewProjection, unjitteredViewProj, settings);
        // Portals write depth. Lazily refresh once for later transparent and post passes.
        sceneDepthCopy = 0;
        m_pipeline.SetReactiveOutput(false);
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        m_shader.Use();
    }

    const auto& vfx = settings.combatVfx;
    const bool showCombat = !settings.ssr.Inspect() && pbr.debugView == 0;
    m_vfx.Update(game, vfx.enabled, m_terrainTexture, m_gridTransform);
    timer.Mark(GpuTimer::VfxComputeEnd);
    const bool frost = showCombat && std::any_of(game.Towers().begin(), game.Towers().end(),
                                               [](const auto& tower) { return tower.IsFrozen(); });
    const bool hasFungi = showCombat && !game.Level().fungiProps.empty() &&
                          (m_staticAssets.mushroomJelly || m_staticAssets.mushroomGlass);
    const bool effects = showCombat && vfx.enabled && (m_vfx.ParticleCount() || m_vfx.EffectCount());
    const bool iceProps = showCombat && HasIceProps(game);
    const bool frozenEnemy = showCombat && std::any_of(game.Enemies().begin(), game.Enemies().end(),
        [](const auto& enemy) { return enemy.health > 0 && !enemy.inStasis && enemy.freezeRemaining > 0.0F; });
    const bool markedEnemy = showCombat && std::any_of(game.Enemies().begin(), game.Enemies().end(),
        [](const auto& enemy) {
            return enemy.health > 0 && !enemy.inStasis &&
                   (enemy.HasBounty() || enemy.prayer.remainingTime > 0.0F || enemy.stunnedRemaining > 0.0F ||
                    enemy.slowedRemaining > 0.0F || enemy.IsFrozen() || enemy.originiumTickRemaining >= 0.0F ||
                    enemy.silenced || enemy.isBossOrUnstoppable || enemy.deathrattle != DeathrattleKind::None ||
                    enemy.selfBleedPctPerSec > 0.0F || enemy.IsStealthed() || enemy.openingStrikeAvailable ||
                    enemy.executeTargetCell.has_value() ||
                    (enemy.refractionResistBonus > 0 && !enemy.refractionBroken) ||
                    enemy.breachProgress > 0.0F || enemy.overloadWarmupSeconds > 0.0F ||
                    enemy.HasHitCountHp() || enemy.carrierCapacity > 0 || enemy.unblockable ||
                    enemy.totemAura != TotemAuraKind::None || enemy.auraHasteApplied > 0.0F ||
                    enemy.auraDeflectActive);
        });
    const bool towerGlass = showCombat && std::any_of(m_m1TowerVisuals.begin(), m_m1TowerVisuals.end(),
        [](const auto& entry) { return entry.second.translucent; });
    const bool socketDraws = showCombat && m_vfx.HasSocketDraws();
    const bool damagedObstacle = showCombat && (
        std::any_of(game.BreachableRocks().begin(), game.BreachableRocks().end(),
            [](const auto& rock) { return rock.health > 0 && rock.maxHealth > 0 && rock.health < rock.maxHealth; }) ||
        std::any_of(game.Pillars().begin(), game.Pillars().end(),
            [](const auto& pillar) { return !pillar.collapsed && pillar.health == 0; }));
    const bool socketRings = showCombat &&
        (damagedObstacle || std::any_of(game.Towers().begin(), game.Towers().end(), [](const auto& tower) {
            if (tower.combat.emeraldVeilSec > 0.0F || tower.IsBurning()) return true;
            if (!tower.m1Combat) return false;
            if (tower.combat.state == td::TowerState::Morphing || td::CanActivateSkill(tower.combat)) return true;
            if (tower.combat.skillActive &&
                (tower.cls == td::TowerClass::Sniper || tower.cls == td::TowerClass::Caster ||
                 tower.cls == td::TowerClass::Guard)) return true;
            return tower.cls == td::TowerClass::Specialist &&
                   tower.combat.state == td::TowerState::SkillStart && tower.combat.animTimeSec < td::FrameToSec(9);
        }) || std::any_of(game.GetCombatVisualEvents().begin(), game.GetCombatVisualEvents().end(),
            [&game](const auto& event) {
                return event.kind != td::CombatVfxKind::MedicHealBeam &&
                       event.kind != td::CombatVfxKind::CasterSkillBeam &&
                       event.kind != td::CombatVfxKind::SniperPierceBeam &&
                       event.kind != td::CombatVfxKind::GuardSwordWave &&
                       event.kind != td::CombatVfxKind::EnemyRangedShot &&
                       event.kind != td::CombatVfxKind::EnemyOpeningStrike &&
                       VisualEventActive(event, game.SimTime());
            }));
    const bool snapshotGlass = showCombat && (markedEnemy || m_snapshotVisuals.dronesDeployed ||
        !m_snapshotVisuals.m_goldenTileSnaps.empty() || !m_snapshotVisuals.m_steedSnaps.empty() || socketRings);
    const bool hasBackdropHolograms = showCombat && m_backdrop.HasHologramSurfaces();
    const bool oit = vfx.wboit && settings.UsesHdr() &&
        (frost || effects || hasFungi || iceProps || towerGlass || frozenEnemy || snapshotGlass ||
         socketDraws || hasBackdropHolograms);
    const bool newIce = frozenEnemy || ((frost || iceProps) && (oit || vfx.refraction || iceProps));
    if ((effects || newIce || hasFungi) && sceneDepthCopy == 0) sceneDepthCopy = m_pipeline.CopySceneDepth(settings.UsesHdr());
    const GLuint colorCopy = ((newIce && vfx.refraction) || hasFungi) && settings.UsesHdr()
        ? m_pipeline.CopySceneColor(false) : 0;

    if (oit) {
        timer.Mark(GpuTimer::WboitStart);
        const GLuint depth = settings.path == RenderPath::DeferredPbr ? m_pipeline.GBufferDepth() : m_pipeline.SceneDepth();
        m_vfx.BeginOit(m_pipeline.Size(), depth, m_pipeline.ReactiveMask());
    } else if (newIce || effects || hasFungi || towerGlass || snapshotGlass || socketDraws || hasBackdropHolograms) {
        m_pipeline.SetReactiveOutput(true);
    }
    if (newIce) {
        const bool cull = glIsEnabled(GL_CULL_FACE) != GL_FALSE;
        glEnable(GL_CULL_FACE);
        const auto& ice = m_vfx.Ice(viewProjection, camera.Position(), m_shadowMap.LightDirection(),
                                   colorCopy, sceneDepthCopy, oit, vfx);
        ice.SetVec3("uIceTint", glm::vec3{1.0F});
        for (const auto& tower : game.Towers()) {
            if (!tower.IsFrozen()) continue;
            const auto model = PlacedTowerFrame(game, tower, beat);
            ice.SetMat4("uModel", model);
            ice.SetMat3("uNormal", glm::inverseTranspose(glm::mat3(model)));
            m_iceShell.Draw();
        }
        if (iceProps) DrawIceProps(game, ice);
        for (std::size_t i = 0; frozenEnemy && i < game.Enemies().size(); ++i) {
            const auto& enemy = game.Enemies()[i];
            if (enemy.health <= 0 || enemy.inStasis || enemy.freezeRemaining <= 0.0F) continue;
            const float fade = glm::smoothstep(0.0F, 0.15F, enemy.freezeRemaining);
            const float width = 2.85F * Game::kEnemyHalfWidth * enemy.visualScale;
            glm::vec3 size{width, 0.78F * enemy.visualScale, width};
            const auto& pose = m_enemyPoses[i];
            glm::vec3 feet = glm::vec3{EnemyFrame(game, enemy, beat, HasSkinnedEnemy())[3]};
            if (pose.mesh) {
                const auto low = pose.mesh->BoundsMin();
                const auto high = pose.mesh->BoundsMax();
                const auto center = (low + high) * 0.5F;
                feet = glm::vec3(pose.model * glm::vec4{center.x, low.y, center.z, 1.0F});
                const glm::vec3 scale{glm::length(glm::vec3{pose.model[0]}),
                                      glm::length(glm::vec3{pose.model[1]}),
                                      glm::length(glm::vec3{pose.model[2]})};
                const auto extent = (high - low) * scale;
                const float diameter = glm::length(glm::vec2{extent.x, extent.z}) * 1.30F;
                size = glm::max(size, glm::vec3{diameter, extent.y * 1.16F, diameter});
            }
            feet.y += pose.lift + (1.0F - fade) * size.y * 0.24F;
            const auto model = glm::scale(glm::translate(glm::mat4{1.0F}, feet),
                                          size * glm::mix(0.74F, 1.0F, fade));
            ice.SetFloat("uIceOpacity", fade);
            ice.SetMat4("uModel", model);
            ice.SetMat3("uNormal", glm::inverseTranspose(glm::mat3(model)));
            m_iceShell.Draw();
        }
        ice.SetFloat("uIceOpacity", 1.0F);
        if (!cull) glDisable(GL_CULL_FACE);
        if (vfx.refraction && colorCopy != 0 && sceneDepthCopy != 0) glBindTextures(4, 2, nullptr);
    }
    if (hasFungi) {
        DrawFungiTranslucent(game, camera, viewProjection, beat, settings, colorCopy, sceneDepthCopy, oit);
    }
    if (hasBackdropHolograms) {
        m_backdrop.DrawHolograms(viewProjection, camera.Position(), m_shadowMap.LightDirection(),
                                 m_pbr.SunRadiance(settings.pbr), environment.AnimationTime(),
                                 m_pbr.Materials(), oit);
    }
    if (effects) m_vfx.Draw(view, projection, camera.Position(), sceneDepthCopy, oit, vfx.glow);
    if (towerGlass || snapshotGlass) DrawTranslucentTowers(game, beat, settings, view, oit);
    if (socketDraws) {
        const float simDt = m_hasPrevFrame && !game.IsPaused() ? game.SimTime() - m_prevAnimTime : 0.0F;
        const glm::vec3 right{view[0][0], view[1][0], view[2][0]};
        m_vfx.DrawSockets(viewProjection, camera.Position(), right, oit, simDt, game.SimTime(),
                          game.GetEnvironment().WindAt({0, 0}));
    }
    if (oit) {
        m_vfx.Resolve(m_pipeline.SceneFramebuffer());
    } else {
        if (newIce || effects || hasFungi || towerGlass || snapshotGlass || socketDraws || hasBackdropHolograms) {
            m_pipeline.SetReactiveOutput(false);
        }
        timer.Mark(GpuTimer::WboitStart);
    }
    timer.Mark(GpuTimer::WboitEnd);

    if (frost && !newIce) {
        m_shader.Use();
        const bool pbrIce = pbr.enabled && pbr.debugView == 0;
        if (pbrIce) {
            // The simple ice-shell fallback still shades locally when WBOIT/refraction are off.
            m_shadowMap.ConfigureLighting(m_shader, settings.shadows);
            m_lights.Configure(m_shader);
            m_ltc.Configure(m_shader, settings.ltc);
            m_shader.SetInt("uSpotShadowsEnabled", 0);
            m_pbr.Configure(m_shader, pbr);
            m_pbr.Materials().Bind(m_shader, Surface::Ice);
            m_shader.SetInt("uLit", 1);
        }
        DrawIceShells(game, beat);
        if (pbrIce) {
            m_shader.SetInt("uLit", 0);
            m_shader.SetInt("uPbr", 0);
        }
    }
    if (m_gallery.Active()) {
        m_shader.Use();
        m_shader.SetInt("uPbr", pbr.enabled ? 1 : 0);
        m_shader.SetInt("uWriteGBuffer", 0);
        m_shader.SetInt("uLit", 1);
        m_shader.SetInt("uGlowObject", 0);
        m_shadowMap.ConfigureLighting(m_shader, settings.shadows);
        m_lights.Configure(m_shader);
        m_ltc.Configure(m_shader, settings.ltc);
        m_pbr.Configure(m_shader, pbr);
        m_gallery.DrawTransparent(m_shader, m_pbr.Materials(), pbr.enabled);
    }
    timer.Mark(GpuTimer::TransparentEnd);

    const auto preset = game.Level().defaultAtmosphere.preset;
    const auto weather = VisualWeather(preset, environment.State());
    auto particles = settings.particles;
    if (preset != AtmospherePreset::Legacy) particles.mode = ParticleMode::GpuCompute;
    if (weather == WeatherKind::Embers) particles.count = ParticleSettings::kMinCount;
    float weatherOpacity = 1.0F;
    if (preset == AtmospherePreset::FrozenTundra && weather == WeatherKind::Snow) {
        // Refined fine sub-arctic drifting snow crystals: translucent micro-flakes without polka-dot visual clutter.
        particles.count = std::min(particles.count, 1800);
        particles.size *= 0.36F;
        particles.emissiveBoost = 0.85F;
        weatherOpacity = 0.66F;
    }
    const float snowWeight = std::clamp(game.GetSnowSkillWeight(), 0.0F, 1.0F);
    const auto snowWeather = snowWeight > 0.0F ? WeatherKind::Snow : WeatherKind::None;
    auto snowParticles = settings.particles;
    snowParticles.mode = ParticleMode::GpuCompute;
    snowParticles.count = std::min(snowParticles.count, 2400);
    // 2.5K snow legibility: refine flake size, opacity & cool-ice contrast without raising particle count.
    snowParticles.size *= 0.88F;
    snowParticles.emissiveBoost = 1.18F;
    if (!settings.ssr.Inspect()) {
        m_particles.Simulate(environment, game.Grid(), particles, weather);
        m_prayerSnow.Simulate(environment, game.Grid(), snowParticles, snowWeather);
    }
    timer.Mark(GpuTimer::ParticleComputeEnd);

    if (!settings.ssr.Inspect()) {
        const bool drawCloudVeils = m_backdrop.HasCloudVeilSurfaces() && settings.pbr.debugView == 0;
        if (sceneDepthCopy == 0 &&
            (drawCloudVeils || (particles.softParticles &&
            (particles.mode == ParticleMode::GpuCompute || snowWeather == WeatherKind::Snow)))) {
            sceneDepthCopy = m_pipeline.CopySceneDepth(settings.UsesHdr());
        }
        m_pipeline.SetReactiveOutput(true);
        if (drawCloudVeils && sceneDepthCopy != 0) {
            m_backdrop.DrawCloudVeils(viewProjection, projection, camera.Position(),
                                      m_shadowMap.LightDirection(), environment.AnimationTime(),
                                      sceneDepthCopy);
        }
        m_particles.Draw(environment, game.Grid(), camera, projection, viewProjection,
                         framebufferHeight, sceneDepthCopy, particles, weather, weatherOpacity,
                         m_shadowMap.LightDirection());
        m_prayerSnow.Draw(environment, game.Grid(), camera, projection, viewProjection,
                           framebufferHeight, sceneDepthCopy, snowParticles, snowWeather, 0.94F * snowWeight,
                           m_shadowMap.LightDirection());
        m_pipeline.SetReactiveOutput(false);
    }
    timer.Mark(GpuTimer::ParticleDrawEnd);
}

void SceneRenderer::DrawTranslucentTowers(const Game& game, const BeatFrame& beat,
                                          const RenderSettings& settings, const glm::mat4& view, bool oit) const {
    GLint previousProgram = 0;
    GLint previousVao = 0;
    GLint previousTerrain = 0;
    GLint previousActiveTexture = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTerrain);
    glActiveTexture(static_cast<GLenum>(previousActiveTexture));
    const bool cull = glIsEnabled(GL_CULL_FACE) != GL_FALSE;
    glDisable(GL_CULL_FACE);
    glBindTextureUnit(0, m_terrainTexture);
    m_shader.Use();
    m_shader.SetInt("uPbr", settings.pbr.enabled);
    m_shader.SetInt("uWriteGBuffer", 0);
    m_shader.SetInt("uLit", 1);
    m_shader.SetInt("uGlowObject", 0);
    m_shader.SetInt("uTowerTransparency", 1);
    m_shader.SetInt("uTowerOit", oit);
    m_shader.SetVec4("uTint", glm::vec4{1.0F});
    m_shader.SetFloat("uEmission", 0.0F);
    m_shader.SetFloat("uLighten", 0.0F);
    m_shader.SetFloat("uLightenLift", 0.0F);
    m_shader.SetFloat("uPrevLightenLift", 0.0F);
    m_shadowMap.ConfigureLighting(m_shader, settings.shadows);
    m_lights.Configure(m_shader);
    m_ltc.Configure(m_shader, settings.ltc);
    m_pbr.Configure(m_shader, settings.pbr);
    for (const auto& tower : game.Towers()) {
        if (!tower.m1Combat) continue;
        const auto pose = m_m1TowerVisuals.find(tower.combat.id);
        if (pose == m_m1TowerVisuals.end() || !pose->second.translucent) continue;
        const auto* item = m_gallery.FindClassItem(tower.cls);
        const auto& world = pose->second.world;
        const auto tint = SocketMaterialTint(tower, pose->second.modeBlend, game.SimTime());
        const auto& parts = item->rig.Geometry().Parts();
        const int partCount = std::min(item->mesh->PartCount(), static_cast<int>(parts.size()));
        const glm::mat4 base = PlacedTowerFrame(game, tower, beat);
        m_shader.SetFloat("uHitFlash", HitFlash(tower.hitFlashRemaining));
        for (int part = 0; part < partCount; ++part) {
            const auto index = static_cast<std::size_t>(part);
            if (parts[index].factors.baseColor.a >= 0.99F) continue;
            if (!item->droneDockPartBits.empty() && (item->droneDockPartBits[index] & pose->second.deployedDocks)) continue;
            if (item->bowStringParts[index] || (item->bakedRibbonParts[index] & pose->second.physicalRibbons)) continue;
            const int node = item->rig.PartNodes()[index];
            const glm::mat4 model = node >= 0 && static_cast<std::size_t>(node) < world.size()
                ? base * world[static_cast<std::size_t>(node)] : base;
            m_shader.SetMat4("uModel", model);
            m_shader.SetMat4("uPrevModel", model);
            m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
            m_shader.SetVec4("uModeEmission", item->socketGlowParts[index] ? tint : glm::vec4{0.0F});
            item->mesh->DrawSubPart(part, m_shader, m_pbr.Materials(), settings.pbr.enabled);
        }
    }
    m_shader.SetFloat("uHitFlash", 0.0F);
    m_shader.SetVec4("uModeEmission", glm::vec4{0.0F});
    DrawDrones(nullptr, settings.pbr.enabled, true);
    DrawSnapshotTransparency(game, beat, view);
    m_shader.SetInt("uTowerTransparency", 0);
    m_shader.SetInt("uTowerOit", 0);
    m_shader.SetFloat("uHitFlash", 0.0F);
    m_shader.SetInt("uLit", 0);
    glBindTextureUnit(0, static_cast<GLuint>(previousTerrain));
    if (cull) glEnable(GL_CULL_FACE);
    glBindVertexArray(static_cast<GLuint>(previousVao));
    glUseProgram(static_cast<GLuint>(previousProgram));
}

void SceneRenderer::DrawDrones(const Shader* depth, bool pbr, bool glass) const {
    const auto& visuals = m_snapshotVisuals;
    if (!visuals.dronesDeployed) return;
    const auto* item = m_gallery.FindDroneItem();
    if (!item) return;
    const Shader& shader = depth ? *depth : m_shader;
    const bool cull = glIsEnabled(GL_CULL_FACE) != GL_FALSE;
    glDisable(GL_CULL_FACE);
    if (!depth) {
        shader.SetInt("uLit", 1);
        shader.SetInt("uGlowObject", 0);
        shader.SetVec4("uTint", glm::vec4{1.0F, 1.0F, 1.0F, glass ? 0.70F : 1.0F});
    }
    const auto stride = visuals.droneScratch.size();
    const auto& nodes = item->rig.PartNodes();
    for (std::size_t i = 0; i < visuals.m_droneSnaps.size(); ++i) {
        const auto& snap = visuals.m_droneSnaps[i];
        if (!snap.deployed || i >= visuals.droneRoots.size()) continue;
        const glm::mat4& base = visuals.droneRoots[i];
        const glm::mat4& prevBase = i < visuals.dronePrevRoots.size() ? visuals.dronePrevRoots[i] : base;
        const auto* world = visuals.droneWorld.data() + i * stride;
        if (!depth) {
            const float stacks = static_cast<float>(snap.rampStacks) / 5.0F;
            const float skillBoost = snap.skillActive ? 0.55F : 0.0F;
            const glm::vec3 glowCol = snap.focusMode
                ? (glass ? glm::vec3{0.68F, 0.18F, 1.65F} : glm::vec3{0.32F, 0.08F, 0.72F})
                : (glass ? glm::vec3{0.28F, 0.78F, 1.55F} : glm::vec3{0.14F, 0.36F, 0.72F});
            shader.SetVec3("uCombatEmission", (stacks + skillBoost) * glowCol);
        }
        for (int part = 0; part < item->mesh->PartCount(); ++part) {
            const auto index = static_cast<std::size_t>(part);
            if (item->droneGlassParts[index] != glass) continue;
            const auto& nodeLocal = world[static_cast<std::size_t>(nodes[index])];
            const auto model = base * nodeLocal;
            shader.SetMat4("uModel", model);
            if (!depth) {
                shader.SetMat4("uPrevModel", prevBase * nodeLocal);
                shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
            }
            item->mesh->DrawSubPart(part, shader, m_pbr.Materials(), pbr);
        }
    }
    if (!depth) shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
    if (cull) glEnable(GL_CULL_FACE);
}

void SceneRenderer::DrawArrows(bool pbr) const {
    if (m_snapshotVisuals.arrows.empty()) return;
    m_shader.SetInt("uLit", 1);
    m_shader.SetInt("uGlowObject", 0);
    for (const auto& arrow : m_snapshotVisuals.arrows) {
        const auto* item = m_gallery.FindArrowItem(arrow.kind);
        if (!item) continue;
        const bool charged = arrow.kind == td::SniperArrowKind::Charged;
        const bool triple = arrow.kind == td::SniperArrowKind::Triple;
        const glm::vec3 tint = triple ? glm::vec3{0.69F, 0.49F, 1.0F} : glm::vec3{0.59F, 0.88F, 1.0F};
        m_shader.SetVec3("uCombatEmission", tint * (charged ? 1.45F : 0.70F));
        m_shader.SetVec4("uTint", glm::vec4{tint, 1.0F});
        const int spread = triple ? 1 : 0;
        for (int lane = -spread; lane <= spread; ++lane) {
            const float side = static_cast<float>(lane);
            const auto offset = glm::rotate(glm::translate(glm::mat4{1.0F}, {0.085F * side, 0.0F, 0.0F}),
                                            0.14F * side, glm::vec3{0, 1, 0});
            for (int part = 0; part < item->mesh->PartCount(); ++part) {
                const int node = item->rig.PartNodes()[static_cast<std::size_t>(part)];
                const auto local = offset * item->restWorld[static_cast<std::size_t>(node)];
                const auto model = arrow.model * local;
                m_shader.SetMat4("uModel", model);
                m_shader.SetMat4("uPrevModel", arrow.previous * local);
                m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
                item->mesh->DrawSubPart(part, m_shader, m_pbr.Materials(), pbr);
            }
        }
    }
    m_shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
}

void SceneRenderer::DrawSnapshotTransparency(const Game& game, const BeatFrame& beat,
                                              const glm::mat4& view) const {
    const float now = game.GetEnvironment().AnimationTime();
    const auto& grid = game.Grid();
    m_shader.SetInt("uCombatFlat", 1);
    for (const auto& tile : m_snapshotVisuals.m_goldenTileSnaps) {
        const TileCoord cell{tile.cellX, tile.cellZ};
        if (!grid.Contains(cell) || grid.At(cell).kind == TileKind::Void) continue;
        auto point = grid.CellCenter(cell);
        point.y = tile.tileHeight + 0.025F;
        const float fade = tile.lingering ? tile.lingerRatio : 1.0F;
        const float breath = 0.84F + 0.16F * std::sin(now * 1.8F + 0.19F * static_cast<float>(cell.x + cell.z));
        m_shader.SetVec3("uCombatEmission", glm::vec3{0.32F, 0.15F, 0.017F} * (fade * breath));
        const auto model = glm::scale(glm::translate(glm::mat4{1.0F}, point), glm::vec3{0.49F * grid.TileSize()});
        DrawMesh(m_goldenHex, model, {1.0F, 0.59F, 0.14F, 0.53F * fade});
    }
    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Vanguard)) {
        // Holographic Fresnel mode (uCombatFlat = 2) separates overlapping steeds into crisp silhouettes.
        m_shader.SetInt("uCombatFlat", 2);
        const std::size_t steedStride = m_snapshotVisuals.steedScratch.size();
        const std::size_t count = std::min(m_snapshotVisuals.m_steedSnaps.size(), m_snapshotVisuals.steedRoots.size());
        for (std::size_t s = 0; s < count; ++s) {
            const auto& steed = m_snapshotVisuals.m_steedSnaps[s];
            const float fade = glm::smoothstep(0.0F, 0.25F, steed.lifeRatio);
            const glm::mat4& base = m_snapshotVisuals.steedRoots[s];
            const glm::mat4& prevBase = s < m_snapshotVisuals.steedPrevRoots.size() ? m_snapshotVisuals.steedPrevRoots[s] : base;
            // Stratified lead-to-tail palette prevents 4 horses stacking into a single white bloom mass.
            const float tier = steed.isSkillSteed ? static_cast<float>(steed.horseIndex) / 3.0F : 0.0F;
            const glm::vec3 coreCol = glm::mix(glm::vec3{0.18F, 0.62F, 0.98F}, glm::vec3{0.08F, 0.28F, 0.78F}, tier);
            const glm::vec3 rimCol = glm::mix(glm::vec3{0.34F, 0.92F, 1.32F}, glm::vec3{0.16F, 0.58F, 1.05F}, tier);
            const float alpha = glm::mix(0.56F, 0.40F, tier) * fade;
            m_shader.SetVec4("uTint", {coreCol, alpha});
            m_shader.SetVec3("uCombatEmission", rimCol * fade);
            const bool hasAnimatedPose = steedStride > 0 && (s + 1) * steedStride <= m_snapshotVisuals.steedWorld.size();
            const glm::mat4* poseWorld = hasAnimatedPose
                ? (m_snapshotVisuals.steedWorld.data() + s * steedStride) : nullptr;
            for (int part = 0; part < item->mesh->PartCount(); ++part) {
                const auto index = static_cast<std::size_t>(part);
                if (item->steedBaseParts[index]) continue;
                const int node = item->rig.PartNodes()[index];
                const glm::mat4& nodeLocal = (poseWorld && node >= 0 && static_cast<std::size_t>(node) < steedStride)
                    ? poseWorld[static_cast<std::size_t>(node)]
                    : item->restWorld[static_cast<std::size_t>(node)];
                const auto model = base * nodeLocal;
                m_shader.SetMat4("uModel", model);
                m_shader.SetMat4("uPrevModel", prevBase * nodeLocal);
                m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
                item->mesh->DrawSubPart(part, m_shader, m_pbr.Materials(), false);
            }
        }
        m_shader.SetInt("uCombatFlat", 1);
    }
    const glm::vec3 right{view[0][0], 0.0F, view[2][0]};
    const auto statusRing = [&](const Mesh& mesh, glm::vec3 pos, float radius, glm::vec3 color, float alpha, float yawRad = 0.0F) {
        auto m = glm::translate(glm::mat4{1.0F}, pos);
        if (std::abs(yawRad) > 1.0e-4F) m = glm::rotate(m, yawRad, glm::vec3{0.0F, 1.0F, 0.0F});
        m = glm::scale(m, glm::vec3{radius});
        m_shader.SetVec3("uCombatEmission", color * (0.45F + 0.55F * alpha));
        DrawMesh(mesh, m, glm::vec4{color, alpha});
    };
    for (const auto& enemy : game.Enemies()) {
        if (enemy.health <= 0 || enemy.inStasis) continue;
        const auto feet = glm::vec3(EnemyFrame(game, enemy, beat, HasSkinnedEnemy())[3]) +
                          glm::vec3{0.0F, LightenLift(game, enemy), 0.0F};
        const float scale = enemy.visualScale;
        const float yaw = now * 1.35F + static_cast<float>(enemy.id % 23);
        const float pulse = 0.5F + 0.5F * std::sin(now * 4.8F + static_cast<float>(enemy.id) * 0.7F);
        const auto marker = [&](glm::vec3 position, float size, glm::vec3 color, float alpha = 0.93F) {
            auto model = glm::rotate(glm::translate(glm::mat4{1.0F}, position), yaw, glm::vec3{0, 1, 0});
            model = glm::scale(model, {size, 1.28F * size, size});
            m_shader.SetVec3("uCombatEmission", color * 0.78F);
            DrawMesh(m_hollowGateCore, model, glm::vec4{color, alpha});
        };

        // ---- Tier 0..2 Ground Status Rings (strictly separated radii & heights to avoid muddying) ----
        // Tier 0 (y+0.024): Silenced (Supporter Silence prayer OR direct silence)
        if (enemy.silenced || (enemy.prayer.remainingTime > 0.0F && enemy.prayer.mode == td::PrayerMode::Silence)) {
            const float radius = std::max(0.27F, 1.28F * Game::kEnemyHalfWidth * scale);
            statusRing(m_silenceRing, feet + glm::vec3{0.0F, 0.024F, 0.0F}, radius,
                       {0.68F, 0.16F, 0.44F}, 0.80F, now * 0.65F);
        }
        // Tier 1a (y+0.030): Frozen crisp base frost rim (complements WBOIT ice shell)
        if (enemy.IsFrozen()) {
            const float fade = glm::smoothstep(0.0F, 0.15F, enemy.freezeRemaining);
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.030F, 0.0F}, 0.39F * scale,
                       {0.46F, 0.92F, 1.00F}, 0.82F * fade, -now * 0.8F);
        }
        // Tier 1b (y+0.036): Slowed icy-teal chill ring (distinct from Silence & Originium)
        if (enemy.slowedRemaining > 0.0F) {
            const float slowFade = glm::smoothstep(0.0F, 0.22F, enemy.slowedRemaining);
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.036F, 0.0F}, 0.34F * scale,
                       {0.16F, 0.78F, 0.96F}, 0.78F * slowFade, now * 1.9F);
        }
        // Tier 2 (y+0.044): Originium permanent DoT dark crimson-obsidian outer corrosion ring + etched shards
        if (enemy.originiumTickRemaining >= 0.0F) {
            const float outerR = (enemy.IsFrozen() ? 0.50F : 0.44F) * scale;
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.044F, 0.0F}, outerR,
                       {0.68F, 0.07F, 0.14F}, 0.84F, -now * 1.15F);
            for (int k = 0; k < 3; ++k) {
                const float ang = now * 1.6F + static_cast<float>(k) * 2.0944F + static_cast<float>(enemy.id);
                const glm::vec3 shardPos = feet + glm::vec3{std::cos(ang) * outerR, 0.07F + 0.025F * pulse, std::sin(ang) * outerR};
                const auto sm = glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, shardPos), -ang, glm::vec3{0, 1, 0}),
                                           glm::vec3{0.26F * scale, 0.44F * scale, 0.26F * scale});
                m_shader.SetVec3("uCombatEmission", {0.72F, 0.05F, 0.12F});
                DrawMesh(m_hollowGateCore, sm, {0.36F, 0.04F, 0.09F, 0.92F});
            }
        }

        // ---- Tier 3 Body & Archetype Procedural Visuals (E1..E11 & Boss) ----
        // Boss / Unstoppable authoritative royal crimson-gold double ring + crown
        if (enemy.isBossOrUnstoppable) {
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.050F, 0.0F}, 0.54F * scale,
                       {0.96F, 0.20F, 0.30F}, 0.88F, now * 0.85F);
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.056F, 0.0F}, 0.64F * scale,
                       {1.00F, 0.78F, 0.22F}, 0.76F, -now * 0.65F);
            marker(feet + glm::vec3{0.0F, 1.38F * scale + 0.08F, 0.0F}, 0.92F * scale, {1.00F, 0.78F, 0.22F});
        }
        // E1_Split: orbiting magenta-violet mitosis spores while unsilenced
        if (enemy.deathrattle == DeathrattleKind::Split && !enemy.silenced) {
            for (int k = 0; k < 2; ++k) {
                const float ang = now * 2.4F + static_cast<float>(k) * kPi + static_cast<float>(enemy.id);
                const glm::vec3 sp = feet + glm::vec3{std::cos(ang) * 0.34F * scale, 0.44F * scale + 0.06F * std::sin(ang),
                                                      std::sin(ang) * 0.34F * scale};
                marker(sp, 0.36F * scale, {0.94F, 0.28F, 1.00F}, 0.86F);
            }
        }
        // E1_Explode: volatile fiery-orange pulsing core (blast perimeter drawn as slim dashed/solid beam ring)
        if (enemy.deathrattle == DeathrattleKind::Explode && !enemy.silenced) {
            const float hpFrac = static_cast<float>(enemy.health) / static_cast<float>(std::max(1, enemy.MaxHealth()));
            const float urgency = 1.0F - hpFrac;
            const float fastPulse = 0.5F + 0.5F * std::sin(now * (5.5F + 9.0F * urgency));
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.042F, 0.0F}, 0.36F * scale,
                       {1.00F, 0.38F, 0.08F}, 0.65F + 0.30F * urgency, now * 1.4F);
            marker(feet + glm::vec3{0.0F, 0.58F * scale, 0.0F}, (0.48F + 0.16F * fastPulse) * scale,
                   {1.00F, 0.44F + 0.32F * fastPulse, 0.10F}, 0.92F);
        }
        // E2 Self-Bleed: crimson-scarlet berserk aura ring (intensifies as HP drops)
        if (enemy.selfBleedPctPerSec > 0.0F) {
            const float hpFrac = static_cast<float>(enemy.health) / static_cast<float>(std::max(1, enemy.MaxHealth()));
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.032F, 0.0F}, (0.31F + 0.05F * pulse) * scale,
                       {0.92F, 0.10F, 0.18F}, 0.58F + 0.32F * (1.0F - hpFrac), -now * 2.2F);
        }
        // E4 Stealth cloak veil + opening-strike lethal glint
        if (enemy.IsStealthed()) {
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.034F, 0.0F}, 0.37F * scale,
                       {0.34F, 0.24F, 0.88F}, 0.74F, now * 1.7F);
        }
        if (enemy.openingStrikeAvailable) {
            const glm::vec3 glintPos = feet + glm::vec3{0.0F, 0.72F * scale + 0.04F * pulse, 0.0F} + right * (0.22F * scale);
            marker(glintPos, 0.44F * scale, {1.00F, 0.20F, 0.48F}, 0.94F);
        }
        // E5 Execute: closing countdown ring on target tower + converging charge diamond over E5
        if (enemy.executeTargetCell) {
            const float progress = enemy.executeChargeSeconds > 1.0e-4F
                ? std::clamp(enemy.executeChargeElapsed / enemy.executeChargeSeconds, 0.0F, 1.0F) : 1.0F;
            const glm::vec3 targetBase = game.TowerBase(*enemy.executeTargetCell) + glm::vec3{0.0F, 0.068F, 0.0F};
            const float lockR = glm::mix(0.76F, 0.30F, progress);
            statusRing(m_socketRing, targetBase, lockR, {1.00F, 0.14F, 0.38F}, 0.76F + 0.20F * progress, now * 3.2F);
            statusRing(m_socketRing, targetBase + glm::vec3{0.0F, 0.014F, 0.0F}, 0.30F,
                       {1.00F, 0.78F, 0.84F}, 0.55F + 0.40F * progress, -now * 2.6F);
            marker(feet + glm::vec3{0.0F, (1.05F + 0.20F * progress) * scale, 0.0F},
                   (0.55F + 0.28F * progress) * scale, {1.00F, 0.18F, 0.44F}, 0.96F);
        }
        // E6 Refraction: twin counter-rotating iridescent cyan-violet prismatic barrier rings (Fresnel mode)
        if (enemy.refractionResistBonus > 0 && !enemy.refractionBroken) {
            m_shader.SetInt("uCombatFlat", 2);
            const glm::vec3 bodyCenter = feet + glm::vec3{0.0F, 0.44F * scale, 0.0F};
            for (int rIdx = 0; rIdx < 2; ++rIdx) {
                auto pm = glm::translate(glm::mat4{1.0F}, bodyCenter);
                pm = glm::rotate(pm, now * (rIdx == 0 ? 1.8F : -2.2F) + static_cast<float>(enemy.id), glm::vec3{0, 1, 0});
                pm = glm::rotate(pm, rIdx == 0 ? 0.62F : -0.68F, glm::vec3{1, 0, 0});
                pm = glm::scale(pm, glm::vec3{0.38F * scale});
                const glm::vec3 col = rIdx == 0 ? glm::vec3{0.34F, 0.92F, 1.00F} : glm::vec3{0.72F, 0.36F, 1.00F};
                m_shader.SetVec3("uCombatEmission", col * 1.15F);
                DrawMesh(m_socketRing, pm, {col, 0.86F});
            }
            m_shader.SetInt("uCombatFlat", 1);
        }
        // E7 Breach Hammer: heavy slam windup ring while smashing stone/box
        if (enemy.breachProgress > 0.0F) {
            const float bp = std::clamp(enemy.breachProgress / Game::kEnemyMeleeInterval, 0.0F, 1.0F);
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.052F, 0.0F}, glm::mix(0.26F, 0.56F, bp) * scale,
                       {1.00F, 0.56F, 0.14F}, 0.62F + 0.34F * bp, bp * 3.14F);
        }
        // E8 Overload: 3-stage Dormant / WarmingUp / Active progression
        if (enemy.overloadWarmupSeconds > 0.0F) {
            if (enemy.overloadState == Game::Enemy::OverloadState::Dormant) {
                statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.032F, 0.0F}, 0.33F * scale,
                           {0.32F, 0.64F, 0.96F}, 0.44F, now * 0.6F);
            } else if (enemy.overloadState == Game::Enemy::OverloadState::WarmingUp) {
                const float p = std::clamp(1.0F - enemy.overloadWarmupRemaining / enemy.overloadWarmupSeconds, 0.0F, 1.0F);
                statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.048F, 0.0F}, glm::mix(0.66F, 0.28F, p) * scale,
                           {1.00F, 0.56F, 0.12F}, 0.78F + 0.20F * p, now * 4.5F);
            } else {
                statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.048F, 0.0F}, (0.44F + 0.05F * pulse) * scale,
                           {1.00F, 0.34F, 0.06F}, 0.88F, now * 3.6F);
                statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.52F * scale, 0.0F}, 0.32F * scale,
                           {1.00F, 0.74F, 0.20F}, 0.74F, -now * 4.0F);
            }
        }
        // E9 Hit-Count Shield: orbiting geometric crystal facets whose count drops with remainingHits
        if (enemy.HasHitCountHp() && enemy.remainingHits > 0) {
            const int maxFacets = std::min(6, enemy.hitCountHp);
            const int facets = std::clamp((enemy.remainingHits * maxFacets + enemy.hitCountHp - 1) / enemy.hitCountHp, 1, maxFacets);
            const float orbitR = 0.37F * scale;
            const float orbitY = 0.46F * scale;
            for (int f = 0; f < facets; ++f) {
                const float ang = now * 2.1F + static_cast<float>(f) * (2.0F * kPi / static_cast<float>(facets));
                const glm::vec3 fp = feet + glm::vec3{std::cos(ang) * orbitR, orbitY + 0.03F * std::sin(ang * 2.0F), std::sin(ang) * orbitR};
                const auto fm = glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, fp), -ang, glm::vec3{0, 1, 0}),
                                           glm::vec3{0.34F * scale, 0.52F * scale, 0.34F * scale});
                const glm::vec3 fCol = (f & 1) ? glm::vec3{0.36F, 0.94F, 1.00F} : glm::vec3{1.00F, 0.86F, 0.36F};
                m_shader.SetVec3("uCombatEmission", fCol * 0.95F);
                DrawMesh(m_hollowGateCore, fm, {fCol, 0.92F});
            }
        }
        // E10 Armored Carrier: unblockable amber-gold clearance track + overhead cargo passenger pips
        if (enemy.carrierCapacity > 0 || enemy.unblockable) {
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.042F, 0.0F}, 0.48F * scale,
                       {0.98F, 0.74F, 0.16F}, 0.78F, now * 1.1F);
            if (enemy.carrierCapacity > 0) {
                const int cap = std::clamp(enemy.carrierCapacity, 1, Game::Enemy::kMaxCarrierPassengers);
                const glm::vec3 rowCenter = feet + glm::vec3{0.0F, 1.10F * scale + 0.08F, 0.0F};
                for (int s = 0; s < cap; ++s) {
                    const float off = (static_cast<float>(s) - 0.5F * static_cast<float>(cap - 1)) * 0.18F;
                    const bool loaded = s < enemy.passengerCount;
                    marker(rowCenter + right * off, loaded ? 0.44F : 0.28F,
                           loaded ? glm::vec3{0.16F, 0.94F, 0.88F} : glm::vec3{0.34F, 0.40F, 0.48F},
                           loaded ? 0.96F : 0.48F);
                }
            }
        }
        // E11 Totem Auras (Haste / Stealth / Deflect) + buffed ally cues (outer radius drawn as crisp slim beam ring)
        if (enemy.totemAura != TotemAuraKind::None && !enemy.silenced &&
            enemy.ActiveWaveTime(game.WaveClock()) >= static_cast<double>(enemy.abilityActivationTime)) {
            const glm::vec3 auraCol = enemy.totemAura == TotemAuraKind::Haste
                ? glm::vec3{0.22F, 0.96F, 0.44F}
                : (enemy.totemAura == TotemAuraKind::Stealth
                    ? glm::vec3{0.52F, 0.26F, 1.00F}
                    : glm::vec3{0.98F, 0.80F, 0.20F});
            const bool globalHaste = enemy.totemAura == TotemAuraKind::Haste && enemy.auraRadius <= 0.0F;
            if (globalHaste) {
                const float waveR = 0.42F + 0.68F * std::fmod(now * 0.75F, 1.0F);
                statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.056F, 0.0F}, waveR, auraCol, 0.74F, now * 1.5F);
            }
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.060F, 0.0F}, 0.46F * scale, auraCol, 0.86F, -now * 1.2F);
            // Totem crown halo at top of spire
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 1.24F * scale, 0.0F}, 0.26F * scale, auraCol, 0.88F, now * 2.4F);
        }
        if (enemy.auraHasteApplied > 0.0F) {
            statusRing(m_socketRing, feet + glm::vec3{0.0F, 0.038F, 0.0F}, 0.32F * scale,
                       {0.24F, 0.96F, 0.46F}, 0.72F, now * 3.0F);
        }
        if (enemy.auraDeflectActive) {
            // Rotating golden-cyan hex shield crest hovering beside body so player reads active 3D deflect buff
            auto hm = glm::translate(glm::mat4{1.0F}, feet + glm::vec3{0.0F, 0.48F * scale, 0.0F});
            hm = glm::rotate(hm, now * 1.6F + static_cast<float>(enemy.id), glm::vec3{0, 1, 0});
            hm = glm::scale(hm, glm::vec3{0.42F * scale});
            m_shader.SetVec3("uCombatEmission", {0.72F, 0.62F, 0.16F});
            DrawMesh(m_goldenHex, hm, {1.00F, 0.82F, 0.24F, 0.46F});
        }

        // ---- Tier 4 Overhead Markers (Stun / Bounty / Weightless Resonant) ----
        if (enemy.stunnedRemaining > 0.0F) {
            // #08 Specialist / stun overhead rotating amber-gold halo + 3 orbiting spark diamonds.
            const float stunFade = glm::smoothstep(0.0F, 0.16F, enemy.stunnedRemaining);
            const glm::vec3 headPos = feet + glm::vec3{0.0F, 0.98F * scale + 0.14F, 0.0F};
            const float haloR = 0.24F * scale;
            const auto haloMat = glm::scale(
                glm::rotate(glm::translate(glm::mat4{1.0F}, headPos), now * 3.6F, glm::vec3{0, 1, 0}),
                glm::vec3{haloR});
            m_shader.SetVec3("uCombatEmission", glm::vec3{1.15F, 0.80F, 0.18F} * stunFade);
            DrawMesh(m_socketRing, haloMat, {1.00F, 0.84F, 0.24F, 0.90F * stunFade});
            for (int k = 0; k < 3; ++k) {
                const float ang = now * 4.8F + static_cast<float>(k) * 2.0944F;
                const glm::vec3 starPos = headPos + glm::vec3{std::cos(ang) * haloR, 0.03F * std::sin(ang * 2.0F), std::sin(ang) * haloR};
                const auto starMat = glm::scale(
                    glm::rotate(glm::translate(glm::mat4{1.0F}, starPos), -ang, glm::vec3{0, 1, 0}),
                    glm::vec3{0.34F * scale, 0.44F * scale, 0.34F * scale});
                m_shader.SetVec3("uCombatEmission", glm::vec3{1.45F, 1.15F, 0.42F} * stunFade);
                DrawMesh(m_hollowGateCore, starMat, {1.00F, 0.94F, 0.56F, 0.94F * stunFade});
            }
        }
        if (enemy.HasBounty()) {
            marker(feet + glm::vec3{0, 1.24F * scale + 0.08F, 0}, 0.98F, {0.055F, 0.50F, 0.95F});
        }
        if (enemy.prayer.remainingTime > 0.0F && enemy.prayer.mode == td::PrayerMode::Weightless && enemy.resonantMarked) {
            marker(feet + right * (0.22F + 0.20F * scale) + glm::vec3{0, 0.99F * scale, 0},
                   0.60F, {1.0F, 0.59F, 0.17F});
        }
    }
    DrawSocketRings(game, beat);
    m_shader.SetInt("uCombatFlat", 0);
    m_shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
}

void SceneRenderer::DrawSocketRings(const Game& game, const BeatFrame& beat) const {
    const float now = game.SimTime();
    const auto flatRing = [&](const Mesh& mesh, glm::vec3 point, float radius, glm::vec3 color, float alpha, float yaw = 0.0F) {
        auto model = glm::translate(glm::mat4{1.0F}, point);
        if (std::abs(yaw) > 1.0e-4F) {
            model = glm::rotate(model, yaw, glm::vec3{0, 1, 0});
        }
        model = glm::scale(model, glm::vec3{radius});
        m_shader.SetVec3("uCombatEmission", color * (0.50F + 0.50F * alpha));
        DrawMesh(mesh, model, {color, alpha});
    };
    for (const auto& tower : game.Towers()) {
        const glm::vec3 towerBase = game.TowerBase(tower.placement.cell);
        if (tower.combat.emeraldVeilSec > 0.0F) {
            const float fade = glm::smoothstep(0.0F, 0.30F, tower.combat.emeraldVeilSec);
            flatRing(m_socketRing, towerBase + glm::vec3{0, 0.046F, 0}, 0.53F, {0.08F, 1.0F, 0.47F}, fade * 0.75F);
        }
        if (tower.IsBurning()) {
            // Blazing orange-amber Burn aura wrapped cleanly OUTSIDE WBOIT ice shell so Freeze + Burn coexist legibly.
            const float burnFade = glm::smoothstep(0.0F, 0.25F, tower.burnRemaining);
            const float flicker = 0.76F + 0.24F * std::sin(now * 11.5F + static_cast<float>(tower.placement.cell.x * 5 + tower.placement.cell.z));
            const float ringR = tower.IsFrozen() ? 0.58F : 0.46F;
            flatRing(m_socketRing, towerBase + glm::vec3{0, 0.056F, 0}, ringR,
                     {1.00F, 0.40F, 0.06F}, 0.86F * burnFade * flicker, now * 2.2F);
            flatRing(m_socketRing, towerBase + glm::vec3{0, 0.070F, 0}, ringR * 0.84F,
                     {1.00F, 0.78F, 0.20F}, 0.72F * burnFade, -now * 2.8F);
            for (int f = 0; f < 3; ++f) {
                const float ang = now * 3.1F + static_cast<float>(f) * 2.0944F;
                const float h = 0.24F + 0.34F * std::fmod(now * 1.9F + static_cast<float>(f) * 0.33F, 1.0F);
                const glm::vec3 flamePos = towerBase + glm::vec3{std::cos(ang) * (ringR * 0.76F), h, std::sin(ang) * (ringR * 0.76F)};
                const auto fm = glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, flamePos), -ang, glm::vec3{0, 1, 0}),
                                           glm::vec3{0.34F, 0.78F, 0.34F});
                m_shader.SetVec3("uCombatEmission", {1.50F * flicker, 0.56F * flicker, 0.10F});
                DrawMesh(m_hollowGateCore, fm, {1.00F, 0.66F, 0.16F, 0.88F * burnFade});
            }
        }
        if (!tower.m1Combat) continue;
        const auto visual = m_m1TowerVisuals.find(tower.combat.id);
        const auto* item = m_gallery.FindClassItem(tower.cls);
        const auto root = PlacedTowerFrame(game, tower, beat);
        const auto socketAt = [&](int node, glm::vec3 fallback) {
            if (!item || visual == m_m1TowerVisuals.end()) return fallback;
            return WorldSocket(root, visual->second.world, node).value_or(fallback);
        };
        const glm::vec3 vfxBasePos = item
            ? socketAt(item->sockets.vfxBase, towerBase) + glm::vec3{0, 0.052F, 0}
            : towerBase + glm::vec3{0, 0.052F, 0};
        const glm::vec3 vfxCorePos = item
            ? socketAt(item->sockets.core, towerBase + glm::vec3{0, 0.92F, 0})
            : towerBase + glm::vec3{0, 0.92F, 0};

        // 1. Global Morphing (0.50s / 0.60s) contracting + expanding dual hex pulse.
        if (const float morphP = MorphProgress(tower.combat); morphP >= 0.0F) {
            const float env = std::sin(morphP * kPi);
            const glm::vec3 accent = TowerModeAccentColor(tower.cls, tower.combat.mode);
            flatRing(m_socketRing, vfxBasePos, glm::mix(0.66F, 0.24F, morphP), accent, 0.85F * env, morphP * 1.57F);
            flatRing(m_socketRing, vfxBasePos + glm::vec3{0, 0.014F, 0},
                     glm::mix(0.22F, 0.68F, morphP), glm::mix(accent, glm::vec3{1.0F}, 0.30F),
                     0.78F * env, -morphP * 1.57F);
        }

        // 2. Global SP / Sword-Intent ready cue (AnimationTime-bound breathing ring + floating glint).
        if (td::CanActivateSkill(tower.combat)) {
            const float phase = now * 4.4F + static_cast<float>(tower.placement.cell.x * 3 + tower.placement.cell.z * 5);
            const float pulse = 0.5F + 0.5F * std::sin(phase);
            if (tower.cls == td::TowerClass::Guard) {
                const float ratio = tower.combat.maxSp > 0.0F ? tower.combat.sp / tower.combat.maxSp : 0.0F;
                const bool fullIntent = ratio >= 0.995F;
                const glm::vec3 guardCol = fullIntent ? glm::vec3{1.00F, 0.64F, 0.16F}
                                                      : glm::vec3{1.00F, 0.42F, 0.08F};
                flatRing(m_socketRing, vfxBasePos, 0.46F + 0.05F * pulse, guardCol, 0.56F + 0.26F * pulse, now * 0.7F);
                if (fullIntent) {
                    flatRing(m_socketRing, vfxBasePos + glm::vec3{0, 0.012F, 0},
                             0.58F + 0.06F * (1.0F - pulse), {1.00F, 0.84F, 0.34F}, 0.66F + 0.22F * pulse, -now * 0.9F);
                    const auto glint = glm::scale(
                        glm::rotate(glm::translate(glm::mat4{1.0F}, vfxCorePos + glm::vec3{0, 0.28F + 0.05F * pulse, 0}),
                                    now * 2.6F, glm::vec3{0, 1, 0}),
                        glm::vec3{0.72F, 1.05F, 0.72F});
                    m_shader.SetVec3("uCombatEmission", {1.45F, 0.78F, 0.16F});
                    DrawMesh(m_hollowGateCore, glint, {1.00F, 0.76F, 0.24F, 0.88F});
                }
            } else {
                const glm::vec3 readyCol{1.00F, 0.74F, 0.20F};
                flatRing(m_socketRing, vfxBasePos, 0.45F + 0.045F * pulse, readyCol, 0.50F + 0.26F * pulse, now * 0.55F);
                const auto glint = glm::scale(
                    glm::rotate(glm::translate(glm::mat4{1.0F}, towerBase + glm::vec3{0, 1.24F + 0.05F * pulse, 0}),
                                now * 2.1F, glm::vec3{0, 1, 0}),
                    glm::vec3{0.58F, 0.86F, 0.58F});
                m_shader.SetVec3("uCombatEmission", {1.25F, 0.86F, 0.22F});
                DrawMesh(m_hollowGateCore, glint, {1.00F, 0.82F, 0.28F, 0.84F});
            }
        }

        // 3. Class-specific persistent skill auras (#01 Sniper / #02 Caster / #03 Guard).
        if (tower.combat.skillActive) {
            const float pulse = 0.5F + 0.5F * std::sin(now * 6.5F);
            if (tower.cls == td::TowerClass::Sniper) {
                const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.activeSkillMode);
                const glm::vec3 col = TowerModeAccentColor(tower.cls, mode);
                flatRing(m_socketRing, vfxBasePos, 0.54F + 0.05F * pulse, col, 0.62F + 0.22F * pulse, now * 1.1F);
                if (mode == td::TowerMode::Sniper_Pierce && item) {
                    const glm::vec3 muzzle = socketAt(item->sockets.muzzle, vfxCorePos);
                    const auto halo = glm::scale(
                        glm::rotate(glm::translate(glm::mat4{1.0F}, muzzle), now * 3.8F, glm::vec3{0, 1, 0}),
                        glm::vec3{0.20F + 0.03F * pulse});
                    m_shader.SetVec3("uCombatEmission", {0.72F, 1.15F, 1.35F});
                    DrawMesh(m_socketRing, halo, {0.82F, 0.96F, 1.00F, 0.84F});
                }
            } else if (tower.cls == td::TowerClass::Caster) {
                // 6.0s Mother-tower combat orb + Focus vs Disperse variant rings at Socket_VFX_Core.
                const auto mode = td::EffectiveTowerMode(tower.cls, tower.combat.activeSkillMode);
                const bool focus = mode == td::TowerMode::Caster_Focus;
                const glm::vec3 orbPos = vfxCorePos + glm::vec3{0.0F, 0.16F + 0.04F * std::sin(now * 4.2F), 0.0F};
                const glm::vec3 mainCol = focus ? glm::vec3{0.72F, 0.22F, 1.00F}
                                                : glm::vec3{0.28F, 0.78F, 1.00F};
                const glm::vec3 subCol = focus ? glm::vec3{1.00F, 0.52F, 0.96F}
                                               : glm::vec3{0.62F, 0.34F, 1.00F};
                const auto coreMat = glm::scale(
                    glm::rotate(glm::translate(glm::mat4{1.0F}, orbPos), now * (focus ? 3.2F : -2.4F), glm::vec3{0, 1, 0}),
                    glm::vec3{focus ? (1.28F + 0.14F * pulse) : (1.08F + 0.12F * pulse)});
                m_shader.SetVec3("uCombatEmission", mainCol * 1.45F);
                DrawMesh(m_hollowGateCore, coreMat, {subCol, 0.92F});
                auto ringA = glm::translate(glm::mat4{1.0F}, orbPos);
                ringA = glm::rotate(ringA, now * 2.2F, glm::vec3{0, 1, 0});
                ringA = glm::rotate(ringA, focus ? 0.55F : 0.95F, glm::vec3{1, 0, 0});
                m_shader.SetVec3("uCombatEmission", mainCol * 1.15F);
                DrawMesh(m_socketRing, glm::scale(ringA, glm::vec3{focus ? 0.30F : 0.38F}), {mainCol, 0.84F});
                if (!focus) {
                    auto ringB = glm::translate(glm::mat4{1.0F}, orbPos);
                    ringB = glm::rotate(ringB, -now * 2.6F, glm::vec3{0, 1, 0});
                    ringB = glm::rotate(ringB, -0.85F, glm::vec3{0, 0, 1});
                    m_shader.SetVec3("uCombatEmission", subCol * 1.10F);
                    DrawMesh(m_socketRing, glm::scale(ringB, glm::vec3{0.34F}), {subCol, 0.76F});
                }
                flatRing(m_socketRing, vfxBasePos, 0.52F + 0.04F * pulse, mainCol, 0.56F + 0.18F * pulse, -now * 0.8F);
            } else if (tower.cls == td::TowerClass::Guard) {
                // 10s Guard liberation persistent ember aura at base.
                flatRing(m_socketRing, vfxBasePos, 0.56F + 0.06F * pulse, {1.00F, 0.44F, 0.08F},
                         0.72F + 0.20F * pulse, now * 1.35F);
                flatRing(m_socketRing, vfxBasePos + glm::vec3{0, 0.014F, 0},
                         0.40F + 0.04F * (1.0F - pulse), {1.00F, 0.78F, 0.24F}, 0.62F, -now * 1.6F);
            }
        }

        if (tower.cls != td::TowerClass::Specialist ||
            tower.combat.state != td::TowerState::SkillStart || tower.combat.animTimeSec >= td::FrameToSec(9)) continue;
        if (!item || visual == m_m1TowerVisuals.end()) continue;
        const auto center = WorldSocket(root, visual->second.world, item->sockets.core);
        if (!center) continue;
        const float progress = tower.combat.animTimeSec / td::FrameToSec(9);
        const float radius = glm::mix(1.12F, 0.31F, progress);
        m_shader.SetVec3("uCombatEmission", {1.60F, 0.07F, 0.18F});
        const auto coreRoot = glm::translate(glm::mat4{1.0F}, *center);
        for (int axis = 0; axis < 3; ++axis) {
            glm::vec3 scale{0.26F * radius};
            scale[axis] = radius;
            DrawMesh(m_hollowGateCore, glm::scale(coreRoot, scale), {1.0F, 0.09F, 0.22F, 0.90F});
        }
    }
    for (const auto& event : game.GetCombatVisualEvents()) {
        if (!VisualEventActive(event, now)) continue;
        const float age = std::clamp((now - event.spawnSimTime) / event.durationSec, 0.0F, 1.0F);
        const float alpha = (1.0F - glm::smoothstep(0.06F, 1.0F, age)) * 0.84F;
        if (event.kind == td::CombatVfxKind::DefenderRecall) {
            // 2B-2 high-contrast Jade-Cyan + White-Platinum dual rings (distinct from warm amber Golden Tile).
            const glm::vec3 jade{0.26F, 0.96F, 0.86F};
            const glm::vec3 platinum{0.92F, 0.99F, 1.00F};
            for (const auto point : {event.startPos, event.endPos}) {
                flatRing(m_socketRing, point + glm::vec3{0, 0.052F, 0}, 0.22F + 0.66F * age, jade, alpha, age * 1.2F);
                flatRing(m_socketRing, point + glm::vec3{0, 0.060F, 0}, 0.12F + 0.44F * age, platinum, alpha * 0.86F, -age * 1.4F);
            }
        } else if (event.kind == td::CombatVfxKind::DefenderSkillWave) {
            // #04 Defender 16f shield slam + 3x3 AoE heal wave from Socket_VFX_Shockwave.
            glm::vec3 origin = event.startPos + glm::vec3{0, 0.062F, 0};
            if (const auto vis = m_m1TowerVisuals.find(event.sourceId); vis != m_m1TowerVisuals.end()) {
                const auto src = std::find_if(game.Towers().begin(), game.Towers().end(),
                    [&event](const auto& t) { return t.m1Combat && t.combat.id == event.sourceId; });
                if (src != game.Towers().end()) {
                    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Defender)) {
                        origin = WorldSocket(PlacedTowerFrame(game, *src, beat),
                                             vis->second.world, item->sockets.shockwave).value_or(event.startPos);
                        origin.y = std::max(origin.y, event.startPos.y + 0.062F);
                    }
                }
            }
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, origin, glm::mix(0.36F, 1.78F, spread),
                     {0.24F, 0.96F, 0.62F}, alpha * 0.94F, age * 0.65F);
            flatRing(m_socketRing, origin + glm::vec3{0, 0.015F, 0}, glm::mix(0.24F, 1.38F, spread),
                     {1.00F, 0.80F, 0.28F}, alpha * 0.84F, -age * 0.85F);
        } else if (event.kind == td::CombatVfxKind::DefenderHealPulse) {
            // Rising emerald-gold healing ring on each friendly tower healed in Defender's 3x3 wave.
            const glm::vec3 pos = event.endPos + glm::vec3{0.0F, 0.08F + 0.68F * age, 0.0F};
            flatRing(m_socketRing, pos, 0.42F + 0.14F * std::sin(age * kPi),
                     {0.34F, 1.00F, 0.64F}, alpha * 0.88F, age * 1.4F);
        } else if (event.kind == td::CombatVfxKind::SniperPierceHit) {
            // Along-path pierce puncture impact ring on each enemy hit by Sniper_Pierce.
            const bool overload = (event.flags & td::CombatVisualEvent::kSkill) != 0;
            const glm::vec3 col = overload ? glm::vec3{0.80F, 0.96F, 1.00F} : glm::vec3{0.34F, 0.88F, 1.00F};
            flatRing(m_socketRing, event.startPos, 0.16F + 0.46F * age, col, alpha * 0.92F, age * 1.6F);
        } else if (event.kind == td::CombatVfxKind::GuardSkillBurst) {
            // #03 Guard 10f unsheathe shockwave ring at base.
            const bool full = (event.flags & td::CombatVisualEvent::kCritical) != 0;
            const glm::vec3 floorPos{event.startPos.x, event.startPos.y - 0.52F, event.startPos.z};
            flatRing(m_socketRing, floorPos, glm::mix(0.32F, full ? 1.62F : 1.28F, age),
                     {1.00F, 0.50F, 0.10F}, alpha * 0.95F, age * 1.2F);
            if (full) {
                flatRing(m_socketRing, floorPos + glm::vec3{0, 0.018F, 0}, glm::mix(0.20F, 1.15F, age),
                         {1.00F, 0.86F, 0.36F}, alpha * 0.86F, -age * 1.5F);
            }
        } else if (event.kind == td::CombatVfxKind::SpecialistWallSlam) {
            // 2B-2 high-contrast dual-layer wall slam arc: deep saturated cyan outer rim + amber-red/white inner core.
            const glm::vec3 normal = event.normal;
            const glm::vec3 side{-normal.z, 0.0F, normal.x};
            const auto root = glm::mat4{glm::vec4{side, 0}, glm::vec4{normal, 0}, glm::vec4{0, 1, 0, 0},
                                        glm::vec4{event.startPos + normal * 0.025F, 1}};
            const float radius = 0.16F + 0.54F * age;
            m_shader.SetVec3("uCombatEmission", {0.04F, 0.24F, 0.48F});
            DrawMesh(m_wallArc, glm::scale(root, glm::vec3{radius * 1.10F}), {0.06F, 0.34F, 0.62F, alpha * 0.98F});
            const auto innerRoot = glm::mat4{glm::vec4{side, 0}, glm::vec4{normal, 0}, glm::vec4{0, 1, 0, 0},
                                             glm::vec4{event.startPos + normal * 0.045F, 1}};
            m_shader.SetVec3("uCombatEmission", {1.35F, 0.40F, 0.12F});
            DrawMesh(m_wallArc, glm::scale(innerRoot, glm::vec3{radius * 0.84F}), {1.00F, 0.86F, 0.64F, alpha * 0.95F});
        } else if (event.kind == td::CombatVfxKind::VanguardSlamWave) {
            // #05 Vanguard 18f leaping steed slam shockwave ring from Socket_VFX_Impact.
            glm::vec3 impactPos = event.startPos + glm::vec3{0.0F, 0.055F, 0.0F};
            if (const auto vis = m_m1TowerVisuals.find(event.sourceId); vis != m_m1TowerVisuals.end()) {
                const auto src = std::find_if(game.Towers().begin(), game.Towers().end(),
                    [&event](const auto& t) { return t.m1Combat && t.combat.id == event.sourceId; });
                if (src != game.Towers().end()) {
                    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Vanguard)) {
                        impactPos = WorldSocket(PlacedTowerFrame(game, *src, beat),
                                                vis->second.world, item->sockets.impact).value_or(impactPos);
                        impactPos.y = std::max(impactPos.y, event.startPos.y + 0.055F);
                    }
                }
            }
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, impactPos, glm::mix(0.22F, 1.12F, spread),
                     {0.24F, 0.82F, 1.00F}, alpha * 0.94F, age * 1.1F);
            flatRing(m_socketRing, impactPos + glm::vec3{0, 0.012F, 0}, glm::mix(0.14F, 0.78F, spread),
                     {0.84F, 0.96F, 1.00F}, alpha * 0.82F, -age * 1.4F);
        } else if (event.kind == td::CombatVfxKind::VanguardSkillCall) {
            // #05 Vanguard 24f stampede summon circle + golden +3 cost crest at tower top.
            const glm::vec3 basePos = event.startPos + glm::vec3{0.0F, 0.058F, 0.0F};
            const float spread = glm::smoothstep(0.0F, 0.88F, age);
            flatRing(m_socketRing, basePos, glm::mix(0.42F, 1.58F, spread),
                     {1.00F, 0.76F, 0.22F}, alpha * 0.96F, age * 0.95F);
            flatRing(m_socketRing, basePos + glm::vec3{0, 0.014F, 0}, glm::mix(0.28F, 1.18F, spread),
                     {0.28F, 0.86F, 1.00F}, alpha * 0.88F, -age * 1.25F);
            const glm::vec3 crestPos = event.endPos + glm::vec3{0.0F, 0.34F * age, 0.0F};
            const auto crestMat = glm::scale(
                glm::rotate(glm::translate(glm::mat4{1.0F}, crestPos), age * 4.2F, glm::vec3{0, 1, 0}),
                glm::vec3{0.92F * (0.55F + 0.45F * (1.0F - age)), 1.38F, 0.92F * (0.55F + 0.45F * (1.0F - age))});
            m_shader.SetVec3("uCombatEmission", {1.55F, 1.12F, 0.28F});
            DrawMesh(m_hollowGateCore, crestMat, {1.00F, 0.86F, 0.34F, alpha * 0.96F});
        } else if (event.kind == td::CombatVfxKind::MedicSkillBurst) {
            // #06 Medic 12f emerald AoE burst pulse + rising crystal diamond.
            const glm::vec3 basePos = event.startPos + glm::vec3{0.0F, 0.060F, 0.0F};
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, basePos, glm::mix(0.36F, 1.88F, spread),
                     {0.08F, 1.00F, 0.62F}, alpha * 0.96F, age * 0.85F);
            flatRing(m_socketRing, basePos + glm::vec3{0, 0.014F, 0}, glm::mix(0.22F, 1.32F, spread),
                     {0.72F, 1.00F, 0.88F}, alpha * 0.88F, -age * 1.2F);
            const glm::vec3 gemPos = event.startPos + glm::vec3{0.0F, 0.96F + 0.42F * age, 0.0F};
            const auto gemMat = glm::scale(
                glm::rotate(glm::translate(glm::mat4{1.0F}, gemPos), age * 3.8F, glm::vec3{0, 1, 0}),
                glm::vec3{0.72F, 1.18F, 0.72F} * (1.0F - 0.35F * age));
            m_shader.SetVec3("uCombatEmission", {0.22F, 1.65F, 0.92F});
            DrawMesh(m_hollowGateCore, gemMat, {0.42F, 1.00F, 0.78F, alpha * 0.94F});
        } else if (event.kind == td::CombatVfxKind::MedicCleanse) {
            // #06 Medic cleanse burst (injured cleanse + full-HP pure-cleanse): crisp ascending white-mint halo.
            const glm::vec3 pos = event.endPos + glm::vec3{0.0F, 0.12F + 0.78F * age, 0.0F};
            flatRing(m_socketRing, pos, glm::mix(0.28F, 0.64F, age),
                     {0.84F, 1.00F, 0.94F}, alpha * 0.96F, age * 2.1F);
            flatRing(m_socketRing, pos - glm::vec3{0, 0.10F, 0}, glm::mix(0.22F, 0.50F, age),
                     {0.24F, 1.00F, 0.74F}, alpha * 0.86F, -age * 1.8F);
            for (int k = 0; k < 3; ++k) {
                const float ang = age * 4.4F + static_cast<float>(k) * 2.0944F;
                const glm::vec3 starPos = pos + glm::vec3{std::cos(ang) * 0.38F, 0.08F, std::sin(ang) * 0.38F};
                const auto starMat = glm::scale(
                    glm::rotate(glm::translate(glm::mat4{1.0F}, starPos), ang, glm::vec3{0, 1, 0}),
                    glm::vec3{0.34F, 0.56F, 0.34F});
                m_shader.SetVec3("uCombatEmission", {0.92F, 1.48F, 1.24F});
                DrawMesh(m_hollowGateCore, starMat, {0.92F, 1.00F, 0.96F, alpha * 0.92F});
            }
        } else if (event.kind == td::CombatVfxKind::SupporterAttackRipple) {
            // #07 Supporter 14f bell-origin ripple + target hit ripple (Silence violet / Weightless gold).
            const bool weightless = (event.flags & td::CombatVisualEvent::kVariant) != 0;
            const glm::vec3 col = weightless ? glm::vec3{1.00F, 0.74F, 0.22F} : glm::vec3{0.76F, 0.32F, 1.00F};
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.74F, 0.0F},
                     glm::mix(0.20F, 0.86F, spread), col, alpha * 0.88F, age * 1.4F);
            flatRing(m_socketRing, event.endPos + glm::vec3{0.0F, 0.055F, 0.0F},
                     glm::mix(0.16F, 0.68F, spread), glm::mix(col, glm::vec3{0.42F, 0.90F, 1.00F}, 0.35F),
                     alpha * 0.92F, -age * 1.6F);
        } else if (event.kind == td::CombatVfxKind::SupporterSkillWave) {
            // #07 Supporter 16f / 38f double-chime sonic shockwaves (Silence ice-violet / Weightless gold-cyan).
            const bool weightless = (event.flags & td::CombatVisualEvent::kVariant) != 0;
            const bool secondChime = event.slotIndex != 0;
            const glm::vec3 outerCol = weightless ? glm::vec3{1.00F, 0.78F, 0.24F} : glm::vec3{0.58F, 0.44F, 1.00F};
            const glm::vec3 innerCol = weightless ? glm::vec3{0.28F, 0.94F, 1.00F} : glm::vec3{0.44F, 0.86F, 1.00F};
            glm::vec3 origin = event.startPos + glm::vec3{0.0F, 0.72F, 0.0F};
            if (const auto vis = m_m1TowerVisuals.find(event.sourceId); vis != m_m1TowerVisuals.end()) {
                const auto src = std::find_if(game.Towers().begin(), game.Towers().end(),
                    [&event](const auto& t) { return t.m1Combat && t.combat.id == event.sourceId; });
                if (src != game.Towers().end()) {
                    if (const auto* item = m_gallery.FindClassItem(td::TowerClass::Supporter)) {
                        origin = WorldSocket(PlacedTowerFrame(game, *src, beat),
                                             vis->second.world, item->sockets.aura).value_or(origin);
                    }
                }
            }
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            const float maxR = secondChime ? 2.85F : 2.15F;
            flatRing(m_socketRing, origin, glm::mix(0.34F, maxR, spread), outerCol, alpha * 0.96F, age * 0.9F);
            flatRing(m_socketRing, {origin.x, event.startPos.y + 0.062F, origin.z},
                     glm::mix(0.28F, maxR * 0.88F, spread), innerCol, alpha * 0.90F, -age * 1.1F);
            if (secondChime) {
                flatRing(m_socketRing, origin + glm::vec3{0.0F, 0.06F, 0.0F},
                         glm::mix(0.22F, maxR * 0.64F, spread), {0.88F, 0.96F, 1.00F}, alpha * 0.82F, age * 1.5F);
            }
        } else if (event.kind == td::CombatVfxKind::SpecialistWindWave) {
            // #08 Specialist wind wave / strong-pull gather vortex ring at target/anchor.
            const bool skill = (event.flags & td::CombatVisualEvent::kSkill) != 0;
            const bool pull = (event.flags & td::CombatVisualEvent::kVariant) != 0;
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            if (pull) {
                const glm::vec3 anchor = event.endPos + glm::vec3{0.0F, 0.062F, 0.0F};
                flatRing(m_socketRing, anchor, glm::mix(skill ? 1.52F : 0.96F, 0.24F, spread),
                         {0.70F, 0.44F, 1.00F}, alpha * 0.94F, age * 3.2F);
                flatRing(m_socketRing, anchor + glm::vec3{0, 0.014F, 0}, glm::mix(skill ? 1.10F : 0.68F, 0.14F, spread),
                         {0.34F, 0.92F, 1.00F}, alpha * 0.88F, -age * 3.8F);
            } else {
                const glm::vec3 floorPos = event.startPos + glm::vec3{0.0F, 0.058F, 0.0F};
                flatRing(m_socketRing, floorPos, glm::mix(0.30F, skill ? 1.65F : 1.05F, spread),
                         {0.24F, 0.90F, 1.00F}, alpha * 0.90F, age * 1.2F);
            }
        } else if (event.kind == td::CombatVfxKind::SpecialistPitVortex) {
            // #08 Specialist push/pull into Pit/Void swirling funnel rings.
            const glm::vec3 pitCenter = event.endPos + glm::vec3{0.0F, 0.12F - 0.28F * age, 0.0F};
            flatRing(m_socketRing, pitCenter, glm::mix(0.76F, 0.14F, age),
                     {0.24F, 0.86F, 1.00F}, alpha * 0.96F, age * 5.2F);
            flatRing(m_socketRing, pitCenter + glm::vec3{0.0F, 0.14F, 0.0F}, glm::mix(0.56F, 0.08F, age),
                     {0.62F, 0.38F, 1.00F}, alpha * 0.88F, -age * 6.0F);
        } else if (event.kind == td::CombatVfxKind::SteedImpact) {
            const glm::vec3 ice{0.31F, 0.73F, 1.0F};
            const auto point = event.startPos + glm::vec3{0, 0.04F, 0};
            flatRing(m_socketRing, point, 0.18F + 0.52F * age, ice, alpha);
            for (int i = 0; i < 3; ++i) {
                const float angle = static_cast<float>(i) * 2.0944F + 0.42F * age;
                const auto radial = glm::vec3{std::cos(angle), 0.48F * age, std::sin(angle)};
                const auto crystal = glm::translate(glm::mat4{1.0F}, point + radial * (0.15F + 0.65F * age));
                DrawMesh(m_hollowGateCore, glm::scale(crystal, glm::vec3{0.28F, 0.51F, 0.28F}), {ice, alpha});
            }
        } else if (event.kind == td::CombatVfxKind::EnemyDeath) {
            const glm::vec3 base = event.startPos + glm::vec3{0.0F, 0.055F, 0.0F};
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            if (event.slotIndex == 1) {
                // Frozen shatter death: crisp expanding cyan-white ring + 4 flying ice shards
                flatRing(m_socketRing, base, glm::mix(0.22F, 0.92F, spread), {0.56F, 0.94F, 1.00F}, alpha * 0.96F, age * 1.8F);
                for (int k = 0; k < 4; ++k) {
                    const float ang = static_cast<float>(k) * 1.5708F + 0.35F + age * 1.4F;
                    const glm::vec3 offset{std::cos(ang) * (0.18F + 0.72F * spread), 0.32F + 0.38F * (1.0F - age * age),
                                           std::sin(ang) * (0.18F + 0.72F * spread)};
                    const auto sm = glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, event.startPos + offset), ang * 2.0F, glm::vec3{0, 1, 0}),
                                               glm::vec3{0.34F, 0.58F, 0.34F} * (1.0F - 0.5F * age));
                    m_shader.SetVec3("uCombatEmission", {0.72F, 1.35F, 1.65F});
                    DrawMesh(m_hollowGateCore, sm, {0.78F, 0.96F, 1.00F, alpha * 0.95F});
                }
            } else if (event.slotIndex == 2) {
                // Void / Pit swallow: dark abyssal imploding double funnel ring
                flatRing(m_socketRing, base + glm::vec3{0.0F, 0.14F - 0.30F * age, 0.0F},
                         glm::mix(0.74F, 0.12F, spread), {0.34F, 0.16F, 0.88F}, alpha * 0.96F, age * 5.0F);
                flatRing(m_socketRing, base + glm::vec3{0.0F, 0.04F - 0.22F * age, 0.0F},
                         glm::mix(0.54F, 0.08F, spread), {0.20F, 0.84F, 1.00F}, alpha * 0.88F, -age * 5.8F);
            } else if (event.slotIndex == 3) {
                // Pillar crush shock ring
                flatRing(m_socketRing, base, glm::mix(0.24F, 1.08F, spread), {0.96F, 0.54F, 0.18F}, alpha * 0.92F, age);
            } else {
                // Normal kill: crisp readable crimson-violet dissipation ring
                flatRing(m_socketRing, base, glm::mix(0.18F, 0.78F, spread), {0.94F, 0.30F, 0.62F}, alpha * 0.90F, age * 1.4F);
            }
        } else if (event.kind == td::CombatVfxKind::EnemyOriginiumTick) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.048F, 0.0F},
                     glm::mix(0.28F, 0.68F, spread), {0.72F, 0.06F, 0.14F}, alpha * 0.94F, -age * 1.8F);
        } else if (event.kind == td::CombatVfxKind::TowerBurnTick) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            const glm::vec3 pos = event.startPos + glm::vec3{0.0F, 0.10F + 0.62F * spread, 0.0F};
            flatRing(m_socketRing, pos, glm::mix(0.56F, 0.38F, spread), {1.00F, 0.44F, 0.08F}, alpha * 0.94F, age * 2.4F);
        } else if (event.kind == td::CombatVfxKind::EnemySplitBurst) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.06F, 0.0F},
                     glm::mix(0.20F, 1.15F, spread), {0.94F, 0.26F, 1.00F}, alpha * 0.95F, age * 1.6F);
        } else if (event.kind == td::CombatVfxKind::EnemyExplodeBurst) {
            const float radius = std::clamp(event.normal.x, 0.8F, 4.5F);
            const float spread = glm::smoothstep(0.0F, 0.88F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.068F, 0.0F},
                     glm::mix(0.32F, radius, spread), {1.00F, 0.36F, 0.06F}, alpha * 0.98F, age * 1.1F);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.082F, 0.0F},
                     glm::mix(0.20F, radius * 0.72F, spread), {1.00F, 0.82F, 0.24F}, alpha * 0.90F, -age * 1.5F);
        } else if (event.kind == td::CombatVfxKind::EnemyExecuteStrike) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.endPos + glm::vec3{0.0F, 0.072F, 0.0F},
                     glm::mix(0.24F, 1.38F, spread), {1.00F, 0.14F, 0.36F}, alpha * 0.98F, age * 2.0F);
            flatRing(m_socketRing, event.endPos + glm::vec3{0.0F, 0.088F, 0.0F},
                     glm::mix(0.16F, 0.92F, spread), {1.00F, 0.86F, 0.90F}, alpha * 0.90F, -age * 2.5F);
        } else if (event.kind == td::CombatVfxKind::EnemyRefractionShatter) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.42F, 0.0F},
                     glm::mix(0.28F, 1.05F, spread), {0.42F, 0.94F, 1.00F}, alpha * 0.95F, age * 2.2F);
            for (int k = 0; k < 5; ++k) {
                const float ang = static_cast<float>(k) * (2.0F * kPi / 5.0F) + age * 1.8F;
                const glm::vec3 off{std::cos(ang) * (0.20F + 0.65F * spread), 0.42F + 0.26F * (1.0F - age),
                                    std::sin(ang) * (0.20F + 0.65F * spread)};
                const auto pm = glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, event.startPos + off), -ang, glm::vec3{0, 1, 0}),
                                           glm::vec3{0.32F, 0.56F, 0.32F} * (1.0F - 0.45F * age));
                const glm::vec3 col = (k & 1) ? glm::vec3{0.76F, 0.36F, 1.00F} : glm::vec3{0.36F, 0.94F, 1.00F};
                m_shader.SetVec3("uCombatEmission", col * 1.25F);
                DrawMesh(m_hollowGateCore, pm, {col, alpha * 0.94F});
            }
        } else if (event.kind == td::CombatVfxKind::EnemyOverloadBurst) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.064F, 0.0F},
                     glm::mix(0.24F, 1.28F, spread), {1.00F, 0.36F, 0.06F}, alpha * 0.96F, age * 2.0F);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.078F, 0.0F},
                     glm::mix(0.16F, 0.86F, spread), {1.00F, 0.80F, 0.22F}, alpha * 0.88F, -age * 2.4F);
        } else if (event.kind == td::CombatVfxKind::EnemyCarrierUnload) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            flatRing(m_socketRing, event.endPos + glm::vec3{0.0F, 0.062F, 0.0F},
                     glm::mix(0.24F, 1.18F, spread), {0.18F, 0.94F, 0.88F}, alpha * 0.95F, age * 1.5F);
        } else if (event.kind == td::CombatVfxKind::EnemyDeflectTrigger) {
            // Directional golden-cyan hexagonal deflection arc facing incoming projectile origin
            const glm::vec3 normal = glm::length(event.normal) > 1.0e-4F ? glm::normalize(event.normal) : glm::vec3{0, 0, 1};
            const glm::vec3 side = glm::length(glm::vec2{normal.x, normal.z}) > 1.0e-4F
                ? glm::normalize(glm::vec3{-normal.z, 0.0F, normal.x}) : glm::vec3{1, 0, 0};
            const glm::vec3 center = event.startPos + glm::vec3{0.0F, 0.44F, 0.0F} + normal * 0.28F;
            const auto root = glm::mat4{glm::vec4{side, 0}, glm::vec4{normal, 0}, glm::vec4{0, 1, 0, 0}, glm::vec4{center, 1}};
            const float radius = 0.22F + 0.34F * age;
            m_shader.SetVec3("uCombatEmission", {1.35F, 0.92F, 0.20F});
            DrawMesh(m_wallArc, glm::scale(root, glm::vec3{radius}), {1.00F, 0.84F, 0.24F, alpha * 0.96F});
            m_shader.SetVec3("uCombatEmission", {0.32F, 0.96F, 1.35F});
            DrawMesh(m_wallArc, glm::scale(root, glm::vec3{radius * 0.76F}), {0.42F, 0.96F, 1.00F, alpha * 0.92F});
        } else if (event.kind == td::CombatVfxKind::ObstacleHit) {
            const float spread = glm::smoothstep(0.0F, 1.0F, age);
            const bool crit = (event.flags & td::CombatVisualEvent::kCritical) != 0;
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.064F, 0.0F},
                     glm::mix(0.32F, 0.88F, spread),
                     crit ? glm::vec3{1.00F, 0.54F, 0.14F} : glm::vec3{0.84F, 0.72F, 0.54F},
                     alpha * 0.92F, age * 1.4F);
        } else if (event.kind == td::CombatVfxKind::ObstacleBreak) {
            const float spread = glm::smoothstep(0.0F, 0.90F, age);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.068F, 0.0F},
                     glm::mix(0.36F, 1.48F, spread), {1.00F, 0.56F, 0.16F}, alpha * 0.96F, age * 1.2F);
            flatRing(m_socketRing, event.startPos + glm::vec3{0.0F, 0.082F, 0.0F},
                     glm::mix(0.24F, 1.05F, spread), {0.72F, 0.60F, 0.46F}, alpha * 0.88F, -age * 1.5F);
        }
    }
    // Persistent damage-stage ground stress glow beneath damaged BreachableRocks & unstable Pillars.
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health <= 0 || rock.maxHealth <= 0 || rock.health >= rock.maxHealth) continue;
        const float dmg = 1.0F - static_cast<float>(rock.health) / static_cast<float>(rock.maxHealth);
        const float pulse = 0.72F + 0.28F * std::sin(now * (dmg >= 0.65F ? 8.0F : 3.5F));
        flatRing(m_socketRing, game.Grid().CellCenter(rock.cell) + glm::vec3{0.0F, 0.048F, 0.0F},
                 0.48F, {1.00F, 0.48F, 0.10F}, (0.36F + 0.48F * dmg) * pulse, now * 0.6F);
    }
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed || pillar.fallStep || pillar.health > 0) continue;
        const float pulse = 0.70F + 0.30F * std::sin(now * 8.5F);
        flatRing(m_socketRing, game.Grid().CellCenter(pillar.cell) + glm::vec3{0.0F, 0.052F, 0.0F},
                 0.44F, {1.00F, 0.46F, 0.10F}, 0.84F * pulse, -now * 1.2F);
    }
}

void SceneRenderer::DrawEditorOverlay(const Game& game, const glm::mat4& viewProjection,
                                      const LevelEditorView& editor) const {
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLboolean prevDepthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthMask);
    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    GLint prevVao = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);

    const auto& grid = game.Grid();
    m_shader.Use();
    m_shader.SetMat4("uViewProjection", viewProjection);
    m_shader.SetInt("uPbr", 0);
    m_shader.SetInt("uLit", 0);
    m_shader.SetInt("uWriteGBuffer", 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_DEPTH_TEST);
    if (editor.showRoutes) DrawRoutes(game, editor.routeDimmed ? 0.10F : 1.0F);

    // Wave-track single-group route: spawn -> waypoints (with wait markers) ->
    // portals -> goal. Other flow-field arrows are dimmed above.
    if (!editor.highlightPath.empty()) {
        const glm::vec4 routeColor{0.22F, 0.94F, 1.00F, 0.98F};
        const glm::vec4 waitColor{1.00F, 0.30F, 0.80F, 1.00F};
        for (std::size_t i = 0; i + 1 < editor.highlightPath.size(); ++i) {
            const TileCoord cellA = editor.highlightPath[i].cell;
            const TileCoord cellB = editor.highlightPath[i + 1].cell;
            if (!grid.Contains(cellA) || !grid.Contains(cellB)) continue;
            glm::vec3 a = grid.CellCenter(cellA);
            glm::vec3 b = grid.CellCenter(cellB);
            a.y += 0.19F;
            b.y += 0.19F;
            const glm::vec3 delta = b - a;
            const float len = glm::length(delta);
            if (len < 1e-4F) continue;
            const glm::vec3 mid = (a + b) * 0.5F;
            const float yaw = std::atan2(delta.x, delta.z);
            const float horiz = std::sqrt(delta.x * delta.x + delta.z * delta.z);
            const float pitch = -std::atan2(delta.y, std::max(1e-4F, horiz));
            glm::mat4 beam = glm::translate(glm::mat4{1.0F}, mid);
            beam = glm::rotate(beam, yaw, {0.0F, 1.0F, 0.0F});
            beam = glm::rotate(beam, pitch, {1.0F, 0.0F, 0.0F});
            beam = glm::scale(beam, {0.075F, 0.055F, len});
            const auto* portal = game.FindPortalEntry(cellA);
            DrawMesh(m_cube, beam, portal ? glm::vec4{portal->color, 1.0F} : routeColor);
        }
        for (const auto& wp : editor.highlightPath) {
            if (!grid.Contains(wp.cell)) continue;
            const glm::vec3 g = grid.CellCenter(wp.cell);
            const bool waits = wp.waitSeconds > 0.0F;
            const float h = waits ? 0.62F : 0.20F;
            DrawBox({g.x, g.y + h * 0.5F + 0.03F, g.z}, {waits ? 0.13F : 0.09F, h, waits ? 0.13F : 0.09F},
                    waits ? waitColor : routeColor);
            if (waits) {
                DrawBox({g.x, g.y + h + 0.14F, g.z}, {0.26F, 0.26F, 0.26F},
                        {1.0F, 0.52F, 0.90F, 1.0F});
            }
        }
    }
    if (editor.gatePreviewCell && editor.gatePreviewMarker >= 0) {
        DrawGateHoverPreview(grid, *editor.gatePreviewCell, editor.gatePreviewMarker);
    }

    const auto marker = [&](TileCoord cell, const glm::vec4& color) {
        const auto top = grid.CellCenter(cell) + glm::vec3{0, 0.034F, 0};
        const float half = grid.TileHalfWidth() - 0.012F;
        for (float border : {-half, half}) {
            DrawBox(top + glm::vec3{border, 0, 0}, {0.036F, 0.022F, 2 * half}, color);
            DrawBox(top + glm::vec3{0, 0, border}, {2 * half, 0.022F, 0.036F}, color);
        }
    };

    // True 3D Cube Selection Box: translucent faces (depth-tested, depth-write off) + 12 sharp 3D edges.
    const auto drawSelectionCube = [&](TileCoord cell, const glm::vec4& faceColor,
                                       const glm::vec4& edgeColor, float expand, float edgeThick) {
        const Tile& tile = grid.At(cell);
        const glm::vec3 center = grid.CellCenter(cell);
        const float fullHalf = grid.TileSize() * 0.5F;
        float yBottom = MapGrid::kBaseHeight - 0.14F;
        float yTop = tile.height;
        const bool isVoid = (tile.kind == TileKind::Void);
        if (isVoid) {
            yBottom = 0.0F;
            yTop = 0.16F;
        } else if (tile.kind == TileKind::Pit) {
            yBottom = std::min(MapGrid::kBaseHeight - 0.14F, tile.height - 0.10F);
            yTop = 0.04F;
        } else if (tile.kind == TileKind::Fence) {
            yBottom = std::min(MapGrid::kBaseHeight - 0.14F, tile.height - 0.10F);
            yTop = tile.height + 0.34F; // enclose the low railing posts/rails
        } else {
            yBottom = std::min(MapGrid::kBaseHeight - 0.14F, tile.height - 0.10F);
            yTop = tile.height;
        }
        const float x0 = center.x - fullHalf - expand;
        const float x1 = center.x + fullHalf + expand;
        const float z0 = center.z - fullHalf - expand;
        const float z1 = center.z + fullHalf + expand;
        const float y0 = yBottom - expand;
        const float y1 = yTop + expand;
        const float w = x1 - x0;
        const float h = std::max(0.04F, y1 - y0);
        const float d = z1 - z0;
        const float cx = 0.5F * (x0 + x1);
        const float cy = 0.5F * (y0 + y1);
        const float cz = 0.5F * (z0 + z1);

        // Layer 1: translucent 3D box faces (cull back faces + disable depth write)
        glDepthMask(GL_FALSE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glm::vec4 adjustedFace = faceColor;
        if (isVoid) adjustedFace.a *= 0.65F;
        DrawBox({cx, cy, cz}, {w, h, d}, adjustedFace);

        // Layer 2: 12 sharp 3D edges (4 bottom + 4 top + 4 vertical corner edges)
        glDisable(GL_CULL_FACE);
        const float t = edgeThick;
        // 4 X-aligned edges
        DrawBox({cx, y0, z0}, {w + t, t, t}, edgeColor);
        DrawBox({cx, y0, z1}, {w + t, t, t}, edgeColor);
        DrawBox({cx, y1, z0}, {w + t, t, t}, edgeColor);
        DrawBox({cx, y1, z1}, {w + t, t, t}, edgeColor);
        // 4 Z-aligned edges
        DrawBox({x0, y0, cz}, {t, t, d + t}, edgeColor);
        DrawBox({x1, y0, cz}, {t, t, d + t}, edgeColor);
        DrawBox({x0, y1, cz}, {t, t, d + t}, edgeColor);
        DrawBox({x1, y1, cz}, {t, t, d + t}, edgeColor);
        // 4 vertical Y-aligned corner edges
        DrawBox({x0, cy, z0}, {t, h + t, t}, edgeColor);
        DrawBox({x1, cy, z0}, {t, h + t, t}, edgeColor);
        DrawBox({x0, cy, z1}, {t, h + t, t}, edgeColor);
        DrawBox({x1, cy, z1}, {t, h + t, t}, edgeColor);
        glDepthMask(GL_TRUE);
    };

    // F3-only annotations use the same flat overlay primitives as the selection tools.
    for (const auto& rock : game.Level().breachableRocks) {
        if (!grid.Contains(rock.cell)) continue;
        const auto p = grid.CellCenter(rock.cell);
        DrawBox(p + glm::vec3{0, 0.16F, 0}, {0.67F, 0.32F, 0.62F}, {0.46F, 0.36F, 0.27F, 1});
        DrawBox(p + glm::vec3{0, 0.33F, 0}, {0.55F, 0.03F, 0.09F}, {1, 0.57F, 0.18F, 1});
    }
    if (editor.obstacleCell && grid.Contains(*editor.obstacleCell)) {
        const auto c = grid.CellCenter(*editor.obstacleCell);
        const glm::vec4 gold{1, 0.72F, 0.12F, 1};
        marker(*editor.obstacleCell, gold);
        const auto diamond = glm::rotate(glm::translate(glm::mat4{1}, c + glm::vec3{0, 0.58F, 0}),
                                         0.785398F, {0, 1, 0});
        DrawMesh(m_cube, glm::scale(diamond, {0.32F, 0.06F, 0.32F}), gold);
    }
    if (editor.unloadCell && grid.Contains(*editor.unloadCell)) {
        const auto p = grid.CellCenter(*editor.unloadCell);
        const glm::vec4 mint{0.1F, 1, 0.62F, 1};
        marker(*editor.unloadCell, mint);
        for (float radius : {0.25F, 0.37F}) {
            const auto ring = glm::translate(glm::mat4{1}, p + glm::vec3{0, 0.07F, 0});
            DrawMesh(m_socketRing, glm::scale(ring, {radius, 0.04F, radius}), mint);
        }
    }
    // 3D selection cubes: electric cyan (#2BBCE8) translucent faces + 12 bright cyan edges.
    if (!editor.selectedCells.empty()) {
        for (const auto sel : editor.selectedCells) {
            if (!grid.Contains(sel)) continue;
            drawSelectionCube(sel, {0.169F, 0.737F, 0.910F, 0.21F},
                              {0.26F, 0.92F, 1.00F, 0.98F}, 0.015F, 0.025F);
        }
    }
    for (const auto spring : game.Level().springCells) {
        if (grid.Contains(spring)) marker(spring, {0.05F, 0.65F, 1.0F, 1.0F});
    }
    for (const auto airSpawn : game.AirSpawns()) {
        if (grid.Contains(airSpawn)) marker(airSpawn, {0.18F, 0.95F, 1.00F, 1.0F});
    }
    if (editor.previewAirdropCell && grid.Contains(*editor.previewAirdropCell)) {
        const glm::vec3 c = grid.CellCenter(*editor.previewAirdropCell);
        const glm::vec4 orangeRed{1.00F, 0.34F, 0.12F, 1.0F};
        marker(*editor.previewAirdropCell, orangeRed);
        const glm::mat4 diamond = glm::rotate(
            glm::translate(glm::mat4{1.0F}, {c.x, c.y + 0.06F, c.z}), 0.785398F, {0.0F, 1.0F, 0.0F});
        constexpr float r = 0.30F;
        for (int side = 0; side < 4; ++side) {
            const glm::mat4 bar = glm::scale(
                glm::translate(glm::rotate(diamond, side * 1.5707963F, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, r}),
                {r * 2.0F, 0.05F, 0.055F});
            DrawMesh(m_cube, bar, {1.00F, 0.64F, 0.18F, 1.0F});
        }
        DrawBox({c.x, c.y + 0.72F, c.z}, {0.065F, 1.44F, 0.065F}, orangeRed);
        DrawBox({c.x, c.y + 1.48F, c.z}, {0.22F, 0.22F, 0.22F}, {1.00F, 0.68F, 0.22F, 1.0F});
    }
    if (editor.previewOrigin && editor.highlightPath.empty()) {
        const auto pointFor = [&](TileCoord cell) {
            glm::vec3 p = grid.CellCenter(cell);
            p.y = editor.previewFlying ? game.FlyingCruiseHeight(p.x, p.z) : (p.y + 0.16F);
            return p;
        };
        std::vector<glm::vec3> pts;
        pts.push_back(pointFor(*editor.previewOrigin));
        for (const auto& wp : editor.previewWaypoints) {
            pts.push_back(pointFor(wp.cell));
        }
        if (editor.previewGoal) {
            pts.push_back(pointFor(*editor.previewGoal));
        }
        const glm::vec4 lineColor = editor.previewFlying
            ? glm::vec4{0.20F, 0.94F, 1.00F, 1.0F}
            : glm::vec4{1.00F, 0.72F, 0.18F, 1.0F};
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            const glm::vec3 a = pts[i];
            const glm::vec3 b = pts[i + 1];
            const glm::vec3 delta = b - a;
            const float len = glm::length(delta);
            if (len < 1e-4F) continue;
            const glm::vec3 mid = (a + b) * 0.5F;
            const float yaw = std::atan2(delta.x, delta.z);
            const float horiz = std::sqrt(delta.x * delta.x + delta.z * delta.z);
            const float pitch = -std::atan2(delta.y, std::max(1e-4F, horiz));
            glm::mat4 beam = glm::translate(glm::mat4{1.0F}, mid);
            beam = glm::rotate(beam, yaw, {0.0F, 1.0F, 0.0F});
            beam = glm::rotate(beam, pitch, {1.0F, 0.0F, 0.0F});
            beam = glm::scale(beam, {0.08F, 0.06F, len});
            DrawMesh(m_cube, beam, lineColor);
        }
        for (std::size_t wi = 0; wi < editor.previewWaypoints.size(); ++wi) {
            const auto& wp = editor.previewWaypoints[wi];
            const glm::vec3 p = pointFor(wp.cell);
            const glm::vec3 g = grid.CellCenter(wp.cell);
            const bool waits = wp.waitSeconds > 0.0F;
            const float h = waits ? std::max(0.82F, p.y - g.y + 0.52F) : std::max(0.24F, p.y - g.y);
            DrawBox({p.x, g.y + h * 0.5F, p.z}, {waits ? 0.14F : 0.10F, h, waits ? 0.14F : 0.10F},
                    waits ? glm::vec4{1.0F, 0.24F, 0.76F, 1.0F}
                          : glm::vec4{1.0F, 0.86F, 0.24F, 1.0F});
            DrawBox({p.x, g.y + h + 0.12F, p.z}, {waits ? 0.28F : 0.20F, waits ? 0.28F : 0.20F, waits ? 0.28F : 0.20F},
                    waits ? glm::vec4{1.0F, 0.46F, 0.88F, 1.0F} : lineColor);
            marker(wp.cell, waits ? glm::vec4{1.0F, 0.30F, 0.80F, 1.0F} : lineColor);
        }
    }
    // 3D paste footprint preview (Ctrl+C -> hover -> R rotate -> Ctrl+V)
    if (!editor.pastePreviewCells.empty()) {
        for (const auto pc : editor.pastePreviewCells) {
            if (!grid.Contains(pc)) continue;
            DrawTileOverlay(grid.CellCenter(pc) + glm::vec3{0.0F, 0.028F, 0.0F},
                            grid.TileHalfWidth() * 1.90F, {0.95F, 0.60F, 0.22F, 0.30F});
            marker(pc, {0.98F, 0.70F, 0.28F, 1.0F});
        }
    }

    // WYSIWYG 3D portal ghost frame + forward 3D arrow helper
    const auto drawPortalGhost = [&](TileCoord cell, Facing facing, const glm::vec3& baseColor, bool valid, float alphaScale) {
        const glm::mat4 frame = PortalRenderer::PortalFrame(grid, cell, facing);
        const glm::vec3 c = valid ? baseColor : glm::vec3{0.96F, 0.28F, 0.26F};
        const glm::vec4 postCol{c, 0.88F * alphaScale};
        const glm::vec4 paneCol{c, 0.32F * alphaScale};
        // The forward direction arrow shares the pair color (invalid cells stay red).
        const glm::vec4 arrowCol = valid
            ? glm::vec4{glm::min(c * 1.20F + 0.08F, glm::vec3{1.0F}), 0.96F * alphaScale}
            : glm::vec4{1.00F, 0.30F, 0.26F, 0.92F * alphaScale};
        auto drawPart = [&](glm::vec3 localPos, glm::vec3 localSize, const glm::vec4& col, float yawLocal = 0.0F) {
            glm::mat4 m = glm::translate(frame, localPos);
            if (std::abs(yawLocal) > 1e-4F) {
                m = glm::rotate(m, yawLocal, {0.0F, 1.0F, 0.0F});
            }
            m = glm::scale(m, localSize);
            DrawMesh(m_cube, m, col);
        };
        // Translucent portal arch frame (left/right posts, top/bottom beams, inner energy sheet)
        drawPart({-0.41F,  0.00F, 0.0F}, {0.08F, 1.06F, 0.11F}, postCol);
        drawPart({ 0.41F,  0.00F, 0.0F}, {0.08F, 1.06F, 0.11F}, postCol);
        drawPart({ 0.00F,  0.52F, 0.0F}, {0.90F, 0.09F, 0.12F}, postCol);
        drawPart({ 0.00F, -0.50F, 0.0F}, {0.90F, 0.07F, 0.12F}, postCol);
        drawPart({ 0.00F,  0.01F, 0.0F}, {0.74F, 0.94F, 0.03F}, paneCol);

        // Prominent 3D forward direction arrow protruding along +Z (facing direction)
        drawPart({ 0.00F, -0.06F, 0.34F}, {0.11F, 0.08F, 0.56F}, arrowCol);
        drawPart({-0.11F, -0.06F, 0.56F}, {0.26F, 0.10F, 0.09F}, arrowCol,  0.785398F);
        drawPart({ 0.11F, -0.06F, 0.56F}, {0.26F, 0.10F, 0.09F}, arrowCol, -0.785398F);
        drawPart({ 0.00F, -0.06F, 0.68F}, {0.10F, 0.10F, 0.10F}, arrowCol,  0.785398F);
    };

    // Editor-only A<->B pairing arcs: one translucent same-color arch per pair so
    // 8-pair layouts read instantly. The overlay is F3-only, so gameplay hides it.
    glDepthMask(GL_FALSE);
    for (const auto& portal : game.Portals()) {
        if (!grid.Contains(portal.entryCell) || !grid.Contains(portal.exitCell)) continue;
        const glm::vec3 a = grid.CellCenter(portal.entryCell) + glm::vec3{0.0F, 0.62F, 0.0F};
        const glm::vec3 b = grid.CellCenter(portal.exitCell) + glm::vec3{0.0F, 0.62F, 0.0F};
        const float lift = glm::clamp(0.30F + glm::distance(a, b) * 0.14F, 0.34F, 1.45F);
        const glm::vec4 arcColor{portal.color, 0.62F};
        constexpr int kArcSegments = 18;
        glm::vec3 prev = a;
        for (int s = 1; s <= kArcSegments; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(kArcSegments);
            glm::vec3 point = glm::mix(a, b, t);
            point.y = glm::mix(a.y, b.y, t) + lift * std::sin(kPi * t);
            const glm::vec3 delta = point - prev;
            const float length = glm::length(delta);
            if (length > 1e-4F) {
                const float yaw = std::atan2(delta.x, delta.z);
                const float horizontal = std::sqrt(delta.x * delta.x + delta.z * delta.z);
                const float pitch = -std::atan2(delta.y, std::max(1e-4F, horizontal));
                glm::mat4 beam = glm::translate(glm::mat4{1.0F}, (prev + point) * 0.5F);
                beam = glm::rotate(beam, yaw, {0.0F, 1.0F, 0.0F});
                beam = glm::rotate(beam, pitch, {1.0F, 0.0F, 0.0F});
                beam = glm::scale(beam, {0.034F, 0.034F, length});
                DrawMesh(m_cube, beam, arcColor);
            }
            prev = point;
        }
    }
    glDepthMask(GL_TRUE);

    if (editor.portalAnchor && grid.Contains(*editor.portalAnchor)) {
        marker(*editor.portalAnchor, {0.89F, 0.33F, 1.0F, 1.0F});
        if (editor.portalAnchorFacing) {
            drawPortalGhost(*editor.portalAnchor, *editor.portalAnchorFacing, editor.portalPreviewColor, true, 0.95F);
        }
    }
    if (editor.hover && grid.Contains(*editor.hover)) {
        const glm::vec4 hoverEdge = editor.pickingCell
            ? (editor.validPick ? glm::vec4{0.1F, 0.9F, 1, 1} : glm::vec4{1, 0.1F, 0.1F, 1})
            : (editor.selectMode ? glm::vec4{0.88F, 0.97F, 1.00F, 1.0F} : glm::vec4{1.00F, 0.83F, 0.19F, 1.0F});
        const glm::vec4 hoverFace{hoverEdge.r, hoverEdge.g, hoverEdge.b, editor.selectMode ? 0.14F : 0.19F};
        drawSelectionCube(*editor.hover, hoverFace, hoverEdge, 0.022F, 0.028F);
        if (editor.portalBrushActive) {
            const bool validPortalTile = IsGroundWalkable(grid.At(*editor.hover).kind) && !game.HasBreachableRock(*editor.hover);
            drawPortalGhost(*editor.hover, editor.portalPreviewFacing, editor.portalPreviewColor, validPortalTile, 0.82F);
        }
    }

    // Strictly restore all touched GL state to prevent cross-pass pollution.
    glDepthMask(prevDepthMask);
    if (prevCullFace) glEnable(GL_CULL_FACE);
    else glDisable(GL_CULL_FACE);
    if (prevDepthTest) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);
    if (prevBlend) glEnable(GL_BLEND);
    else glDisable(GL_BLEND);
    glBindVertexArray(static_cast<GLuint>(prevVao));
    glUseProgram(static_cast<GLuint>(prevProgram));
}

void SceneRenderer::DrawWorldOverlay(const Game& game, const Deployment& deployment,
                                     std::optional<TileCoord> hoveredCell, const glm::mat4& view,
                                     const glm::mat4& viewProjection, bool showFields, const BeatFrame& beat) {
    const auto& environment = game.GetEnvironment();
    m_shader.Use();
    m_shader.SetMat4("uViewProjection", viewProjection);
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
    } else if (deployment.Preset() || deployment.Class()) {
        DrawDeployment(game, deployment, hoveredCell);
    }
    DrawSelection(game, deployment, viewProjection, beat);
}

void SceneRenderer::DrawPad(glm::vec3 top, float alpha, const Shader* depth) const {
    if (m_useStaticModels && m_staticAssets.floatPad) {
        const auto model = glm::translate(glm::mat4{1.0F}, top - glm::vec3{0.0F, kPadThickness, 0.0F});
        DrawStaticMesh(*m_staticAssets.floatPad, model, {1.0F, 1.0F, 1.0F, alpha}, depth,
                       m_pbrActive && alpha >= 1.0F);
        return;
    }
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

void SceneRenderer::DrawStructures(const Game& game, const BeatFrame& beat, const Shader* depth,
                                   bool pbr, bool classesOnly) const {
    if (pbr) {
        m_pbr.Materials().Bind(m_shader, Surface::Metal);
    }
    for (const auto& tower : game.Towers()) {
        if (tower.m1Combat) {
            // 阶段 2A：8 职业塔走 glTF 逐节点路径（与 F10 展示场共用同一份只读资产）
            const TowerGallery::Item* item = m_gallery.FindClassItem(tower.cls);
            if (item == nullptr || !item->mesh) {
                continue;
            }
            const auto pose = m_m1TowerVisuals.find(tower.combat.id);
            if (pose == m_m1TowerVisuals.end()) continue;
            const auto& vis = pose->second;
            const auto tint = SocketMaterialTint(tower, vis.modeBlend, game.SimTime());
            const glm::mat4 base = PlacedTowerFrame(game, tower, beat);
            const auto prevBaseIt = m_towerPrevModels.find(CellKey(tower.placement.cell));
            const glm::mat4& prevBase = prevBaseIt == m_towerPrevModels.end() ? base : prevBaseIt->second;
            const auto& parts = item->rig.Geometry().Parts();
            const int partCount = std::min(item->mesh->PartCount(),
                                           static_cast<int>(parts.size()));
            if (!depth) {
                m_shader.SetFloat("uHitFlash", HitFlash(tower.hitFlashRemaining));
                m_shader.SetFloat("uLighten", 0.0F);
            }
            // glTF 资产为单面材质：延迟 Pass 默认开启背面剔除会把外壳削掉一半，按两面渲染
            const GLboolean cullWasOn = glIsEnabled(GL_CULL_FACE) ? GL_TRUE : GL_FALSE;
            glDisable(GL_CULL_FACE);
            for (int part = 0; part < partCount; ++part) {
                const auto index = static_cast<std::size_t>(part);
                if (item->bowStringParts[index] || (item->bakedRibbonParts[index] & vis.physicalRibbons)) continue;
                const auto& factors = parts[static_cast<std::size_t>(part)].factors;
                if (factors.baseColor.a < 0.99F) {
                    continue; // 半透护盾 / 晶幕留给 WBOIT 通道
                }
                if (!item->droneDockPartBits.empty() &&
                    (item->droneDockPartBits[static_cast<std::size_t>(part)] & vis.deployedDocks)) continue;
                const int node = item->rig.PartNodes()[static_cast<std::size_t>(part)];
                const glm::mat4 local = (node >= 0 && static_cast<std::size_t>(node) < vis.world.size())
                    ? vis.world[static_cast<std::size_t>(node)] : glm::mat4(1.0F);
                const glm::mat4 prevLocal = (node >= 0 && static_cast<std::size_t>(node) < vis.prevWorld.size())
                    ? vis.prevWorld[static_cast<std::size_t>(node)] : local;
                const glm::mat4 model = base * local;
                if (depth != nullptr) {
                    depth->SetMat4("uModel", model);
                    item->mesh->DrawSubPart(part, *depth, m_pbr.Materials(), pbr);
                    continue;
                }
                m_shader.SetMat4("uModel", model);
                m_shader.SetMat4("uPrevModel", prevBase * prevLocal);
                m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
                m_shader.SetVec4("uTint", glm::vec4{1.0F});
                m_shader.SetFloat("uEmission", 0.0F);
                m_shader.SetFloat("uLightenLift", 0.0F);
                m_shader.SetFloat("uPrevLightenLift", 0.0F);
                m_shader.SetVec4("uModeEmission", item->socketGlowParts[index] ? tint : glm::vec4{0.0F});
                item->mesh->DrawSubPart(part, m_shader, m_pbr.Materials(), pbr);
            }
            if (!depth) m_shader.SetVec4("uModeEmission", glm::vec4{0.0F});
            if (cullWasOn) {
                glEnable(GL_CULL_FACE);
            }
            continue;
        }
        if (classesOnly) continue;
        const bool flooded = !tower.onPad && game.IsFlooded(tower.placement.cell);
        const float brightness = flooded ? 0.42F : ((tower.IsFrozen() || tower.IsStunned()) ? 0.68F : 1.0F);
        if (!depth) {
            m_shader.SetFloat("uHitFlash", HitFlash(tower.hitFlashRemaining));
        }
        const auto prevIt = m_towerPrevModels.find(CellKey(tower.placement.cell));
        const glm::mat4* prevM = (prevIt != m_towerPrevModels.end()) ? &prevIt->second : nullptr;
        DrawTower(PlacedTowerFrame(game, tower.placement, beat), tower.placement.preset, 1.0F, brightness, depth, prevM);
    }
    if (!depth) {
        m_shader.SetFloat("uHitFlash", 0.0F);
    }
    if (classesOnly) return;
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
        if (m_useStaticModels && m_staticAssets.rubble) {
            const auto model = glm::rotate(glm::translate(glm::mat4{1.0F}, game.Grid().CellCenter(cell)),
                                           0.32F, {0.0F, 1.0F, 0.0F});
            DrawStaticMesh(*m_staticAssets.rubble, model, {1.0F, 1.0F, 1.0F, 1.0F}, depth, pbr);
        } else {
            DrawMesh(m_cube, glm::scale(RockTransform(game.Grid().CellCenter(cell)), kRockSize),
                     {0.61F, 0.48F, 0.37F, 1.0F}, depth);
        }
    }
    const float simNow = game.SimTime();
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health <= 0) continue;
        const glm::mat4 model = BreachableRockTransform(game, rock);
        const float hpRatio = rock.maxHealth > 0
            ? std::clamp(static_cast<float>(rock.health) / static_cast<float>(rock.maxHealth), 0.0F, 1.0F) : 1.0F;
        const float dmg = 1.0F - hpRatio;
        const float pulse = 0.80F + 0.20F * std::sin(simNow * (hpRatio <= 0.34F ? 8.0F : 3.5F));
        const glm::vec3 tint = glm::mix(glm::vec3{0.84F, 0.78F, 0.70F}, glm::vec3{0.92F, 0.68F, 0.54F}, dmg);
        if (!depth) {
            m_shader.SetFloat("uHitFlash", ObstacleHitFlash(rock.cell, simNow));
            m_shader.SetVec3("uCombatEmission", dmg > 0.01F ? glm::vec3{0.24F, 0.07F, 0.015F} * (dmg * dmg * pulse) : glm::vec3{0.0F});
        }
        if (m_useStaticModels && m_staticAssets.rubble) {
            DrawStaticMesh(*m_staticAssets.rubble, model, {tint, 1.0F}, depth, pbr);
        } else {
            const glm::vec3 base = game.Grid().CellCenter(rock.cell) + ObstacleMicroShake(rock.cell, simNow);
            DrawMesh(m_cube, glm::scale(glm::translate(glm::mat4{1.0F}, base + glm::vec3{0.0F, 0.36F, 0.0F}),
                                        {0.72F, 0.72F, 0.68F}), {tint * 0.65F, 1.0F}, depth);
        }
    }
    if (!depth) {
        m_shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
    }
    for (const auto& pillar : game.Pillars()) {
        if (pillar.collapsed) {
            continue;
        }
        const glm::vec3 shake = pillar.fallStep ? glm::vec3{0.0F} : ObstacleMicroShake(pillar.cell, simNow);
        const auto model = PillarTransform(game.Grid().CellCenter(pillar.cell) + shake, pillar);
        const auto prevIt = m_pillarPrevModels.find(CellKey(pillar.cell));
        const glm::mat4* prevM = (prevIt != m_pillarPrevModels.end()) ? &prevIt->second : nullptr;
        constexpr float width = kPillarWidth;
        const float dmg = 1.0F - std::clamp(static_cast<float>(pillar.health) / static_cast<float>(Game::kPillarHealth), 0.0F, 1.0F);
        const float pulse = 0.82F + 0.18F * std::sin(simNow * (pillar.health == 0 ? 8.5F : 4.0F));
        if (!depth) {
            m_shader.SetFloat("uHitFlash", HitFlash(pillar.hitFlashRemaining));
            m_shader.SetVec3("uCombatEmission", dmg > 0.01F ? glm::vec3{0.22F, 0.07F, 0.015F} * (dmg * dmg * pulse) : glm::vec3{0.0F});
        }
        if (m_useStaticModels && m_staticAssets.pillar) {
            const glm::vec4 tint = pillar.health == 0 ? glm::vec4{1.10F, 0.78F, 0.54F, 1.0F}
                                                      : glm::vec4{glm::mix(glm::vec3{1.0F}, glm::vec3{1.04F, 0.90F, 0.78F}, dmg), 1.0F};
            DrawStaticMesh(*m_staticAssets.pillar, model, tint, depth, pbr, prevM);
            continue;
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
        m_shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
    }
    if (!game.Level().fungiProps.empty() && m_useStaticModels && m_staticAssets.mushroomCluster) {
        const auto& props = game.Level().fungiProps;
        for (std::size_t i = 0; i < props.size(); ++i) {
            const auto& prop = props[i];
            if (prop.kind != FungiKind::Cluster) continue;
            const glm::mat4 model = FungiModelMatrix(game.Grid(), prop, beat);
            const glm::mat4* prevM = (i < m_fungiPrevModels.size()) ? &m_fungiPrevModels[i] : nullptr;
            DrawStaticMesh(*m_staticAssets.mushroomCluster, model, {prop.color, 1.0F}, depth, pbr, prevM);
            if (!depth) {
                ++m_lastCpuStaticObjects;
                m_lastCpuStaticSubmeshes += m_staticAssets.mushroomCluster->PartCount();
                m_lastCpuStaticDrawCalls += m_staticAssets.mushroomCluster->PartCount();
            }
        }
    }
}

void SceneRenderer::DrawFungiOpaque(const Game& game, const BeatFrame& beat, const RenderSettings& settings,
                                    const Shader* depth) const {
    const auto& props = game.Level().fungiProps;
    if (props.empty()) {
        return;
    }
    const bool pbr = settings.pbr.enabled;
    const float emScale = settings.fungi.emissionScale;
    for (std::size_t i = 0; i < props.size(); ++i) {
        const auto& prop = props[i];
        if (prop.kind == FungiKind::Cluster) {
            continue;
        }
        const StaticMesh* mesh = (prop.kind == FungiKind::Jelly)
            ? m_staticAssets.mushroomJelly.get()
            : m_staticAssets.mushroomGlass.get();
        if (!mesh) {
            continue;
        }
        const glm::mat4 model = FungiModelMatrix(game.Grid(), prop, beat);
        if (depth) {
            depth->SetMat4("uModel", model);
            mesh->Draw();
            continue;
        }
        const glm::mat4& prevModel = (i < m_fungiPrevModels.size()) ? m_fungiPrevModels[i] : model;
        m_shader.SetMat4("uModel", model);
        m_shader.SetMat4("uPrevModel", prevModel);
        m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
        if (prop.kind == FungiKind::Jelly) {
            m_shader.SetFloat("uSssParam", 0.0F);
            // Part 0: Moody tinted stem (rely on subtle 0.22 GLB emissive map, zero additive blowout)
            m_shader.SetVec4("uTint", glm::vec4{glm::mix(glm::vec3{0.24F}, prop.color, 0.58F), 1.0F});
            m_shader.SetFloat("uEmission", 0.0F);
            mesh->DrawSubPart(0, m_shader, m_pbr.Materials(), pbr);
            // Part 2: Deep saturated psychedelic inner spore nucleus (rely on 0.88 GLB emissive map)
            m_shader.SetVec4("uTint", glm::vec4{prop.color * 0.78F, 1.0F});
            m_shader.SetFloat("uEmission", 0.04F * emScale);
            mesh->DrawSubPart(2, m_shader, m_pbr.Materials(), pbr);
        } else {
            // Giant Wide-Canopy Non-Emissive Warm-Orange Jelly Umbrella (100% Opaque G-Buffer + Broad Solid Shadow + Profile 0 SSSS!)
            // Part 0: Thick creamy-beige organic stalk (emissive = 0, moderate Profile 0 SSS)
            m_shader.SetFloat("uSssParam", 0.72F);
            m_shader.SetVec4("uTint", glm::vec4{0.96F, 0.93F, 0.88F, 1.0F});
            m_shader.SetFloat("uEmission", 0.0F);
            mesh->DrawSubPart(0, m_shader, m_pbr.Materials(), pbr);
            // Part 1: Wide sweeping warm-orange-to-apricot canopy with cream spots (roughness 0.16-0.26, emissive = 0, rich Profile 0 SSS!)
            m_shader.SetFloat("uSssParam", 0.94F);
            m_shader.SetVec4("uTint", glm::vec4{prop.color, 1.0F});
            m_shader.SetFloat("uEmission", 0.0F);
            mesh->DrawSubPart(1, m_shader, m_pbr.Materials(), pbr);
            // Part 2: Wide warm cream-apricot underside gills (emissive = 0, translucent rim Profile 0 SSS)
            m_shader.SetFloat("uSssParam", 0.86F);
            m_shader.SetVec4("uTint", glm::vec4{0.96F, 0.90F, 0.82F, 1.0F});
            m_shader.SetFloat("uEmission", 0.0F);
            mesh->DrawSubPart(2, m_shader, m_pbr.Materials(), pbr);
        }
    }
    if (!depth) {
        m_shader.SetFloat("uSssParam", 0.0F);
        m_shader.SetFloat("uEmission", 0.0F);
        m_shader.SetVec4("uTint", glm::vec4{1.0F});
    }
}

void SceneRenderer::DrawFungiTranslucent(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                                         const BeatFrame& beat, const RenderSettings& settings,
                                         GLuint colorCopy, GLuint depthCopy, bool oit) const {
    const auto& props = game.Level().fungiProps;
    if (props.empty()) {
        return;
    }
    const glm::vec3 eye = camera.Position();
    const glm::vec3 sunDir = m_shadowMap.LightDirection();
    const glm::vec3 sunCol = m_pbr.SunRadiance(settings.pbr);
    const float animTime = game.GetEnvironment().AnimationTime();
    const bool canRefract = (colorCopy != 0 && depthCopy != 0);

    glEnable(GL_CULL_FACE);
    if (canRefract) {
        glBindTextureUnit(4, colorCopy);
        glBindTextureUnit(5, depthCopy);
    }

    // 1) Subsurface Bioluminescent Jelly Caps (Part 1 of mushroom_jelly.glb)
    if (m_staticAssets.mushroomJelly) {
        m_jellyShader.Use();
        m_jellyShader.SetMat4("uViewProj", viewProjection);
        m_jellyShader.SetVec3("uEye", eye);
        m_jellyShader.SetVec3("uSun", sunDir);
        m_jellyShader.SetVec3("uSunColor", sunCol);
        m_jellyShader.SetFloat("uTime", animTime);
        m_jellyShader.SetFloat("uSssStrength", settings.fungi.jellySss);
        m_jellyShader.SetFloat("uEmissionScale", settings.fungi.emissionScale);
        m_jellyShader.SetInt("uRefract", canRefract ? 1 : 0);
        m_jellyShader.SetInt("uOit", oit ? 1 : 0);
        for (const auto& prop : props) {
            if (prop.kind != FungiKind::Jelly) continue;
            const glm::mat4 model = FungiModelMatrix(game.Grid(), prop, beat);
            m_jellyShader.SetMat4("uModel", model);
            m_jellyShader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
            m_jellyShader.SetVec3("uTint", prop.color);
            m_staticAssets.mushroomJelly->DrawSubPartTextured(1, m_fallbackWhite, m_fallbackNormal, m_fallbackBlack);
        }
    }

    // Giant warm-orange umbrellas (mushroom_glass.glb) are 100% pure Opaque G-Buffer PBR (zero WBOIT / zero emissive!).
    glDisable(GL_CULL_FACE);
    glBindTextures(0, 6, nullptr);
}

void SceneRenderer::DrawPortalFrames(const Game& game, const RenderSettings& settings, const Shader* depth,
                                     std::optional<TileCoord> skipCell) const {
    if (game.Portals().empty()) {
        return;
    }
    const auto& grid = game.Grid();
    const bool pbr = settings.pbr.enabled && !depth;
    if (pbr) {
        m_pbr.Materials().Bind(m_shader, Surface::Stone);
    }
    for (const auto& portal : game.Portals()) {
        for (const auto& [cell, facing] : std::array<std::pair<TileCoord, Facing>, 2>{
                 {{portal.entryCell, portal.entryFacing}, {portal.exitCell, portal.exitFacing}}}) {
            if (skipCell && *skipCell == cell) {
                continue;
            }
            const glm::mat4 frame = PortalRenderer::PortalFrame(grid, cell, facing);
            const auto drawPart = [&](glm::vec3 localPos, glm::vec3 size, glm::vec4 color, float em) {
                const glm::mat4 m = glm::scale(glm::translate(frame, localPos), size);
                if (!depth) {
                    m_shader.SetFloat("uEmission", em);
                }
                DrawMesh(m_cube, m, color, depth);
            };
            // Grounded carved dark-basalt threshold plinth, gothic jamb pillars & arched crown lintel.
            const glm::vec4 stone{0.14F, 0.16F, 0.21F, 1.0F};
            const glm::vec4 trim{0.09F, 0.11F, 0.15F, 1.0F};
            drawPart({0.0F, -0.525F, 0.0F}, {0.98F, 0.07F, 0.24F}, stone, 0.0F);
            drawPart({-0.44F, 0.00F, 0.0F}, {0.14F, 1.12F, 0.19F}, stone, 0.0F);
            drawPart({ 0.44F, 0.00F, 0.0F}, {0.14F, 1.12F, 0.19F}, stone, 0.0F);
            drawPart({0.0F,  0.56F, 0.0F}, {1.06F, 0.15F, 0.22F}, trim,  0.0F);
            drawPart({0.0F,  0.65F, 0.0F}, {0.34F, 0.10F, 0.24F}, stone, 0.0F);
            // Glowing paired-color rune strips along inner jambs & keystone (feeds Bloom + SSR!).
            const glm::vec4 rune{portal.color * 1.05F, 1.0F};
            drawPart({-0.375F, 0.02F, 0.0F}, {0.032F, 0.96F, 0.20F}, rune, 0.75F);
            drawPart({ 0.375F, 0.02F, 0.0F}, {0.032F, 0.96F, 0.20F}, rune, 0.75F);
            drawPart({ 0.000F, 0.50F, 0.0F}, {0.78F, 0.042F, 0.21F}, rune, 0.82F);
        }
    }
    if (!depth) {
        m_shader.SetFloat("uEmission", 0.0F);
        m_shader.SetVec4("uTint", glm::vec4{1.0F});
    }
}

void SceneRenderer::RenderPortals(const Game& game, const glm::mat4& mainView,
                                  const glm::mat4& mainUnjitteredProj, const glm::vec3& mainEye,
                                  const BeatFrame& beat, const RenderSettings& settings) {
    const auto& portals = game.Portals();
    if (portals.empty()) {
        return;
    }
    const int doorCount = std::min(static_cast<int>(portals.size()) * 2, PortalRenderer::kMaxSlots);
    m_portals.EnsureSlots(doorCount, settings.portal.resolution);
    if (m_portals.SlotCount() == 0) {
        return;
    }
    ++m_portalFrameIndex;

    const auto& grid = game.Grid();
    const Environment& environment = game.GetEnvironment();
    const auto preset = game.Level().defaultAtmosphere.preset;
    const auto visualState = VisualEnvironment(preset, environment.State());
    const bool dark = visualState == EnvironmentState::Darkness;
    const bool frost = visualState == EnvironmentState::Freeze;
    const bool storm = visualState == EnvironmentState::OriginiumStorm;

    m_pbr.Ibl().BindLighting(m_pbr.UsesDynamicIbl());
    m_lights.Bind();

    // Lightweight forward shadow/LTC settings for offscreen portal apertures:
    // avoids 64-tap PCSS blocker search & 32-light per-pixel LTC inside every portal layer
    // (< 0.25 ms per door at 512x512).
    ShadowSettings portalShadows = settings.shadows;
    portalShadows.pcfMode = 0; // Single-tap CSM shadow inside offscreen portals (fast!)
    LtcSettings portalLtc = settings.ltc;
    portalLtc.enabled = false;

    // 1) Build one job per door, reject apertures that are outside the main-camera
    //    frustum or face away from it, then spend an 8-door offscreen budget per frame.
    struct DoorJob {
        int slot = 0;
        TileCoord dstCell{};
        glm::mat4 srcFrame{1.0F};
        glm::mat4 dstFrame{1.0F};
        glm::vec3 center{0.0F};
        float distance = 0.0F;
        bool visible = false;
        bool frontFacing = false;
        bool update = false;
    };
    constexpr float kPortalCullRadius = 0.88F; // covers the 0.78 x 1.00 aperture + gothic frame
    const int pairCount = doorCount / 2;
    const auto frustum = FrustumPlanes(mainUnjitteredProj * mainView);
    std::vector<DoorJob> jobs;
    jobs.reserve(static_cast<std::size_t>(doorCount));
    for (int p = 0; p < pairCount; ++p) {
        const auto& pair = portals[static_cast<std::size_t>(p)];
        const glm::mat4 frames[2]{PortalRenderer::PortalFrame(grid, pair.entryCell, pair.entryFacing),
                                  PortalRenderer::PortalFrame(grid, pair.exitCell, pair.exitFacing)};
        const TileCoord dstCells[2]{pair.exitCell, pair.entryCell};
        for (int dir = 0; dir < 2; ++dir) {
            DoorJob job;
            job.slot = p * 2 + dir;
            job.dstCell = dstCells[dir];
            job.srcFrame = frames[dir];
            job.dstFrame = frames[1 - dir];
            job.center = glm::vec3(frames[dir][3]);
            job.distance = glm::distance(mainEye, job.center);
            job.visible = SphereInFrustum(frustum, job.center, kPortalCullRadius);
            // Aperture normal is +Z of the frame: only the camera-facing side refreshes
            // (togglable; disabling it restores the 360-degree flipped virtual camera).
            job.frontFacing = !settings.portal.cullBackface ||
                              glm::dot(mainEye - job.center, glm::vec3(frames[dir][2])) > 0.02F;
            jobs.push_back(job);
        }
    }
    std::vector<int> ranked;
    ranked.reserve(jobs.size());
    for (int i = 0; i < static_cast<int>(jobs.size()); ++i) {
        if (jobs[i].visible && jobs[i].frontFacing) {
            ranked.push_back(i);
        }
    }
    std::sort(ranked.begin(), ranked.end(), [&](int a, int b) {
        return jobs[static_cast<std::size_t>(a)].distance < jobs[static_cast<std::size_t>(b)].distance;
    });
    int remoteOrdinal = 0;
    const bool paused = game.IsPaused();
    const int offscreenBudget = std::clamp(settings.portal.offscreenBudget, 2, PortalRenderer::kMaxSlots);
    for (int n = 0; n < static_cast<int>(ranked.size()); ++n) {
        DoorJob& job = jobs[static_cast<std::size_t>(ranked[static_cast<std::size_t>(n)])];
        if (n < offscreenBudget || paused) {
            // Nearest doors stay fully live every frame. While paused the simulation is
            // frozen, so refreshing every door keeps pause-to-pause pixels bit-identical.
            job.update = true;
        } else {
            // Distant doors alternate frames and reuse last frame's layer texture.
            job.update = ((m_portalFrameIndex + static_cast<std::uint32_t>(remoteOrdinal)) & 1U) == 0U;
            ++remoteOrdinal;
        }
    }

    GLint prevViewport[4]{};
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    GLint prevFbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFbo);

    for (const DoorJob& job : jobs) {
        if (!job.update) {
            continue;
        }
        if (!m_portals.BeginSlot(job.slot)) {
            continue;
        }
        const PortalVirtualCamera vc = PortalRenderer::ComputeVirtualCamera(
            mainView, mainUnjitteredProj, mainEye, job.srcFrame, job.dstFrame, settings.portal.obliqueClip);
        if (!vc.valid) {
            m_portals.EndSlot();
            continue;
        }
        const glm::mat4 portalVP = vc.projection * vc.view;
        const TileCoord dstCell = job.dstCell;

            // 1) Forward terrain (no POM, full 4-layer Height-Lerp PBR + wetness + lightweight CSM + lights)
            glBindTextureUnit(0, m_terrainTexture);
            glBindTextureUnit(1, m_groundEffects->Id());
            m_terrainShader.Use();
            m_terrainShader.SetInt("uWriteGBuffer", 0);
            m_shadowMap.ConfigureLighting(m_terrainShader, portalShadows);
            m_pbr.Configure(m_terrainShader, settings.pbr);
            m_lights.Configure(m_terrainShader);
            m_terrainShader.SetInt("uLightCount", std::min(m_lights.Count(), 6));
            m_ltc.Configure(m_terrainShader, portalLtc);
            m_terrainShader.SetInt("uSpotShadowsEnabled", 0);
            m_terrainShader.SetMat4("uViewProjection", portalVP);
            m_terrainShader.SetMat4("uUnjitteredViewProj", portalVP);
            m_terrainShader.SetMat4("uPrevViewProj", portalVP);
            m_terrainShader.SetMat4("uModel", glm::mat4{1.0F});
            m_terrainShader.SetMat4("uPrevModel", glm::mat4{1.0F});
            m_terrainShader.SetMat3("uNormalMatrix", glm::mat3{1.0F});
            m_terrainShader.SetVec4("uTint", glm::vec4{1.0F});
            m_terrainShader.SetFloat("uLightenLift", 0.0F);
            m_terrainShader.SetFloat("uPrevLightenLift", 0.0F);
            m_terrainShader.SetVec3("uGrid", m_gridTransform);
            m_terrainShader.SetInt("uDarkness", dark);
            m_terrainShader.SetInt("uStormAtmosphere", storm);
            m_terrainShader.SetInt("uFrostSurface", frost);
            m_terrainShader.SetVec3("uEye", vc.eye);
            m_terrainShader.SetInt("uLit", 1);
            m_terrainShader.SetInt("uPomEnabled", 0);
            m_terrainShader.SetInt("uPortalResonance", true);
            m_terrainShader.SetFloat("uAnimationTime", environment.AnimationTime());
            m_terrainShader.SetInt("uTerrainPbrEnabled", settings.terrain.enabled ? 1 : 0);
            m_terrainShader.SetFloat("uHeightBlendDepth", settings.terrain.heightBlendDepth);
            m_terrainShader.SetFloat("uMarkerPreserve", settings.terrain.markerPreserve);
            m_terrainShader.SetInt("uDynamicWetness", settings.terrain.dynamicWetness ? 1 : 0);
            m_terrainShader.SetFloat("uWetDarken", settings.terrain.wetDarken);
            m_terrainShader.SetFloat("uRainWetness", preset == AtmospherePreset::NeonRainNight ? 0.72F : 0.0F);
            m_terrainShader.SetFloat("uWetMinRoughness", settings.terrain.wetMinRoughness);
            m_terrainShader.SetInt("uViewWetness", 0);
            const glm::vec2 wMin = m_fluidSim.GridMin();
            const glm::vec2 wSize = m_fluidSim.GridSize();
            glUniform2f(glGetUniformLocation(m_terrainShader.Id(), "uWaterGridMin"), wMin.x, wMin.y);
            glUniform2f(glGetUniformLocation(m_terrainShader.Id(), "uWaterGridSize"), wSize.x, wSize.y);
            m_terrainMaterials.Bind(7);
            glBindTextureUnit(10, m_fluidSim.WetnessTexture());
            glBindTextureUnit(11, m_terrainWeightTexture);
            m_map.Draw();
            TerrainMaterials::Unbind(7);
            glBindTextureUnit(10, 0);
            glBindTextureUnit(11, 0);

            // 2) Forward static structures, towers, mushroom clusters, hero glowing mushrooms & other portals
            m_shader.Use();
            m_shader.SetInt("uWriteGBuffer", 0);
            m_shadowMap.ConfigureLighting(m_shader, portalShadows);
            m_pbr.Configure(m_shader, settings.pbr);
            m_lights.Configure(m_shader);
            m_shader.SetInt("uLightCount", std::min(m_lights.Count(), 6));
            m_ltc.Configure(m_shader, portalLtc);
            m_shader.SetInt("uSpotShadowsEnabled", 0);
            m_shader.SetMat4("uViewProjection", portalVP);
            m_shader.SetMat4("uUnjitteredViewProj", portalVP);
            m_shader.SetMat4("uPrevViewProj", portalVP);
            m_shader.SetFloat("uPrevLightenLift", 0.0F);
            m_shader.SetVec3("uGrid", m_gridTransform);
            m_shader.SetInt("uDarkness", dark);
            m_shader.SetInt("uStormAtmosphere", storm);
            m_shader.SetInt("uFrostSurface", 0);
            m_shader.SetVec3("uEye", vc.eye);
            m_shader.SetInt("uLit", 1);
            DrawStructures(game, beat, nullptr, settings.pbr.enabled);
            if (m_backdrop.HasInkPeakSurfaces()) {
                m_backdrop.DrawInkPeaks(portalVP, portalVP, portalVP,
                                        vc.eye, m_shadowMap.LightDirection(),
                                        m_pbr.Materials(), false);
            }
            if (m_backdrop.HasFoliageSurfaces()) {
                m_backdrop.DrawFoliage(portalVP, portalVP, portalVP,
                                       vc.eye, m_shadowMap.LightDirection(),
                                       environment.AnimationTime(), settings.pbr.normalStrength,
                                       m_pbr.Materials(), false, false);
            }
            if (m_backdrop.HasOceanSurfaces()) {
                m_backdrop.DrawOcean(portalVP, portalVP, portalVP,
                                     vc.eye, m_shadowMap.LightDirection(),
                                     environment.AnimationTime(), settings.pbr.normalStrength,
                                     false, false);
            }
            if (m_backdrop.HasStargateSurfaces()) {
                m_backdrop.DrawStargates(portalVP, portalVP, portalVP,
                                         vc.eye, m_shadowMap.LightDirection(),
                                         environment.AnimationTime(), false);
            }
            DrawDrones(nullptr, settings.pbr.enabled, false);
            // Hollow-cube spawn / goal gates must also appear inside portal views.
            DrawGateMarkers(game, nullptr);
            m_shader.SetFloat("uEmission", 0.0F);
            m_shader.SetVec4("uTint", glm::vec4{1.0F});
            // Draw glowing hero jelly & stained-glass mushrooms (including caps!) so portal view is vibrant!
            const float emScale = settings.fungi.emissionScale;
            for (const auto& prop : game.Level().fungiProps) {
                if (prop.kind == FungiKind::Cluster) continue;
                const StaticMesh* mesh = (prop.kind == FungiKind::Jelly)
                    ? m_staticAssets.mushroomJelly.get()
                    : m_staticAssets.mushroomGlass.get();
                if (!mesh) continue;
                const glm::mat4 m = FungiModelMatrix(grid, prop, beat);
                m_shader.SetMat4("uModel", m);
                m_shader.SetMat4("uPrevModel", m);
                m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(m)));
                if (prop.kind == FungiKind::Jelly) {
                    // Stem
                    m_shader.SetVec4("uTint", glm::vec4{glm::mix(glm::vec3{0.24F}, prop.color, 0.58F), 1.0F});
                    m_shader.SetFloat("uEmission", 0.0F);
                    mesh->DrawSubPart(0, m_shader, m_pbr.Materials(), settings.pbr.enabled);
                    // Cap & Core (moody jewel-toned bioluminescence inside portal view!)
                    m_shader.SetVec4("uTint", glm::vec4{prop.color * 0.72F, 1.0F});
                    m_shader.SetFloat("uEmission", 0.06F * emScale);
                    mesh->DrawSubPart(1, m_shader, m_pbr.Materials(), settings.pbr.enabled);
                    m_shader.SetVec4("uTint", glm::vec4{prop.color * 0.78F, 1.0F});
                    m_shader.SetFloat("uEmission", 0.05F * emScale);
                    mesh->DrawSubPart(2, m_shader, m_pbr.Materials(), settings.pbr.enabled);
                } else {
                    // Giant Wide-Canopy Non-Emissive Warm-Orange Jelly Umbrella (emissive = 0 inside portals too!)
                    m_shader.SetVec4("uTint", glm::vec4{0.96F, 0.93F, 0.88F, 1.0F});
                    m_shader.SetFloat("uEmission", 0.0F);
                    mesh->DrawSubPart(0, m_shader, m_pbr.Materials(), settings.pbr.enabled);
                    m_shader.SetVec4("uTint", glm::vec4{prop.color, 1.0F});
                    m_shader.SetFloat("uEmission", 0.0F);
                    mesh->DrawSubPart(1, m_shader, m_pbr.Materials(), settings.pbr.enabled);
                    m_shader.SetVec4("uTint", glm::vec4{0.96F, 0.90F, 0.82F, 1.0F});
                    m_shader.SetFloat("uEmission", 0.0F);
                    mesh->DrawSubPart(2, m_shader, m_pbr.Materials(), settings.pbr.enabled);
                }
            }
            m_shader.SetFloat("uEmission", 0.0F);
            m_shader.SetVec4("uTint", glm::vec4{1.0F});
            // Solid interior dam-masonry backing strictly inside the raised cliff behind each exit portal:
            // heightfield meshes are hollow shells, so adding the closed masonry volume inside {3,3} & {11,1}
            // accurately blocks the virtual camera when Oblique Clip is OFF, and vanishes cleanly when ON!
            if (!game.Level().fungiProps.empty()) {
                if (settings.pbr.enabled) {
                    m_pbr.Materials().Bind(m_shader, Surface::Stone);
                }
                const glm::vec3 damA = grid.CellCenter({3, 3});
                DrawBox({damA.x, 0.78F, damA.z}, {0.94F, 1.54F, 0.96F}, {0.36F, 0.34F, 0.32F, 1.0F}, nullptr);
                DrawBox({damA.x - 0.48F, 0.82F, damA.z}, {0.04F, 0.24F, 0.84F}, {0.82F, 0.44F, 0.14F, 1.0F}, nullptr);
                const glm::vec3 pierB = grid.CellCenter({11, 1});
                DrawBox({pierB.x, 0.90F, pierB.z}, {0.96F, 1.78F, 0.94F}, {0.34F, 0.33F, 0.35F, 1.0F}, nullptr);
            }
            DrawPortalFrames(game, settings, nullptr, dstCell);
            DrawSceneProps(game, settings.pbr.enabled);

            // 3) Live animated skinned monsters inside the destination view!
            if (HasSkinnedEnemy() && !game.Enemies().empty()) {
                m_skinnedShader.Use();
                m_skinnedShader.SetInt("uWriteGBuffer", 0);
                m_shadowMap.ConfigureLighting(m_skinnedShader, portalShadows);
                m_pbr.Configure(m_skinnedShader, settings.pbr);
                m_lights.Configure(m_skinnedShader);
                m_skinnedShader.SetInt("uLightCount", std::min(m_lights.Count(), 6));
                m_ltc.Configure(m_skinnedShader, portalLtc);
                m_skinnedShader.SetInt("uSpotShadowsEnabled", 0);
                m_skinnedShader.SetMat4("uViewProjection", portalVP);
                m_skinnedShader.SetMat4("uUnjitteredViewProj", portalVP);
                m_skinnedShader.SetMat4("uPrevViewProj", portalVP);
                m_skinnedShader.SetVec3("uGrid", m_gridTransform);
                m_skinnedShader.SetInt("uDarkness", dark);
                m_skinnedShader.SetInt("uStormAtmosphere", storm);
                m_skinnedShader.SetInt("uFrostSurface", 0);
                m_skinnedShader.SetVec3("uEye", vc.eye);
                m_skinnedShader.SetInt("uLit", 1);
                m_skinnedShader.SetVec4("uResonance", glm::vec4{0.0F});
                for (std::size_t i = 0; i < game.Enemies().size(); ++i) {
                    if (game.Enemies()[i].inStasis) continue;
                    const auto& pose = m_enemyPoses[i];
                    if (!pose.mesh) continue;
                    m_skinnedShader.SetFloat("uEmission", 0.0F);
                    m_skinnedShader.SetFloat("uHitFlash", HitFlash(game.Enemies()[i].hitFlashRemaining));
                    m_skinnedShader.SetFloat("uLighten", pose.lift > 0.0F ? 1.0F : 0.0F);
                    m_skinnedShader.SetVec4("uTint", EnemyModelTint(game, game.Enemies()[i]));
                    m_skinnedShader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(pose.model)));
                    SetEnemyPose(pose, m_skinnedShader, nullptr);
                    pose.mesh->DrawMaterials(m_skinnedShader, m_pbr.Materials(), settings.pbr.enabled,
                                             pose.mesh == m_bossMesh.get());
                }
            }

            // 4) Physical twilight sky behind destination terrain!
            if (settings.pbr.enabled && settings.pbr.skybox) {
                m_pbr.DrawSky(portalVP, vc.eye, settings.atmosphere, game.GetEnvironment().AnimationTime());
            }
            DrawPortalDecorations(game, portalVP, vc.eye, settings);
        m_portals.EndSlot();
        m_portals.MarkSlotReady(job.slot);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    glDepthFunc(GL_LESS);
}

void SceneRenderer::DrawPortalSurfaces(const Game& game, const glm::mat4& viewProjection,
                                       const glm::mat4& unjitteredViewProj,
                                       const RenderSettings& settings) const {
    const auto& portals = game.Portals();
    if (portals.empty()) {
        return;
    }
    const auto& grid = game.Grid();
    const float animTime = game.GetEnvironment().AnimationTime();
    const int pairCount = std::min(static_cast<int>(portals.size()), PortalRenderer::kMaxSlots / 2);
    for (int p = 0; p < pairCount; ++p) {
        const auto& pair = portals[static_cast<std::size_t>(p)];
        const glm::mat4 entryFrame = PortalRenderer::PortalFrame(grid, pair.entryCell, pair.entryFacing);
        const glm::mat4 exitFrame = PortalRenderer::PortalFrame(grid, pair.exitCell, pair.exitFacing);
        m_portals.DrawSurface(p * 2 + 0, entryFrame, pair.color, viewProjection, unjitteredViewProj,
                              animTime, settings.portal);
        m_portals.DrawSurface(p * 2 + 1, exitFrame, pair.color, viewProjection, unjitteredViewProj,
                              animTime, settings.portal);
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
            DrawMesh(m_iceShell, PlacedTowerFrame(game, tower, beat),
                     {0.53F, 0.89F, 1.0F, 0.55F});
        }
    }
    glDisable(GL_CULL_FACE);
}

void SceneRenderer::DrawTileOverlay(const glm::vec3& top, float width, const glm::vec4& color) const {
    const glm::mat4 model = glm::scale(glm::translate(glm::mat4{1.0F}, top), {width, 1.0F, width});
    DrawMesh(m_quad, model, color);
}

void SceneRenderer::DrawTileFrame(const glm::vec3& top, float width, const glm::vec4& fill,
                                  const glm::vec4& border, float borderRatio) const {
    const float edge = std::max(0.025F, width * borderRatio);
    const float inner = std::max(0.01F, width - 2.0F * edge);
    if (fill.a > 0.001F) {
        DrawTileOverlay(top, inner, fill);
    }
    if (border.a > 0.001F) {
        const float half = 0.5F * (width - edge);
        const glm::vec3 raised = top + glm::vec3{0.0F, 0.002F, 0.0F};
        DrawMesh(m_quad, glm::scale(glm::translate(glm::mat4{1.0F}, raised + glm::vec3{0.0F, 0.0F, -half}),
                                    {width, 1.0F, edge}), border);
        DrawMesh(m_quad, glm::scale(glm::translate(glm::mat4{1.0F}, raised + glm::vec3{0.0F, 0.0F, half}),
                                    {width, 1.0F, edge}), border);
        DrawMesh(m_quad, glm::scale(glm::translate(glm::mat4{1.0F}, raised + glm::vec3{-half, 0.0F, 0.0F}),
                                    {edge, 1.0F, inner}), border);
        DrawMesh(m_quad, glm::scale(glm::translate(glm::mat4{1.0F}, raised + glm::vec3{half, 0.0F, 0.0F}),
                                    {edge, 1.0F, inner}), border);
    }
}

void SceneRenderer::DrawFacingIndicator(const glm::vec3& top, Facing facing, float width,
                                        const glm::vec4& color, bool emphasized) const {
    const TileCoord step = ForwardStep(facing);
    const glm::vec3 fwd{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
    const glm::vec3 right{-fwd.z, 0.0F, fwd.x};
    const float yaw = FacingToYaw(facing);
    const float baseLift = 0.005F;
    const glm::mat4 barBase = glm::rotate(
        glm::translate(glm::mat4{1.0F}, top + fwd * (width * 0.42F) + glm::vec3{0.0F, baseLift, 0.0F}),
        yaw, {0.0F, 1.0F, 0.0F});
    DrawMesh(m_quad, glm::scale(barBase, {width * 0.72F, 1.0F, width * (emphasized ? 0.14F : 0.10F)}), color);
    const float armLen = width * (emphasized ? 0.30F : 0.24F);
    const float armThick = width * (emphasized ? 0.095F : 0.075F);
    const glm::vec3 tip = top + fwd * (width * 0.28F) + glm::vec3{0.0F, baseLift + 0.002F, 0.0F};
    for (const float sign : {-1.0F, 1.0F}) {
        const glm::vec3 center = tip - fwd * (armLen * 0.35F) + right * (sign * armLen * 0.35F);
        const glm::mat4 wing = glm::rotate(glm::translate(glm::mat4{1.0F}, center),
                                           yaw + sign * 0.785398F, {0.0F, 1.0F, 0.0F});
        DrawMesh(m_quad, glm::scale(wing, {armThick, 1.0F, armLen}), color);
    }
}

void SceneRenderer::DrawClassGhost(const glm::mat4& model, td::TowerClass cls, bool legal) const {
    const TowerGallery::Item* item = m_gallery.FindClassItem(cls);
    if (item == nullptr || !item->mesh) {
        return;
    }
    const GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevDepthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthMask);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);

    m_shader.SetInt("uLit", 1);
    m_shader.SetInt("uGlowObject", 0);
    m_shader.SetFloat("uHitFlash", 0.0F);
    m_shader.SetFloat("uLightenLift", 0.0F);
    m_shader.SetFloat("uPrevLightenLift", 0.0F);
    m_shader.SetFloat("uEmission", 0.0F);
    const glm::vec4 ghostTint = legal
        ? glm::vec4{0.34F, 0.96F, 0.84F, 0.56F}
        : glm::vec4{1.00F, 0.26F, 0.26F, 0.60F};
    const glm::vec3 ghostGlow = legal
        ? glm::vec3{0.10F, 0.36F, 0.32F}
        : glm::vec3{0.44F, 0.07F, 0.07F};
    m_shader.SetVec4("uTint", ghostTint);
    m_shader.SetVec3("uCombatEmission", ghostGlow);
    m_shader.SetVec4("uModeEmission", glm::vec4{0.0F});

    const auto& parts = item->rig.Geometry().Parts();
    const int partCount = std::min(item->mesh->PartCount(), static_cast<int>(parts.size()));
    const auto& partNodes = item->rig.PartNodes();
    for (int part = 0; part < partCount; ++part) {
        const auto index = static_cast<std::size_t>(part);
        if (item->bowStringParts[index]) continue;
        const int node = partNodes[index];
        const glm::mat4 local = (node >= 0 && static_cast<std::size_t>(node) < item->restWorld.size())
            ? item->restWorld[static_cast<std::size_t>(node)] : glm::mat4{1.0F};
        const glm::mat4 partModel = model * local;
        m_shader.SetMat4("uModel", partModel);
        m_shader.SetMat4("uPrevModel", partModel);
        m_shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(partModel)));
        item->mesh->DrawSubPart(part, m_shader, m_pbr.Materials(), false);
    }

    m_shader.SetVec3("uCombatEmission", glm::vec3{0.0F});
    m_shader.SetVec4("uTint", glm::vec4{1.0F});
    m_shader.SetInt("uLit", 0);
    glDepthMask(prevDepthMask);
    if (prevCull) glEnable(GL_CULL_FACE);
    else glDisable(GL_CULL_FACE);
    if (prevBlend) glEnable(GL_BLEND);
    else glDisable(GL_BLEND);
    if (prevDepthTest) glEnable(GL_DEPTH_TEST);
    else glDisable(GL_DEPTH_TEST);
}

void SceneRenderer::DrawDeployment(const Game& game, const Deployment& deployment,
                                    std::optional<TileCoord> hoveredCell) const {
    const auto preset = deployment.Preset();
    const auto cls = deployment.Class();
    const auto locked = deployment.Locked();
    if ((!preset && !cls) || (!hoveredCell && !locked)) {
        return;
    }

    const MapGrid& grid = game.Grid();
    const TowerPlacement preview = locked ? *locked
        : TowerPlacement{*hoveredCell, preset.value_or(TowerPreset::Line), Facing::North};
    const auto check = cls ? game.CheckPlacementM1(preview.cell, *cls)
                           : game.CheckPlacement(preview.cell, preview.preset);
    const bool legal = check == Game::Placement::Allowed;
    const glm::vec3 tileTop = game.TowerBase(preview.cell);
    const float width = 2.0F * grid.TileHalfWidth();

    if (cls) {
        DrawClassGhost(ClassTowerTransform(tileTop, *cls, preview.facing), *cls, legal);
        return;
    }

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
        m_shader.SetInt("uLit", 1);
        glEnable(GL_CULL_FACE);
        DrawTower(TowerTransform(tileTop, preview.facing), preview.preset, 0.50F);
        glDisable(GL_CULL_FACE);
        m_shader.SetInt("uLit", 0);
    }
    if (legal && locked) {
        const TileCoord step = ForwardStep(preview.facing);
        const TileCoord next{preview.cell.x + step.x, preview.cell.z + step.z};
        const glm::vec3 offset{static_cast<float>(step.x), 0.0F, static_cast<float>(step.z)};
        const glm::vec3 top = grid.Contains(next) ? grid.CellCenter(next)
                                                 : tileTop + offset * grid.TileSize();
        DrawTileOverlay(top + glm::vec3{0.0F, 0.032F, 0.0F}, width * 0.73F,
                        {0.87F, 1.0F, 0.95F, 0.82F});
    }
}

void SceneRenderer::DrawClassRange(const Game& game, const TowerPlacement& placement,
                                   td::TowerClass cls, td::TowerMode mode, bool skillActive,
                                   bool dormantPreview, bool locked) const {
    const auto& grid = game.Grid();
    const float originHeight = game.TowerBase(placement.cell).y;
    const float width = 2.0F * grid.TileHalfWidth();
    const td::TowerMode effective = td::EffectiveTowerMode(cls, mode);
    const td::TowerRangeSpec spec = td::GetTowerRangeSpec(cls, effective, skillActive);

    std::array<TileCoord, td::kMaxTowerRangeCells> primary{};
    const std::size_t primaryCount = td::FillTowerRangeCells(
        cls, effective, placement.cell, placement.facing, skillActive,
        &grid, primary.data(), primary.size(), /*clipVoid=*/true);

    if (cls == td::TowerClass::Defender && !skillActive) {
        std::array<TileCoord, td::kMaxTowerRangeCells> field{};
        const std::size_t fieldCount = td::FillTowerRangeCells(
            cls, effective, placement.cell, placement.facing, /*skillActive=*/true,
            &grid, field.data(), field.size(), /*clipVoid=*/true);
        for (std::size_t i = 0; i < fieldCount; ++i) {
            const TileCoord cell = field[i];
            const glm::vec3 top = grid.CellCenter(cell);
            if (std::abs(top.y - originHeight) > 1.0F) continue;
            DrawTileFrame(top + glm::vec3{0.0F, 0.019F, 0.0F}, width,
                          {0.96F, 0.70F, 0.22F, 0.12F}, {0.98F, 0.74F, 0.26F, 0.56F}, 0.06F);
        }
    } else if (cls == td::TowerClass::Vanguard) {
        std::array<TileCoord, td::kMaxVanguardStampedeCells> road{};
        const std::size_t roadCount = td::FillVanguardStampedeCells(
            placement.cell, placement.facing, grid, road.data(), road.size());
        for (std::size_t i = 0; i < roadCount; ++i) {
            const glm::vec3 top = grid.CellCenter(road[i]);
            DrawTileFrame(top + glm::vec3{0.0F, 0.020F, 0.0F}, width * 0.92F,
                          {0.96F, 0.64F, 0.20F, 0.18F}, {1.00F, 0.76F, 0.30F, 0.78F}, 0.07F);
        }
    }

    glm::vec4 fill{0.17F, 0.74F, 0.91F, 0.26F};
    glm::vec4 border{0.34F, 0.92F, 1.00F, 0.88F};
    if (cls == td::TowerClass::Medic) {
        fill = {0.20F, 0.84F, 0.64F, 0.25F};
        border = {0.42F, 1.00F, 0.80F, 0.88F};
    } else if (dormantPreview) {
        fill = {0.42F, 0.56F, 0.86F, 0.16F};
        border = {0.58F, 0.74F, 0.98F, 0.72F};
    } else if (cls == td::TowerClass::Supporter && spec.isGlobal) {
        fill = {0.36F, 0.86F, 1.00F, 0.30F};
        border = {0.74F, 0.96F, 1.00F, 0.96F};
    } else if (cls == td::TowerClass::Specialist) {
        if (skillActive) {
            fill = {0.96F, 0.60F, 0.22F, 0.30F};
            border = {1.00F, 0.82F, 0.40F, 0.94F};
        } else if (effective == td::TowerMode::Specialist_Pull) {
            fill = {0.58F, 0.44F, 0.96F, 0.26F};
            border = {0.78F, 0.66F, 1.00F, 0.90F};
        }
    }

    for (std::size_t i = 0; i < primaryCount; ++i) {
        const TileCoord cell = primary[i];
        const glm::vec3 top = cls == td::TowerClass::Medic ? game.TowerBase(cell) : grid.CellCenter(cell);
        if (cls == td::TowerClass::Medic && std::abs(top.y - originHeight) > spec.maxDeltaY) continue;
        const bool isOrigin = cell == placement.cell;
        const glm::vec4 cellFill = isOrigin ? glm::vec4{fill.r, fill.g, fill.b, fill.a + 0.10F} : fill;
        DrawTileFrame(top + glm::vec3{0.0F, 0.025F, 0.0F}, width, cellFill, border, isOrigin ? 0.095F : 0.075F);
    }

    if (cls == td::TowerClass::Specialist && effective == td::TowerMode::Specialist_Pull) {
        const TileCoord step = ForwardStep(placement.facing);
        const TileCoord anchor{placement.cell.x + step.x, placement.cell.z + step.z};
        if (grid.Contains(anchor) && grid.At(anchor).kind != TileKind::Void) {
            DrawTileFrame(grid.CellCenter(anchor) + glm::vec3{0.0F, 0.029F, 0.0F}, width * 0.72F,
                          {0.86F, 0.74F, 1.00F, 0.22F}, {0.95F, 0.86F, 1.00F, 0.95F}, 0.11F);
        }
    }

    const glm::vec4 arrowColor = locked
        ? glm::vec4{0.92F, 1.00F, 0.96F, 0.96F}
        : glm::vec4{border.r, border.g, border.b, 0.92F};
    DrawFacingIndicator(game.TowerBase(placement.cell) + glm::vec3{0.0F, 0.028F, 0.0F},
                        placement.facing, width, arrowColor, locked);
}

void SceneRenderer::DrawInspection(const Game& game, TileCoord selected) const {
    const auto* tower = game.FindTower(selected);
    if (!tower) {
        return;
    }
    if (tower->m1Combat) {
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
            const bool pinkSheep = UsesPinkSheepModel(*enemy);
            const bool lamb = UsesLambModel(*enemy);
            const bool fur = !pinkSheep && !lamb && UsesFurModel(*enemy);
            auto frame = EnemyFrame(game, *enemy, beat, HasSkinnedEnemy());
            frame[3].y += LightenLift(game, *enemy);
            draw(frame, {0.0F,
                         pinkSheep ? 0.36F : lamb ? 0.28F : fur ? 0.36F : Game::kEnemyCenterHeight,
                         0.0F},
                 pinkSheep ? glm::vec3{0.92F} : lamb ? glm::vec3{0.62F} :
                 fur ? glm::vec3{0.95F} : kEnemySize);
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
                draw(PlacedTowerFrame(game, *tower, beat),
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
    for (const auto& rock : game.BreachableRocks()) {
        if (rock.health > 0 && rock.maxHealth > 0 && rock.health < rock.maxHealth) {
            const auto anchor = game.Grid().CellCenter(rock.cell) + glm::vec3{0.0F, 0.96F, 0.0F};
            const float fraction = static_cast<float>(rock.health) / static_cast<float>(rock.maxHealth);
            DrawStatusBar(cameraAxes, anchor, fraction,
                          fraction <= 0.34F ? glm::vec4{1.00F, 0.52F, 0.18F, 1.0F}
                                            : glm::vec4{0.92F, 0.76F, 0.46F, 1.0F});
        }
    }
    for (const Game::Enemy& enemy : game.Enemies()) {
        if (enemy.inStasis) continue;
        const bool pinkSheep = UsesPinkSheepModel(enemy);
        const bool lamb = UsesLambModel(enemy);
        const bool fur = !pinkSheep && !lamb && UsesFurModel(enemy);
        const auto model = EnemyFrame(game, enemy, beat, HasSkinnedEnemy());
        const float barHeight = (pinkSheep ? 0.95F : lamb ? 0.82F : fur ? 0.84F : 0.83F) * enemy.visualScale;
        auto anchor = glm::vec3(model * glm::vec4{0.0F, barHeight, 0.0F, 1.0F});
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
        if (storm || tower.health < tower.maxHealth) {
            DrawStatusBar(cameraAxes, anchor, static_cast<float>(tower.health) / tower.maxHealth,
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
