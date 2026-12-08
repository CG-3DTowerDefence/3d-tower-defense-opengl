#pragma once

#include "RenderTargets.h"
#include "Shader.h"
#include "ShadowMap.h"
#include "PbrSettings.h"
#include "DynamicLights.h"
#include "RenderPath.h"
#include "TileLights.h"
#include "ScreenEffects.h"
#include "Vxgi.h"
#include "VolumetricClouds.h"
#include "LtcAreaLights.h"
#include "CombatVfxSystem.h"
#include "PortalRenderer.h"
#include "SkyAtmosphere.h"
#include "GpuDrivenRenderer.h"

#include <memory>

enum class WaterMode { Legacy, DepthShader, ShallowWaterTess };

struct WaterSettings {
    WaterMode mode = WaterMode::ShallowWaterTess;
    float waveScale = 1.0F;
    float waveSpeed = 1.0F;
    float foamWidth = 0.08F;
    float foamBrightness = 0.42F;
    float depthAbsorption = 0.95F;
    float reflectionStrength = 0.85F;
    glm::vec3 shallowColor{0.015F, 0.085F, 0.125F};
    glm::vec3 deepColor{0.003F, 0.018F, 0.042F};
    bool viewDepth = false;
    bool highGroundSpring = false;
    int resetFluidEpoch = 0;
    float gravity = 14.5F;
    float windWaveForce = 1.0F;
    float damping = 0.10F;
    float rippleStrength = 1.15F;
    float cascadeFoamBoost = 0.85F;
    float maxTessLevel = 12.0F;
    bool dynamicTess = true;
    int fluidDebugView = 0; // 0: Final Lit, 1: Depth (h), 2: Velocity, 3: Turbulence Foam
    float visualHeightScale = 1.00F;
    float refractionStrength = 0.45F;
    float causticsIntensity = 0.42F;
};

enum class SsrTraceMode { Exponential7A, HiZ13B };

struct SsrSettings {
    bool opaqueEnabled = false;
    bool waterEnabled = false;
    bool viewOnly = false;
    bool smoothConfidence = true;
    bool viewConfidence = false;
    float confidenceSoftness = 1.0F;
    bool Inspect() const { return viewOnly || viewConfidence; }
    SsrTraceMode traceMode = SsrTraceMode::HiZ13B;
    int maxSteps = 48;
    int hierarchySteps = 28;
    float maxDistance = 18.0F;
    float thickness = 0.35F;
    float maxRoughness = 0.55F;
    float intensity = 1.0F;
};

enum class ParticleMode { CpuLegacy, GpuCompute };

struct ParticleSettings {
    static constexpr int kMinCount = 1000;
    static constexpr int kMaxCount = 65536;

    ParticleMode mode = ParticleMode::GpuCompute;
    int count = 3072;
    float size = 1.0F;
    float emissiveBoost = 1.60F;
    bool softParticles = true;
    float softParticleFade = 0.25F;
};

enum class AaMode { Off, Fxaa, Taa };

struct FxaaSettings {
    bool enabled = false;
    bool showEdges = false;
    float contrastThreshold = 0.0312F;
    float relativeThreshold = 0.125F;
    float subpixelBlending = 0.75F;
};

struct PomSettings {
    bool enabled = false;
    bool selfShadow = true;
    float depth = 0.085F;
    int minLayers = 8;
    int maxLayers = 12;
};

struct ContactShadowSettings {
    bool enabled = false;
    int steps = 8;
    float maxDistance = 0.38F;
    float thickness = 0.08F;
    float intensity = 0.85F;
    bool viewOnly = false;
};

struct DecalSettings {
    bool enabled = false;
    bool resonance = true;
    bool frost = true;
    bool scorch = true;
    bool showBounds = false;
};

struct TerrainPbrSettings {
    bool enabled = false;           // 4-channel Height-Lerp PBR texture array (Step 13A)
    float heightBlendDepth = 0.22F; // Height-Lerp transition sharpness
    float markerPreserve = 0.72F;   // Gameplay functional tile color preservation
    bool dynamicWetness = false;    // SWE-coupled tide dynamic wetness
    float dryRate = 0.12F;          // Evaporation rate per second (~8.3s dry time)
    float wetDarken = 0.46F;        // Porous albedo darkening strength
    float wetMinRoughness = 0.12F;  // Water-film minimum roughness for SSR reflections
    bool viewWetness = false;       // Debug view: wetness heatmap
};

struct FungiSettings {
    float jellySss = 1.25F;
    float glassDispersion = 1.65F;
    float emissionScale = 1.20F;
};

struct SsssSettings {
    bool enabled = true;
    float width = 0.24F;          // World-space scattering radius (world units)
    float followSurface = 10.0F;  // Depth-aware silhouette/crease rejection
    float giantStrength = 1.0F;   // Profile 0: giant warm-orange jelly mushroom
    float monsterStrength = 1.0F; // Profile 1: organic monster skin
    int debugView = 0;            // 0: Final, 1: SSS Mask, 2: SSS Delta
};

