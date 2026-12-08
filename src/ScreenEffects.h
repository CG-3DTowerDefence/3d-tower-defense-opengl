#pragma once

#include "RenderTargets.h"
#include "Shader.h"
#include "ShadowMap.h"
#include "SpotShadowAtlas.h"

#include <array>
#include <cstdint>
#include <memory>

struct BloomSettings {
    bool enabled = false;
    bool only = false;
    float threshold = 0.90F;
    float knee = 0.45F;
    float intensity = 0.12F;
    float radius = 1.0F;
};

enum class SsaoView { Final, Raw, Filtered };

struct SsaoSettings {
    bool enabled = false;
    SsaoView view = SsaoView::Final;
    float radius = 0.85F;
    float bias = 0.035F;
    float power = 1.6F;
    int sampleCount = 16;
    bool fastUpsample = true;
};

struct SsgiSettings {
    bool viewOnly = false;
    int rays = 4;
    int steps = 12;
    float distance = 4.0F;
    float intensity = 0.85F;
    float thickness = 0.16F;
};

enum class VolumetricMode { Off, ScreenSpace7B, Froxel3D };

struct VolumetricSettings {
    VolumetricMode mode = VolumetricMode::Off;
    bool enabled = false;
    bool viewOnly = false;
    int steps = 32;
    float density = 0.28F;
    float anisotropy = 0.65F;
    float intensity = 1.0F;
    float noiseStrength = 0.45F;
    float maxDistance = 36.0F;
    bool sunGodRays = true;
    bool spotShadowBeams = true;
    bool temporalReprojection = true;
    float heightFalloff = 0.42F;
    float temporalWeight = 0.85F;
    float froxelDensityScale = 1.0F;
    bool overrideEnvDensity = false;
    float manualDensity = 0.55F;
};

struct FroxelParams {
    glm::mat4 view{1.0F};
    glm::mat4 projection{1.0F};
    glm::mat4 prevView{1.0F};
    glm::mat4 prevProjection{1.0F};
    glm::vec3 eye{0.0F};
    glm::vec3 sunRadiance{0.0F};
    glm::vec3 ambientScattering{0.0F};
    glm::vec2 windDir{1.0F, 0.0F};
    float time = 0.0F;
    float baseDensity = 0.0F;
    int lightCount = 0;
    bool darknessMode = false;
    bool resetHistory = false;
    bool advanceJitter = true;
    const ShadowMap* shadowMap = nullptr;
    const ShadowSettings* shadowSettings = nullptr;
    const SpotShadowAtlas* spotShadows = nullptr;
    const SpotShadowSettings* spotSettings = nullptr;
};

enum class DofMode { AutoFocusTower, TiltShiftOverview, Manual };

struct DofSettings {
    bool enabled = false;
    DofMode mode = DofMode::AutoFocusTower;
    float aperture = 0.90F;
    float maxBlurPx = 14.0F;
    float focusRange = 2.8F;
    float manualFocusDistance = 10.5F;
    int sampleCount = 16;
    bool viewCoC = false;
};

struct TaaSettings {
    float feedback = 0.90F;
    float varianceGamma = 1.15F;
    float sharpness = 0.18F;
    bool viewVelocity = false;
    bool temporalRejection = true;
    bool viewRejection = false;
    float reactiveScale = 1.0F;
    float disocclusionScale = 1.0F;
};

struct MotionBlurSettings {
    bool enabled = false;
    float shutterStrength = 1.0F;
    int sampleCount = 7;
    float maxBlurPx = 24.0F;
    bool viewTileVelocity = false;
};

struct AutoExposureSettings {
    bool enabled = false;
    float evBias = 0.0F;
    float adaptSpeed = 2.2F;
    float minExposure = 0.45F;
    float maxExposure = 2.40F;
    float keyValue = 0.18F;
    float minLogLum = -8.0F;
    float maxLogLum = 4.0F;
};

struct ColorGradingSettings {
    bool lutEnabled = false;
    float lutStrength = 0.65F;
    float vignetteIntensity = 0.15F;
};

