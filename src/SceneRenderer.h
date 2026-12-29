#pragma once

#include "BeatAnimation.h"
#include "Camera.h"
#include "DeathGhost.h"
#include "Deployment.h"
#include "GpuTimer.h"
#include "HiZPyramid.h"
#include "HudRenderer.h"
#include "Mesh.h"
#include "PbrRenderer.h"
#include "PortalRenderer.h"
#include "RenderPipeline.h"
#include "SceneBackdrop.h"
#include "SelectionCorners.h"
#include "Shader.h"
#include "SkinnedMesh.h"
#include "SkinnedModel.h"
#include "SpotShadowAtlas.h"
#include "StaticMesh.h"
#include "TerrainMaterials.h"
#include "TowerGallery.h"
#include "WaterFluidSim.h"
#include "WeatherParticles.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

// Draws a read-only snapshot of the simulation with an active GL context.
struct LevelEditorView;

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
              GpuTimer& timer, bool photoMode = false, const LevelEditorView* editor = nullptr);
    const RenderPipeline& Pipeline() const { return m_pipeline; }
    const ShadowMap& Shadows() const { return m_shadowMap; }
    const SpotShadowAtlas& SpotShadows() const { return m_spotShadows; }
    const PbrRenderer& Pbr() const { return m_pbr; }
    const HiZPyramid& HiZ() const { return m_hizPyramid; }
    bool HasShallowWater() const { return m_fluidSim.ShouldRender(); }
    const Vxgi& Voxels() const { return m_vxgi; }
    PortalRenderer& Portals() { return m_portals; }
    GLuint CloudShadowPreview() const { return m_clouds.ShadowPreview(); }
    int ActiveLtcLights() const { return m_ltc.Count(); }
    int ActiveVfxParticles() const { return m_vfx.ParticleCount(); }
    int ActiveVfxEffects() const { return m_vfx.EffectCount(); }
    std::size_t ActiveDeathGhostCount() const;
    std::size_t ActiveRibbonCount() const { return m_vfx.RibbonCount(); }
    void ResetHistory();
    void RebuildShaderAssets();
    void RebuildForLevel(const Game& game);
    void RefreshLevelGeometry(const MapGrid& grid);
    int ActiveLightCount() const { return m_lights.Count(); }
    int ActiveParticleCount() const { return m_particles.ActiveCount() + m_prayerSnow.ActiveCount(); }
    int ActiveDecalCount() const { return static_cast<int>(m_frameDecals.size()); }
    GpuDrivenStats GpuDrivenStatsNow(const RenderSettings& settings) const;
    TowerGallery& Gallery() { return m_gallery; }
    const TowerGallery& Gallery() const { return m_gallery; }
    struct GuideEnemy {
        const SkinnedModel* model = nullptr;
        const SkinnedMesh* mesh = nullptr;
        int idle = -1;
    };
    GuideEnemy GuideModel(int selection) const;
    const SceneBackdrop& Backdrop() const { return m_backdrop; }

