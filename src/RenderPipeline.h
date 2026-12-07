#pragma once

#include "RenderTargets.h"
#include "Shader.h"
#include "ShadowMap.h"
#include "PbrSettings.h"
#include "DynamicLights.h"
#include "RenderPath.h"
#include "TileLights.h"
#include "ScreenEffects.h"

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

struct SsrSettings {
    bool opaqueEnabled = false;
    bool waterEnabled = false;
    bool viewOnly = false;
    int maxSteps = 48;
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
};

struct FxaaSettings {
    bool enabled = false;
    bool showEdges = false;
    float contrastThreshold = 0.0312F;
    float relativeThreshold = 0.125F;
    float subpixelBlending = 0.75F;
};

enum class QualityPreset { Legacy, HighPerformance, ShowcaseUltra, Custom };

struct RenderSettings {
    bool offscreen = true;
    bool aces = false;
    bool wireframe = false;
    float exposure = 1.0F;
    bool autoRenderScale = true;
    float renderScale = 1.0F;
    bool useStaticModels = true;
    ShadowSettings shadows;
    PbrSettings pbr;
    RenderPath path = RenderPath::Legacy;
    DeferredMode deferredMode = DeferredMode::Fullscreen;
    LightSettings lights;
    int gbufferView = 0;
    bool tileHeatmap = false;
    float heatmapOpacity = 0.52F;
    BloomSettings bloom;
    SsaoSettings ssao;
    WaterSettings water;
    ParticleSettings particles;
    FxaaSettings fxaa;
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
    void CullScene(const glm::mat4& view, const glm::mat4& projection, int lightCount);
    void DrawSsao(const glm::mat4& view, const glm::mat4& projection, const SsaoSettings& settings);
    void ResolveScene(const glm::mat4& viewProjection, const glm::mat4& projection, float depthRange,
                      bool tiled, const SsaoSettings* ssao);
    void Resolve(const GBuffer& geometry, const Framebuffer& colorOnly, const Framebuffer& withDepth,
                 const glm::mat4& viewProjection, glm::vec3 projectionAndRange, bool tiled = false,
                 const SsaoSettings* ssao = nullptr) const;
    const Shader& DeferredShader(bool tiled = false) const { return tiled ? m_tiledShader : m_deferredShader; }
    void BeginTransparency();
    GLuint CopySceneColor(bool generateMipmaps = true);
    GLuint CopySceneDepth(bool usesHdr);
    void DrawOpaqueSsr(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye,
                       const PbrSettings& pbr, const glm::vec3& envRadiance, const SsrSettings& ssr,
                       GLuint sceneColorCopy, GLuint sceneDepthCopy);
    void DrawVolumetric(const glm::mat4& viewProjection, const glm::mat4& projection,
                        const glm::vec3& eye, int lightCount, float time, glm::vec2 windDir,
                        float envDensityScale, bool darknessMode, GLuint sceneDepthCopy,
                        const VolumetricSettings& settings,
                        const SpotShadowAtlas* spotShadows, const SpotShadowSettings& spotSettings);
    void DrawDof(const glm::mat4& projection, float focusDistance, float intensity,
                 GLuint sceneDepthCopy, const DofSettings& settings);
    void DrawBloom(const BloomSettings& settings);
    void Present(const RenderSettings& settings, const glm::mat4& projection,
                 float depthRange, bool previewDepth, bool bloom);
    void BeginOverlay();
    void EncodeDisplay(bool toIntermediate = false);
    void DrawFxaa(const FxaaSettings& settings) const;
    void DrawTileHeatmap(float opacity) const;

    GLuint ColorTexture() const { return m_scene ? m_scene->color.Id() : 0; }
    GLuint DepthPreviewTexture() const { return m_preview ? m_preview->color.Id() : 0; }
    GLuint SsaoPreviewTexture(bool raw) const { return m_screenEffects.SsaoTexture(raw); }
    glm::ivec2 Size() const { return m_size; }
    glm::ivec2 DisplaySize() const { return m_displaySize; }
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
    void UpdateDepthPreview(const glm::mat4& projection, float depthRange);
    void DrawTriangle() const;

    Shader m_present;
    Shader m_previewShader;
    Shader m_displayShader;
    Shader m_fxaaShader;
    Shader m_ssrShader;
    Shader m_deferredShader;
    Shader m_tiledShader;
    Shader m_heatmapShader;
    TileLights m_tiles;
    ScreenEffects m_screenEffects;
    std::unique_ptr<SceneTarget> m_scene;
    std::unique_ptr<PreviewTarget> m_preview;
    std::unique_ptr<PreviewTarget> m_ldr;
    std::unique_ptr<PreviewTarget> m_fxaaOut;
    std::unique_ptr<SceneTarget> m_output;
    std::unique_ptr<GBuffer> m_geometry;
    std::unique_ptr<Texture2D> m_colorCopy;
    std::unique_ptr<Texture2D> m_depthCopy;
    glm::ivec2 m_size{0};
    glm::ivec2 m_displaySize{0};
    GLenum m_outputFormat = GL_RGBA8;
    GLuint m_fullscreenVao = 0;
};
