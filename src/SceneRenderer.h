#pragma once

#include "BeatAnimation.h"
#include "Camera.h"
#include "Deployment.h"
#include "GpuTimer.h"
#include "HudRenderer.h"
#include "Mesh.h"
#include "PbrRenderer.h"
#include "RenderPipeline.h"
#include "SelectionCorners.h"
#include "Shader.h"
#include "SkinnedMesh.h"
#include "SkinnedModel.h"
#include "SpotShadowAtlas.h"
#include "StaticMesh.h"
#include "WaterFluidSim.h"
#include "WeatherParticles.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

// Draws a read-only snapshot of the simulation with an active GL context.
class SceneRenderer {
public:
    SceneRenderer(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath, const MapGrid& grid);
    ~SceneRenderer();
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;
    void Draw(const Game& game, const Camera& camera, const Deployment& deployment,
              std::optional<TileCoord> hoveredCell, const HudLayout& hud, glm::vec2 cursor,
              int windowWidth, int windowHeight, glm::ivec2 framebufferSize, bool showFields,
              const BeatFrame& beat, const RenderSettings& settings, bool previewDepth, float deltaSeconds,
              GpuTimer& timer);
    const RenderPipeline& Pipeline() const { return m_pipeline; }
    const ShadowMap& Shadows() const { return m_shadowMap; }
    const SpotShadowAtlas& SpotShadows() const { return m_spotShadows; }
    const PbrRenderer& Pbr() const { return m_pbr; }
    int ActiveLightCount() const { return m_lights.Count(); }
    int ActiveParticleCount() const { return m_particles.ActiveCount(); }

private:
    struct EnemyPose {
        const SkinnedMesh* mesh = nullptr;
        glm::mat4 model{1.0F};
        std::vector<glm::mat4> joints;
        float lift = 0.0F;
    };
    void PrepareEnemyPose(EnemyPose& pose, const Game& game, const Game::Enemy& enemy, const BeatFrame& beat) const;
    void DrawShadow(const Game& game, const BeatFrame& beat);
    void DrawSpotShadow(const Game& game, const BeatFrame& beat);
    void DrawShadowCasters(const Game& game, const BeatFrame& beat);
    void UpdateGroundEffects(const Game& game);
    void DrawOpaque(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                    const BeatFrame& beat, const RenderSettings& settings);
    void DrawTransparent(const Game& game, const Camera& camera, const glm::mat4& view,
                         const glm::mat4& projection, const glm::mat4& viewProjection,
                         const BeatFrame& beat, int framebufferHeight, const RenderSettings& settings,
                         GLuint sceneColorCopy, GLuint sceneDepthCopy, GpuTimer& timer);
    void DrawWorldOverlay(const Game& game, const Deployment& deployment,
                          std::optional<TileCoord> hoveredCell, const glm::mat4& view,
                          const glm::mat4& viewProjection, bool showFields, const BeatFrame& beat);
    void DrawMesh(const Mesh& mesh, const glm::mat4& model, const glm::vec4& tint,
                  const Shader* depth = nullptr) const;
    void DrawStaticMesh(const StaticMesh& mesh, const glm::mat4& model, const glm::vec4& tint,
                        const Shader* depth = nullptr, bool pbr = false) const;
    const StaticMesh* TowerAsset(TowerPreset preset) const;
    void DrawBox(const glm::vec3& center, const glm::vec3& size, const glm::vec4& color,
                 const Shader* depth = nullptr) const;
    void DrawCrate(glm::vec3 base, float alpha, const Shader* depth = nullptr) const;
    void DrawTower(const glm::mat4& model, TowerPreset preset, float alpha,
                   float brightness = 1.0F, const Shader* depth = nullptr) const;
    void DrawStructures(const Game& game, const BeatFrame& beat, const Shader* depth = nullptr, bool pbr = false) const;
    void DrawFallingEnemies(const Game& game, const Shader* depth = nullptr) const;
    void DrawBeacon(const Game& game, const Shader* depth = nullptr) const;
    void DrawResonance(const Game& game) const;
    void DrawPad(glm::vec3 top, float alpha, const Shader* depth = nullptr) const;
    void DrawWater(const Environment& environment, const Camera& camera, const glm::mat4& view,
                   const glm::mat4& projection, const glm::mat4& viewProjection,
                   const RenderSettings& settings, GLuint sceneColorTexture,
                   GLuint sceneDepthTexture) const;
    void DrawIceShells(const Game& game, const BeatFrame& beat) const;
    void DrawWindField(const Environment& environment, const MapGrid& grid) const;
    void DrawRoutes(const Game& game) const;
    void DrawObjectPreview(const Game& game, const Deployment& deployment,
                           std::optional<TileCoord> hovered) const;
    void DrawTileOverlay(const glm::vec3& top, float width, const glm::vec4& color) const;
    void DrawDeployment(const Game& game, const Deployment& deployment,
                        std::optional<TileCoord> hoveredCell) const;
    void DrawInspection(const Game& game, TileCoord cell) const;
    void DrawSelection(const Game& game, const Deployment& deployment,
                       const glm::mat4& viewProjection, const BeatFrame& beat) const;
    void DrawHealthBars(const Game& game, const glm::mat4& view, const BeatFrame& beat) const;
    void DrawStatusBar(const glm::mat3& cameraAxes, glm::vec3 anchor, float fraction,
                       const glm::vec4& color) const;
    void SetEnemyPose(const EnemyPose& pose, const Shader& shader) const;
    bool HasSkinnedEnemy() const {
        return m_monsterMesh != nullptr || m_furMesh != nullptr;
    }
    bool UsesFurModel(const Game::Enemy& enemy) const;