enum class QualityPreset { Legacy, HighPerformance, ShowcaseUltra, Custom };

struct RenderSettings {
    bool offscreen = true;
    bool aces = false;
    bool wireframe = false;
    float exposure = 1.0F;
    bool autoRenderScale = true;
    bool collectTileHistogram = false;
    float renderScale = 1.0F;
    bool useStaticModels = true;
    ShadowSettings shadows;
    PbrSettings pbr;
    AtmosphereSettings atmosphere;
    GpuDrivenSettings gpuDriven;
    RenderPath path = RenderPath::Legacy;
    DeferredMode deferredMode = DeferredMode::Fullscreen;
    LightSettings lights;
    int gbufferView = 0;
    bool tileHeatmap = false;
    float heatmapOpacity = 0.52F;
    BloomSettings bloom;
    SsaoSettings ssao;
    GiMode giMode = GiMode::Off;
    SsgiSettings ssgi;
    VxgiSettings vxgi;
    CloudSettings clouds;
    LtcSettings ltc;
    CombatVfxSettings combatVfx;
    FungiSettings fungi;
    SsssSettings ssss;
    PortalSettings portal;
    PomSettings pom;
    TerrainPbrSettings terrain;
    ContactShadowSettings contactShadows;
    DecalSettings decals;
    WaterSettings water;
    ParticleSettings particles;
    AaMode aaMode = AaMode::Off;
    FxaaSettings fxaa;
    TaaSettings taa;
    MotionBlurSettings motionBlur;
    AutoExposureSettings autoExposure;
    ColorGradingSettings colorGrading;
    SsrSettings ssr;
    VolumetricSettings volumetric;
    SpotShadowSettings spotShadows;
    DofSettings dof;
    bool UsesHdr() const { return offscreen || path == RenderPath::DeferredPbr; }
};

void ApplyQualityPreset(RenderSettings& settings, QualityPreset preset);
QualityPreset DetectQualityPreset(const RenderSettings& settings);

class RenderPipeline {
public:
    explicit RenderPipeline(const std::filesystem::path& shaderDir);
    ~RenderPipeline();
    RenderPipeline(const RenderPipeline&) = delete;
    RenderPipeline& operator=(const RenderPipeline&) = delete;

    void BeginScene(int width, int height, const RenderSettings& settings, bool bloom);
    GLuint SceneFramebuffer() const { return m_scene ? m_scene->framebuffer.Id() : 0; }
    GLuint SceneDepth() const { return m_scene ? m_scene->depth.Id() : 0; }
    GLuint FullscreenVao() const { return m_fullscreenVao; }
    GLuint CopyGBufferDepth();
    GLuint GBufferDepth() const { return m_geometry ? m_geometry->DepthTexture() : 0; }
    void BeginDecalPass() const;
    void EndDecalPass() const;
    void CullScene(const glm::mat4& view, const glm::mat4& projection, int lightCount, bool collectHistogram);
    void DrawSsao(const glm::mat4& view, const glm::mat4& projection, const SsaoSettings& settings);
    void ResolveScene(const glm::mat4& view, const glm::mat4& viewProjection, const glm::mat4& projection,
                      float depthRange, bool tiled, const SsaoSettings* ssao,
                      const ContactShadowSettings* contact = nullptr, bool splitSpecular = false);
    void Resolve(const GBuffer& geometry, const Framebuffer& colorOnly, const Framebuffer& withDepth,
                 const glm::mat4& view, const glm::mat4& viewProjection, const glm::mat4& projection,
                 glm::vec3 projectionAndRange, bool tiled = false,
                 const SsaoSettings* ssao = nullptr,
                 const ContactShadowSettings* contact = nullptr,
                 bool splitSpecular = false, const Framebuffer* splitTarget = nullptr) const;
    void DrawSsss(const glm::mat4& projection, const SsssSettings& settings);
    const Shader& DeferredShader(bool tiled = false) const { return tiled ? m_tiledShader : m_deferredShader; }
    void BeginTransparency();
    void PrepareReactiveMask(bool enabled);
    GLuint ReactiveMask() const { return m_reactiveActive ? m_reactiveMask->Id() : 0; }
    void SetReactiveOutput(bool enabled) const;
    GLuint CopySceneColor(bool generateMipmaps = true);
    GLuint CopySceneDepth(bool usesHdr);
    void DrawOpaqueSsr(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye,
                       const PbrSettings& pbr, const glm::vec3& envRadiance, const SsrSettings& ssr,
                       GLuint sceneColorCopy, GLuint sceneDepthCopy,
                       GLuint hizPyramid = 0, int hizMipCount = 0);
    void DrawSsgi(const glm::mat4& view, const glm::mat4& projection, GLuint sceneColorCopy,
                  GLuint sceneDepthCopy, const SsgiSettings& settings, bool useSsao);
    void DrawVxgi(Vxgi& vxgi, const glm::mat4& viewProjection, glm::vec3 eye, const VxgiSettings& settings);
    void DrawVolumetric(const glm::mat4& viewProjection, const glm::mat4& projection,
                        const glm::vec3& eye, int lightCount, float time, glm::vec2 windDir,
                        float envDensityScale, bool darknessMode, GLuint sceneDepthCopy,
                        const VolumetricSettings& settings,
                        const SpotShadowAtlas* spotShadows, const SpotShadowSettings& spotSettings);
    void DrawFroxelVolumetric(GLuint sceneDepthCopy, const FroxelParams& params,
                              const VolumetricSettings& settings);
    void ResetFroxelHistory() { m_screenEffects.ResetFroxelHistory(); }
    void DrawDof(const glm::mat4& projection, float focusDistance, float intensity,
                 GLuint sceneDepthCopy, const DofSettings& settings);
    void DrawTaa(const glm::mat4& invCurrViewProj, const glm::mat4& prevViewProj,
                 glm::vec2 projectionZ, glm::vec2 historyUvOffset, glm::vec2 currJitter,
                 bool resetHistory, bool waterActive, GLuint sceneDepthCopy,
                 const TaaSettings& settings);
    void ResetTaaHistory() { m_screenEffects.ResetTaaHistory(); }
    void DrawMotionBlur(const glm::mat4& projection, const glm::mat4& invCurrViewProj,
                        const glm::mat4& prevViewProj, GLuint sceneDepthCopy,
                        const MotionBlurSettings& settings);
    void UpdateAutoExposure(float deltaSeconds, bool reset, const AutoExposureSettings& settings);
    float AdaptedExposure() const { return m_screenEffects.AdaptedExposure(); }
    float TargetExposure() const { return m_screenEffects.TargetExposure(); }
    float AdaptedLuminance() const { return m_screenEffects.AdaptedLuminance(); }
    void DrawBloom(const BloomSettings& settings);
    void Present(const RenderSettings& settings, const glm::mat4& projection,
                 float depthRange, bool previewDepth, bool bloom,
                 int lutEnvA = 0, int lutEnvB = 0, float lutBlend = 1.0F);
    void BeginOverlay();
    void EncodeDisplay(bool toIntermediate = false);
    void DrawFxaa(const FxaaSettings& settings) const;
    void DrawTileHeatmap(float opacity) const;