class ScreenEffects {
public:
    explicit ScreenEffects(const std::filesystem::path& shaderDir);
    ~ScreenEffects();
    ScreenEffects(const ScreenEffects&) = delete;
    ScreenEffects& operator=(const ScreenEffects&) = delete;
    void Resize(glm::ivec2 extent);
    void DrawBloom(GLuint fullscreenVao, GLuint hdrColor, const BloomSettings& settings);
    void DrawSsao(GLuint fullscreenVao, const GBuffer& geometry, const glm::mat4& view,
                  const glm::mat4& projection, const SsaoSettings& settings);
    void DrawSsgi(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint sceneColorCopy, GLuint sceneDepthCopy,
                  const GBuffer& geometry, const glm::mat4& view, const glm::mat4& projection,
                  const SsgiSettings& settings, bool useSsao);
    void DrawVolumetric(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint sceneDepthCopy,
                        const glm::mat4& viewProjection, const glm::mat4& projection,
                        const glm::vec3& eye, int lightCount, float time, glm::vec2 windDir,
                        float envDensityScale, bool darknessMode, const VolumetricSettings& settings,
                        const SpotShadowAtlas* spotShadows, const SpotShadowSettings& spotSettings);
    void DrawFroxelVolumetric(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint sceneDepthCopy,
                              const FroxelParams& params, const VolumetricSettings& settings);
    void ResetFroxelHistory() { m_froxelHistoryValid = false; }
    void DrawDof(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint hdrColorCopy, GLuint sceneDepthCopy,
                 const glm::mat4& projection, float focusDistance, float intensity,
                 const DofSettings& settings);
    GLuint DrawTaa(GLuint fullscreenVao, GLuint currentHdrColor, GLuint velocityTexture, GLuint sceneDepthCopy,
                   const glm::mat4& invCurrViewProj, const glm::mat4& prevViewProj,
                   GLuint reactiveMask, glm::vec2 projectionZ, glm::vec2 historyUvOffset, glm::vec2 currJitter,
                   bool resetHistory, bool waterActive, const TaaSettings& settings);
    void ResetTaaHistory() { m_taaHistoryValid = false; }
    void DrawMotionBlur(GLuint fullscreenVao, GLuint targetColorOnlyFbo, GLuint hdrColorCopy,
                        GLuint velocityTexture, GLuint sceneDepthCopy, const glm::mat4& projection,
                        const glm::mat4& invCurrViewProj, const glm::mat4& prevViewProj,
                        const MotionBlurSettings& settings);
    void UpdateAutoExposure(GLuint hdrColor, float deltaSeconds, bool reset,
                            const AutoExposureSettings& settings);
    GLuint ExposureBuffer() const { return m_exposureBuffer; }
    float AdaptedExposure() const { return m_adaptedExposure; }
    float TargetExposure() const { return m_targetExposure; }
    float AdaptedLuminance() const { return m_adaptedLum; }
    GLuint LutTexture(int envIndex) const;

    GLuint BloomTexture() const { return m_bloom[0] ? m_bloom[0]->color.Id() : 0; }
    GLuint SsaoTexture(bool raw) const;

private:
    static constexpr std::size_t kBloomLevels = 6;

    struct Target {
        Target(glm::ivec2 extent, GLenum format, GLint filter);
        void Bind() const;
        glm::ivec2 size;
        Texture2D color;
        Framebuffer framebuffer;
    };
    struct SsaoTargets {
        explicit SsaoTargets(glm::ivec2 extent);
        Target raw;
        Target horizontal;
        Target filtered;
    };
    struct HdrFilterTargets {
        explicit HdrFilterTargets(glm::ivec2 extent);
        Target raw;
        Target horizontal;
        Target filtered;
    };

    Shader m_downsample;
    Shader m_upsample;
    Shader m_ssao;
    Shader m_bilateral;
    Shader m_ssgi;
    Shader m_ssgiBilateral;
    Shader m_ssgiComposite;
    Shader m_volumetric;
    Shader m_volumetricBilateral;
    Shader m_volumetricComposite;
    Shader m_froxelInjectShader;
    Shader m_froxelIntegrateShader;
    Shader m_froxelApplyShader;
    Shader m_dof;
    Shader m_taa;
    Shader m_mbTileMax;
    Shader m_mbNeighborMax;
    Shader m_mbReconstruct;
    Shader m_lumHistogram;
    Shader m_lumAdapt;
    Texture2D m_noise;
    glm::ivec2 m_extent{0};
    std::array<std::unique_ptr<Target>, kBloomLevels> m_bloom;
    std::unique_ptr<SsaoTargets> m_ao;
    std::unique_ptr<HdrFilterTargets> m_gi;
    std::unique_ptr<HdrFilterTargets> m_vol;
    struct TaaHistory {
        explicit TaaHistory(glm::ivec2 size);
        Texture2D color;
        Texture2D depth;
        Framebuffer framebuffer;
    };
    std::array<std::unique_ptr<TaaHistory>, 2> m_taaHistory;
    bool m_lastTemporalRejection = false;
    std::unique_ptr<Texture2D> m_taaDebug;
    int m_taaCurr = 0;
    bool m_taaHistoryValid = false;
    std::unique_ptr<Target> m_mbTileTarget;
    std::unique_ptr<Target> m_mbNeighborTarget;
    GLuint m_histBuffer = 0;
    GLuint m_exposureBuffer = 0;
    float m_adaptedLum = 0.18F;
    float m_adaptedExposure = 1.0F;
    float m_targetExposure = 1.0F;
    std::array<GLuint, 5> m_luts{};
    std::array<GLuint, 2> m_froxelInject{};
    GLuint m_froxelIntegrated = 0;
    int m_froxelCurr = 0;
    bool m_froxelHistoryValid = false;
    std::uint32_t m_froxelJitterFrame = 0;
};