    RenderPipeline m_pipeline;
    DynamicLights m_lights;
    PbrRenderer m_pbr;
    ShadowMap m_shadowMap;
    SpotShadowAtlas m_spotShadows;
    Shader m_shader;
    Shader m_skinnedShader;
    Shader m_waterShader;
    Shader m_waterTessShader;
    WaterFluidSim m_fluidSim;
    int m_lastFluidResetEpoch = 0;
    std::unique_ptr<SkinnedModel> m_monsterModel;
    std::unique_ptr<SkinnedMesh> m_monsterMesh;
    int m_idleClip = -1;
    int m_walkClip = -1;
    int m_attackClip = -1;
    std::unique_ptr<SkinnedModel> m_furModel;
    std::unique_ptr<SkinnedMesh> m_furMesh;
    std::vector<EnemyPose> m_enemyPoses;
    int m_furIdleClip = -1;
    int m_furWalkClip = -1;
    int m_furAttackClip = -1;
    struct StaticAssets {
        std::unique_ptr<StaticMesh> towerLinear;
        std::unique_ptr<StaticMesh> towerFan;
        std::unique_ptr<StaticMesh> towerPusher;
        std::unique_ptr<StaticMesh> towerPuller;
        std::unique_ptr<StaticMesh> routeBox;
        std::unique_ptr<StaticMesh> pillar;
        std::unique_ptr<StaticMesh> rubble;
        std::unique_ptr<StaticMesh> floatPad;
    };
    StaticAssets m_staticAssets;
    bool m_useStaticModels = true;
    bool m_pbrActive = false;
    Mesh m_map;
    Mesh m_boxMarkers;
    Mesh m_floorMarkers;
    Mesh m_cube;
    Mesh m_quad;
    Mesh m_water;
    Mesh m_iceShell;
    Mesh m_windArrow;
    WeatherParticles m_particles;
    SelectionCorners m_selection;
    HudRenderer m_hud;
    GLuint m_terrainTexture = 0;
    Texture2D m_groundEffects;
    glm::vec3 m_gridTransform{};
    std::vector<glm::vec2> m_terrainData;
    std::vector<glm::vec4> m_groundData;
};