    GLuint ColorTexture() const { return m_scene ? m_scene->color.Id() : 0; }
    GLuint DepthPreviewTexture() const { return m_preview ? m_preview->color.Id() : 0; }
    GLuint SsaoPreviewTexture(bool raw) const { return m_screenEffects.SsaoTexture(raw); }
    glm::ivec2 Size() const { return m_size; }
    glm::ivec2 DisplaySize() const { return m_displaySize; }
    TileLights::Histogram ReadTileHistogram() const { return m_tiles.ReadHistogram(); }
    glm::ivec2 TileGrid() const { return TileLights::GridFor(m_size); }

private:
    struct SceneTarget {
        SceneTarget(int width, int height, GLenum colorFormat);
        Texture2D color;
        Texture2D depth;
        Framebuffer framebuffer;
        std::unique_ptr<Framebuffer> colorOnly;
    };
    struct PreviewTarget {
        explicit PreviewTarget(glm::ivec2 size);
        glm::ivec2 size;
        Texture2D color;
        Framebuffer framebuffer;
    };
    struct SsssTargets {
        SsssTargets(int width, int height);
        Texture2D diffuse;
        Texture2D specular;
        Texture2D temp;
        Framebuffer splitFbo;
        Framebuffer horizFbo;
    };
    void UpdateDepthPreview(const glm::mat4& projection, float depthRange);
    void DrawTriangle() const;

    Shader m_present;
    Shader m_previewShader;
    Shader m_displayShader;
    Shader m_fxaaShader;
    Shader m_ssrShader;
    Shader m_deferredShader;
    Shader m_tiledShader;
    Shader m_ssssShader;
    Shader m_heatmapShader;
    TileLights m_tiles;
    ScreenEffects m_screenEffects;
    std::unique_ptr<SceneTarget> m_scene;
    std::unique_ptr<SsssTargets> m_ssss;
    std::unique_ptr<PreviewTarget> m_preview;
    std::unique_ptr<PreviewTarget> m_ldr;
    std::unique_ptr<PreviewTarget> m_fxaaOut;
    std::unique_ptr<SceneTarget> m_output;
    std::unique_ptr<GBuffer> m_geometry;
    std::unique_ptr<Texture2D> m_colorCopy;
    std::unique_ptr<Texture2D> m_depthCopy;
    std::unique_ptr<Texture2D> m_reactiveMask;
    bool m_reactiveActive = false;
    glm::ivec2 m_size{0};
    glm::ivec2 m_displaySize{0};
    GLenum m_outputFormat = GL_RGBA8;
    GLuint m_fullscreenVao = 0;
};