private:
    struct EnemyPose {
        const SkinnedMesh* mesh = nullptr;
        glm::mat4 model{1.0F};
        std::vector<glm::mat4> joints;
        float lift = 0.0F;
    };
    struct EnemyHistory {
        glm::mat4 model{1.0F};
        std::vector<glm::mat4> joints;
        float lift = 0.0F;
        std::uint32_t teleportGeneration = 0;
        const SkinnedMesh* mesh = nullptr;
        glm::vec4 tint{1.0F};
        EnemyTier tier = EnemyTier::Normal;
    };
    struct DeathGhost {
        bool active = false;
        td::EntityId enemyId = td::kInvalidEntity;
        const SkinnedMesh* mesh = nullptr;
        glm::mat4 baseModel{1.0F};
        glm::mat4 model{1.0F};
        glm::mat4 previousModel{1.0F};
        std::array<glm::mat4, SkinnedModel::kMaxBones> joints{};
        int jointCount = 0;
        float lift = 0.0F;
        glm::vec4 tint{1.0F};
        glm::vec3 hitDirection{0.0F, 0.0F, 1.0F};
        float spawnTime = 0.0F;
        float duration = 0.0F;
        std::uint32_t seed = 0;
        std::uint8_t style = 0;
    };
    static constexpr std::size_t kDeathGhostCapacity = 64;
    struct EnemyFeedbackEntry {
        std::uint32_t enemyId = 0;
        int lastHealth = 0;
        int lastRemainingHits = 0;
        float lastHitFlash = 0.0F;
        float shakeStartTime = -10.0F;
        float shakeStrength = 0.0F;
        glm::vec2 shakeAxis{1.0F, 0.0F};
        std::uint64_t seenFrame = 0;
    };
    struct ObstacleFeedbackEntry {
        std::uint64_t cellKey = 0;
        int lastHealth = 0;
        float hitStartTime = -10.0F;
        std::uint64_t seenFrame = 0;
    };
    void UpdateCombatFeedback(const Game& game, float simDt);
    const EnemyFeedbackEntry* FindEnemyFeedback(std::uint32_t enemyId) const;
    const ObstacleFeedbackEntry* FindObstacleFeedback(TileCoord cell) const;
    glm::vec3 EnemyHitShakeOffset(std::uint32_t enemyId, float simNow, float& recoilScaleY) const;
    float ObstacleHitFlash(TileCoord cell, float simNow) const;
    glm::vec3 ObstacleMicroShake(TileCoord cell, float simNow) const;
    glm::mat4 BreachableRockTransform(const Game& game, const Game::BreachableRock& rock) const;
    void PrepareEnemyPose(EnemyPose& pose, const Game& game, const Game::Enemy& enemy, const BeatFrame& beat) const;
    struct DecalBox {
        glm::mat4 model{1.0F};
        int type = 0; // 0 = Resonance, 1 = Frost, 2 = Scorch
        float intensity = 1.0F;
        float seed = 0.0F;
        bool mirrored = false;
    };
    struct ScorchMark {
        glm::vec3 position{0.0F};
        float radius = 0.9F;
        float seed = 0.0F;
        float createdTime = 0.0F;
    };
    void UpdateDecalList(const Game& game, const DecalSettings& settings, bool resetHistory);
    void DrawDecals(const glm::mat4& viewProjection, GLuint depthCopy, float animTime) const;
    void DrawDecalBounds() const;
    void DrawSceneProps(const Game& game, bool pbr, const Shader* depth = nullptr) const;
    void DrawIceProps(const Game& game, const Shader& shader) const;
    void DrawPortalDecorations(const Game& game, const glm::mat4& viewProjection,
                               glm::vec3 eye, const RenderSettings& settings) const;
    void BuildStaticInstances(const Game& game, const BeatFrame& beat, const RenderSettings& settings);
    void DrawPeripheralStressCpu(const Game& game, int count, const Shader* depth, bool pbr) const;
    void DrawShadow(const Game& game, const BeatFrame& beat, const RenderSettings& settings, bool useMdi);
    void DrawSpotShadow(const Game& game, const BeatFrame& beat, const RenderSettings& settings, bool useMdi);
    void DrawShadowCasters(const Game& game, const BeatFrame& beat, const RenderSettings& settings,
                           bool useMdi, const glm::mat4& lightSpace);
    void UpdateGroundEffects(const Game& game);
    void InjectVoxels(const Game& game, const BeatFrame& beat, const RenderSettings& settings, bool preview);
    void UpdateLtcLights(const Game& game, const BeatFrame& beat, const LtcSettings& settings);
    void DrawOpaque(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                    const glm::mat4& unjitteredViewProj, const glm::mat4& prevViewProj,
                    const BeatFrame& beat, const RenderSettings& settings, bool useMdi);
    void DrawTransparent(const Game& game, const Camera& camera, const Deployment& deployment,
                         std::optional<TileCoord> hoveredCell, bool showDeploymentHints,
                         const glm::mat4& view, const glm::mat4& projection,
                         const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                         const BeatFrame& beat, int framebufferHeight, const RenderSettings& settings,
                         GLuint& sceneDepthCopy, GpuTimer& timer);
    void DrawEditorOverlay(const Game& game, const glm::mat4& viewProjection, const LevelEditorView& editor) const;
    void DrawWorldOverlay(const Game& game, const Deployment& deployment,
                          std::optional<TileCoord> hoveredCell, const glm::mat4& view,
                          const glm::mat4& viewProjection, bool showFields, const BeatFrame& beat);
    void DrawMesh(const Mesh& mesh, const glm::mat4& model, const glm::vec4& tint,
                  const Shader* depth = nullptr, const glm::mat4* prevModel = nullptr) const;
    void DrawStaticMesh(const StaticMesh& mesh, const glm::mat4& model, const glm::vec4& tint,
                        const Shader* depth = nullptr, bool pbr = false,
                        const glm::mat4* prevModel = nullptr) const;
    const StaticMesh* TowerAsset(TowerPreset preset) const;
    void DrawBox(const glm::vec3& center, const glm::vec3& size, const glm::vec4& color,
                 const Shader* depth = nullptr) const;
    void DrawCrate(glm::vec3 base, float alpha, const Shader* depth = nullptr) const;
    void DrawTower(const glm::mat4& model, TowerPreset preset, float alpha,
                   float brightness = 1.0F, const Shader* depth = nullptr,
                   const glm::mat4* prevModel = nullptr) const;
    void DrawStructures(const Game& game, const BeatFrame& beat, const Shader* depth = nullptr,
                        bool pbr = false, bool classesOnly = false) const;
    void DrawFungiOpaque(const Game& game, const BeatFrame& beat, const RenderSettings& settings,
                         const Shader* depth = nullptr) const;
    void DrawFungiTranslucent(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                              const BeatFrame& beat, const RenderSettings& settings,
                              GLuint colorCopy, GLuint depthCopy, bool oit) const;
    void DrawPortalFrames(const Game& game, const RenderSettings& settings, const Shader* depth = nullptr,
                          std::optional<TileCoord> skipCell = std::nullopt) const;
    void RenderPortals(const Game& game, const glm::mat4& mainView, const glm::mat4& mainUnjitteredProj,
                       const glm::vec3& mainEye, const BeatFrame& beat, const RenderSettings& settings);
    void DrawPortalSurfaces(const Game& game, const glm::mat4& viewProjection,
                            const glm::mat4& unjitteredViewProj, const RenderSettings& settings) const;
    void ResizeModules(glm::ivec2 renderSize);
    void RebuildMapTextures(const MapGrid& grid);
    void DrawFallingEnemies(const Game& game, const Shader* depth = nullptr) const;
    void DrawBeacon(const Game& game, const Shader* depth = nullptr) const;
    void DrawGateMarkers(const Game& game, const Shader* depth = nullptr, float alpha = 1.0F) const;
    void DrawGateHoverPreview(const MapGrid& grid, TileCoord cell, int markerKind) const;
    void DrawGalleryModels(const Shader* depth, bool pbr) const;
    void DrawGroundHints(const Game& game, const Deployment& deployment,
                         std::optional<TileCoord> hoveredCell, bool showDeploymentHints) const;
    void DrawResonance(const Game& game) const;
    void DrawPad(glm::vec3 top, float alpha, const Shader* depth = nullptr) const;
    void DrawWater(const Environment& environment, const Camera& camera, const glm::mat4& view,
                   const glm::mat4& projection, const glm::mat4& viewProjection,
                   const RenderSettings& settings, GLuint sceneColorTexture,
                   GLuint sceneDepthTexture) const;
    void DrawIceShells(const Game& game, const BeatFrame& beat) const;
    void DrawWindField(const Environment& environment, const MapGrid& grid) const;
    void DrawRoutes(const Game& game, float alpha = 1.0F) const;
    void DrawObjectPreview(const Game& game, const Deployment& deployment,
                           std::optional<TileCoord> hovered) const;
    void DrawTileOverlay(const glm::vec3& top, float width, const glm::vec4& color) const;
    void DrawTileFrame(const glm::vec3& top, float width, const glm::vec4& fill,
                       const glm::vec4& border, float borderRatio = 0.08F) const;
    void DrawFacingIndicator(const glm::vec3& top, Facing facing, float width,
                             const glm::vec4& color, bool emphasized = false) const;
    void DrawClassGhost(const glm::mat4& model, td::TowerClass cls, bool legal) const;
    void DrawDeployment(const Game& game, const Deployment& deployment,
                        std::optional<TileCoord> hoveredCell) const;
    void DrawInspection(const Game& game, TileCoord cell) const;
    void DrawClassRange(const Game& game, const TowerPlacement& placement, td::TowerClass cls,
                        td::TowerMode mode, bool skillActive, bool dormantPreview = false,
                        bool locked = false) const;
    void DrawSelection(const Game& game, const Deployment& deployment,
                       const glm::mat4& viewProjection, const BeatFrame& beat) const;
    void DrawHealthBars(const Game& game, const glm::mat4& view, const BeatFrame& beat) const;
    void DrawStatusBar(const glm::mat3& cameraAxes, glm::vec3 anchor, float fraction,
                       const glm::vec4& color) const;
    void SetEnemyPose(const EnemyPose& pose, const Shader& shader, const EnemyHistory* prev = nullptr) const;
    void UpdateMotionHistory(const Game& game, const BeatFrame& beat);
    void UpdateDeathGhosts(const Game& game, float simDt);
    void DrawDeathGhosts(const Game& game, const Camera& camera, const glm::mat4& viewProjection,
                         const glm::mat4& unjitteredViewProj, const glm::mat4& prevViewProj,
                         const RenderSettings& settings) const;
    void PrepareTowerPoses(const Game& game, float deltaSeconds);
    void PrepareSocketEffects(const Game& game, const Camera& camera, const BeatFrame& beat, float simDt);
    void DrawSocketRings(const Game& game, const BeatFrame& beat) const;
    void PrepareSnapshotVisuals(const Game& game, const BeatFrame& beat);
    void DrawDrones(const Shader* depth, bool pbr, bool glass) const;
    void DrawArrows(bool pbr) const;
    void DrawSnapshotTransparency(const Game& game, const BeatFrame& beat,
                                  const glm::mat4& view) const;
    void DrawTranslucentTowers(const Game& game, const BeatFrame& beat,
                              const RenderSettings& settings, const glm::mat4& view, bool oit) const;
    bool HasSkinnedEnemy() const {
        return m_monsterMesh != nullptr || m_furMesh != nullptr ||
               m_pinkSheepMesh != nullptr || m_sheepMesh != nullptr || m_bossMesh != nullptr;
    }
    bool UsesFurModel(const Game::Enemy& enemy) const;
    bool UsesPinkSheepModel(const Game::Enemy& enemy) const;
    bool UsesLambModel(const Game::Enemy& enemy) const;

    RenderPipeline m_pipeline;
    DynamicLights m_lights;
    PbrRenderer m_pbr;
    ShadowMap m_shadowMap;
    SpotShadowAtlas m_spotShadows;
    Shader m_shader;
    Shader m_terrainShader;
    Shader m_skinnedShader;
    Shader m_deathGhostShader;
    Shader m_deathGhostSkinnedShader;
    Shader m_waterShader;
    Shader m_waterTessShader;
    Shader m_decalShader;
    Shader m_jellyShader;
    Shader m_glassShader;
    std::vector<DecalBox> m_frameDecals;
    std::vector<Mesh> m_scenePropMeshes;
    std::vector<ScorchMark> m_scorchMarks;
    std::unordered_map<std::uint32_t, glm::vec3> m_prevEnemyPositions;
    int m_prevKills = 0;
    GpuDrivenRenderer m_gpuDriven;
    SceneBackdrop m_backdrop;
    HiZPyramid m_hizPyramid;
    Vxgi m_vxgi;
    VolumetricClouds m_clouds;
    LtcAreaLights m_ltc;
    CombatVfxSystem m_vfx;
    PortalRenderer m_portals;
    RenderPath m_cloudPath = RenderPath::Legacy;
    mutable int m_lastCpuStaticDrawCalls = 0;
    mutable int m_lastCpuStaticObjects = 0;
    mutable int m_lastCpuStaticSubmeshes = 0;
    // Alternating-frame scheduler for the offscreen portal budget (16-door worst case).
    std::uint32_t m_portalFrameIndex = 0;
    WaterFluidSim m_fluidSim;
    int m_lastFluidResetEpoch = 0;
    std::unique_ptr<SkinnedModel> m_monsterModel;
    std::unique_ptr<SkinnedMesh> m_monsterMesh;
    int m_idleClip = -1;
    int m_walkClip = -1;
    int m_attackClip = -1;
    std::unique_ptr<SkinnedModel> m_furModel;
    std::unique_ptr<SkinnedMesh> m_furMesh;
    std::unique_ptr<SkinnedModel> m_pinkSheepModel;
    std::unique_ptr<SkinnedMesh> m_pinkSheepMesh;
    std::unique_ptr<SkinnedModel> m_sheepModel;
    std::unique_ptr<SkinnedMesh> m_sheepMesh;
    std::unique_ptr<SkinnedModel> m_bossModel;
    std::unique_ptr<SkinnedMesh> m_bossMesh;
    int m_bossIdle = -1, m_bossWalk = -1, m_bossAttack = -1;
    std::vector<EnemyPose> m_enemyPoses;
    std::unordered_map<int, EnemyHistory> m_enemyHistory;
    std::array<DeathGhost, kDeathGhostCapacity> m_deathGhosts{};
    std::vector<EnemyFeedbackEntry> m_enemyFeedback;
    std::vector<ObstacleFeedbackEntry> m_obstacleFeedback;
    std::uint64_t m_feedbackFrame = 0;
    std::unordered_map<std::uint64_t, glm::mat4> m_towerPrevModels;
    std::unordered_map<std::uint64_t, glm::mat4> m_pillarPrevModels;
    // 阶段 2A：M1 8 职业塔的逐节点姿态缓存（按 combat.id 索引，只读求值）
    struct M1TowerVisual {
        TowerRigRuntime runtime{};
        std::vector<glm::mat4> world;
        std::vector<glm::mat4> prevWorld;
        bool translucent = false;
        bool seen = false;
        std::uint8_t deployedDocks = 0;
        std::uint8_t physicalRibbons = 0;
        float modeBlend = 0.0F;
        struct BladeSample { glm::vec3 base, tip; float time; };
        std::array<BladeSample, 16> bladeTrail{};
        std::size_t nextBlade = 0;
        std::size_t bladeCount = 0;
        bool swinging = false;
        float lastGuardAnimTime = 0.0F;
    };
    std::unordered_map<td::TowerInstanceId, M1TowerVisual> m_m1TowerVisuals;
    // Reusable per-slot TAA/MotionBlur prevModel cache (shared by Caster drones in 2D-1a
    // and Vanguard phantom steeds in 2D-1b). Continuous flight preserves prevModel;
    // first-seen / undock / teleport frames snap prevModel = currModel to kill smears.
    struct MotionSlotCache {
        struct Entry {
            std::uint64_t key = 0;
            glm::mat4 prevModel{1.0F};
            std::uint64_t frame = 0;
        };
        std::vector<Entry> entries;
        std::uint64_t frame = 0;

        void Reserve(std::size_t count) { entries.reserve(count); }
        void Reset() {
            entries.clear();
            frame = 0;
        }
        void BeginFrame() { ++frame; }
        glm::mat4 Step(std::uint64_t key, const glm::mat4& currModel, bool continuous) {
            for (auto& entry : entries) {
                if (entry.key == key) {
                    const bool validPrev = continuous && entry.frame + 1 == frame;
                    const glm::mat4 prev = validPrev ? entry.prevModel : currModel;
                    entry.prevModel = currModel;
                    entry.frame = frame;
                    return prev;
                }
            }
            entries.push_back({key, currModel, frame});
            return currModel;
        }
        void Prune() {
            entries.erase(std::remove_if(entries.begin(), entries.end(),
                [this](const Entry& e) { return e.frame != frame; }), entries.end());
        }
    };
    struct SnapshotVisuals : IRenderModule {
        struct Arrow {
            std::uint64_t id;
            td::SniperArrowKind kind;
            glm::mat4 model;
            glm::mat4 previous;
        };
        const char* Name() const override { return "SnapshotVisuals"; }
        void OnResize(glm::ivec2) override { OnResetHistory(); }
        void OnResetHistory() override;
        void OnLevelRebuilt(const Game& game) override;
        void Reserve(const MapGrid& grid);

        std::vector<td::GoldenTileSnapshot> m_goldenTileSnaps;
        std::vector<td::PhantomSteedSnapshot> m_steedSnaps;
        std::vector<td::CasterDroneSnapshot> m_droneSnaps;
        std::vector<glm::mat4> droneWorld;
        std::vector<glm::mat4> droneRoots;
        std::vector<glm::mat4> dronePrevRoots;
        std::vector<StaticRig::NodePose> droneScratch;
        std::vector<glm::mat4> steedWorld;
        std::vector<glm::mat4> steedRoots;
        std::vector<glm::mat4> steedPrevRoots;
        std::vector<StaticRig::NodePose> steedScratch;
        MotionSlotCache motionCache;
        std::vector<Arrow> arrows;
        std::vector<Arrow> previousArrows;
        bool dronesDeployed = false;
    } m_snapshotVisuals;
    std::vector<glm::mat4> m_fungiPrevModels;
    glm::mat4 m_prevUnjitteredViewProj{1.0F};
    glm::mat4 m_prevHiZViewProj{1.0F};
    glm::mat4 m_prevView{1.0F};
    glm::mat4 m_prevUnjitteredProj{1.0F};
    glm::vec3 m_prevCameraPos{0.0F};
    glm::vec3 m_prevCameraTarget{0.0F};
    float m_prevAnimTime = 0.0F;
    bool m_hasPrevFrame = false;
    std::uint32_t m_haltonIndex = 0;
    int m_vxgiSamplePhase = 0;
    glm::vec2 m_prevTaaJitter{0.0F};
    bool m_lastSsrConfidence = false;
    AaMode m_lastAaMode = AaMode::Off;
    VolumetricMode m_lastVolumetricMode = VolumetricMode::Off;
    int m_lutEnvA = 0;
    int m_lutEnvB = 0;
    float m_lutBlend = 1.0F;
    bool m_autoExposureInitialized = false;
    int m_furIdleClip = -1;
    int m_furWalkClip = -1;
    int m_furAttackClip = -1;
    int m_pinkSheepIdleClip = -1;
    int m_pinkSheepWalkClip = -1;
    int m_pinkSheepAttackClip = -1;
    int m_sheepIdleClip = -1;
    int m_sheepWalkClip = -1;
    int m_sheepAttackClip = -1;
    struct StaticAssets {
        std::unique_ptr<StaticMesh> towerLinear;
        std::unique_ptr<StaticMesh> towerFan;
        std::unique_ptr<StaticMesh> towerPusher;
        std::unique_ptr<StaticMesh> towerPuller;
        std::unique_ptr<StaticMesh> routeBox;
        std::unique_ptr<StaticMesh> pillar;
        std::unique_ptr<StaticMesh> rubble;
        std::unique_ptr<StaticMesh> floatPad;
        std::unique_ptr<StaticMesh> mushroomJelly;
        std::unique_ptr<StaticMesh> mushroomGlass;
        std::unique_ptr<StaticMesh> mushroomCluster;
    };
    StaticAssets m_staticAssets;
    bool m_useStaticModels = true;
    bool m_pbrActive = false;
    std::vector<IRenderModule*> m_modules;
    glm::ivec2 m_moduleRenderSize{0};
    Mesh m_map;
    Mesh m_boxMarkers;
    Mesh m_floorMarkers;
    Mesh m_cube;
    Mesh m_hollowGateFrame;
    Mesh m_hollowGateCore;
    TowerGallery m_gallery;
    Mesh m_quad;
    Mesh m_water;
    Mesh m_iceShell;
    Mesh m_goldenHex;
    Mesh m_silenceRing;
    Mesh m_socketRing;
    Mesh m_wallArc;
    Mesh m_windArrow;
    WeatherParticles m_particles;
    WeatherParticles m_prayerSnow;
    SelectionCorners m_selection;
    HudRenderer m_hud;
    TerrainMaterials m_terrainMaterials;
    GLuint m_terrainTexture = 0;
    GLuint m_terrainWeightTexture = 0;
    GLuint m_fallbackWhite = 0;
    GLuint m_fallbackNormal = 0;
    GLuint m_fallbackBlack = 0;
    std::unique_ptr<Texture2D> m_groundEffects;
    glm::ivec2 m_groundEffectsSize{0};
    glm::vec3 m_gridTransform{};
    std::vector<glm::vec4> m_terrainData;
    std::vector<glm::vec4> m_groundData;
};
