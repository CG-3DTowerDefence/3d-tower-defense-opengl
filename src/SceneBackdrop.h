#pragma once

#include "BackdropManifest.h"
#include "GpuDrivenRenderer.h"
#include "IRenderModule.h"
#include "Shader.h"
#include "StaticMesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Game;
class HiZPyramid;
class MaterialLibrary;

// Generic, data-driven peripheral scene module loaded per AtmospherePreset from
// assets/backdrops/<preset>.json. All models and resolved transforms/lights are
// built once inside OnLevelRebuilt(); the hot render path performs zero dynamic
// heap allocations and supports both GPU-Driven MDI and Legacy CPU rendering.
class SceneBackdrop : public IRenderModule {
public:
    struct ResolvedInstance {
        int assetIndex = -1;
        std::uint32_t mdiHandle = GpuDrivenRenderer::kInvalidDynamicAsset;
        glm::mat4 model{1.0F};
        glm::mat3 normalMatrix{1.0F};
        glm::vec3 worldCenter{0.0F};
        glm::vec3 worldHalfExtent{0.5F};
        glm::vec3 colorTint{1.0F};
        bool hasEmissiveOverride = false;
        glm::vec3 emissiveOverride{0.0F};
        BackdropPulseMode pulseMode = BackdropPulseMode::None;
        float pulsePhase = 0.0F;
        bool castShadow = false;
        bool vxgiProxy = false;
        float vxgiEmissive = 0.0F;
        bool waterSurface = false;
        BackdropWaterStyle waterStyle = BackdropWaterStyle::Ocean;
        bool foliageSurface = false;
        bool inkPeakSurface = false;
        bool cloudVeilSurface = false;
        bool stargateSurface = false;
        BackdropStargateStyle stargateStyle = BackdropStargateStyle::BlackHole;
        BackdropVeilStyle veilStyle = BackdropVeilStyle::Cloud;
        bool hologramSurface = false;
        BackdropHoloStyle holoStyle = BackdropHoloStyle::HoloRing;
        glm::vec3 vxgiAlbedo{0.18F, 0.20F, 0.24F};
        glm::vec3 vxgiEmissionBase{0.0F};
    };

    struct ResolvedAreaLight {
        std::string id;
        glm::vec3 center{0.0F};
        glm::vec3 halfWidth{1.0F, 0.0F, 0.0F};
        glm::vec3 halfHeight{0.0F, 1.0F, 0.0F};
        glm::vec3 color{1.0F};
        float intensity = 1.0F;
        float range = 12.0F;
        int priority = 0;
        bool twoSided = false;
        BackdropPulseMode pulseMode = BackdropPulseMode::None;
        float pulsePhase = 0.0F;
    };

    struct ResolvedSpotLight {
        std::string id;
        glm::vec3 position{0.0F};
        glm::vec3 direction{0.0F, -1.0F, 0.0F};
        glm::vec3 color{1.0F};
        float intensity = 1.0F;
        float range = 20.0F;
        float innerConeDegrees = 18.0F;
        float outerConeDegrees = 32.0F;
        bool castShadow = false;
        int priority = 0;
        BackdropSpotSweepMode sweepMode = BackdropSpotSweepMode::Sway;
        float sweepSpeed = 1.0F;
        float sweepPhase = 0.0F;
        float emitterOffset = 0.0F;
    };

    struct ResolvedPointLight {
        std::string id;
        glm::vec3 position{0.0F};
        glm::vec3 color{1.0F};
        float intensity = 1.0F;
        float range = 10.0F;
        int priority = 0;
        BackdropPulseMode pulseMode = BackdropPulseMode::None;
        float pulsePhase = 0.0F;
    };

    explicit SceneBackdrop(const std::filesystem::path& shaderDir);
    ~SceneBackdrop() override = default;
    SceneBackdrop(const SceneBackdrop&) = delete;
    SceneBackdrop& operator=(const SceneBackdrop&) = delete;

    const char* Name() const override { return "SceneBackdrop"; }
    void OnResetHistory() override;
    void OnLevelRebuilt(const Game& game) override;

    bool Active() const {
        return !m_instances.empty() || !m_oceanInstances.empty() || !m_foliageInstances.empty() ||
               !m_inkPeakInstances.empty() || !m_cloudVeilInstances.empty() ||
               !m_stargateInstances.empty() || !m_hologramInstances.empty();
    }
    bool MdiReady() const { return !m_instances.empty() && m_mdi.IsReady(); }
    bool HasOceanSurfaces() const { return !m_oceanInstances.empty(); }
    bool HasFoliageSurfaces() const { return !m_foliageInstances.empty(); }
    bool HasInkPeakSurfaces() const { return !m_inkPeakInstances.empty(); }
    bool HasCloudVeilSurfaces() const { return !m_cloudVeilInstances.empty(); }
    bool HasStargateSurfaces() const { return !m_stargateInstances.empty(); }
    bool HasHologramSurfaces() const { return !m_hologramInstances.empty(); }
    std::optional<AtmospherePreset> LoadedPreset() const { return m_loadedPreset; }

    void UpdateIris(float time, float previousTime);

    // GPU-Driven MDI path
    void PrepareMdiFrame(float animationTime, const glm::mat4& unjitteredViewProj,
                         const glm::mat4& prevUnjitteredViewProj, const HiZPyramid& prevHiZ,
                         const GpuDrivenSettings& settings);
    void DrawMdiGeometryPass1(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                              const glm::mat4& prevViewProj, float normalStrength,
                              float rainWetness = 0.0F, float animationTime = 0.0F) const;
    bool NeedsMdiRetest() const { return MdiReady() && m_mdi.NeedsRetest(); }
    void CullMdiPass2(const glm::mat4& viewProj, const HiZPyramid& currHiZ);
    void DrawMdiGeometryPass2(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                              const glm::mat4& prevViewProj, float normalStrength,
                              float rainWetness = 0.0F, float animationTime = 0.0F) const;
    void CommitMdiStatsReadback();
    void DrawMdiShadow(const glm::mat4& lightViewProj) const;
    const GpuDrivenStats& MdiStats() const { return m_mdi.Stats(); }

    // Legacy CPU path
    void DrawLegacyOpaque(const Shader& shader, const MaterialLibrary& materials, bool pbr,
                          float animationTime, int& outObjects, int& outSubmeshes, int& outDrawCalls,
                          float rainWetness = 0.0F) const;
    void DrawLegacyShadow(const Shader& depthShader) const;

    // Dedicated peripheral dynamic ocean surface path (shared by MDI, Legacy, and Portal/Forward paths).
    void DrawOcean(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                   const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                   const glm::vec3& lightDirection, float animationTime,
                   float normalStrength, bool writeGBuffer, bool advanceHistory = true,
                   int* outObjects = nullptr, int* outSubmeshes = nullptr,
                   int* outDrawCalls = nullptr);

    // Dedicated high-res alpha-masked two-sided wind-swaying foliage path (shared by MDI, Legacy, and Portal).
    void DrawFoliage(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                     const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                     const glm::vec3& lightDirection, float animationTime,
                     float normalStrength, const MaterialLibrary& materials,
                     bool writeGBuffer, bool advanceHistory = true,
                     int* outObjects = nullptr, int* outSubmeshes = nullptr,
                     int* outDrawCalls = nullptr);
    void DrawFoliageShadow(const glm::mat4& lightViewProj, float animationTime,
                           const MaterialLibrary& materials) const;

    // Dedicated distant Feibai ink-wash peak path (shared by MDI, Legacy, and Portal/Forward paths).
    void DrawInkPeaks(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                      const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                      const glm::vec3& lightDirection, const MaterialLibrary& materials,
                      bool writeGBuffer, int* outObjects = nullptr,
                      int* outSubmeshes = nullptr, int* outDrawCalls = nullptr) const;

    // Dedicated soft-depth flowing cloud veil path (drawn in transparent stage before Weather).
    void DrawCloudVeils(const glm::mat4& viewProjection, const glm::mat4& projection,
                        const glm::vec3& eyePos, const glm::vec3& lightDirection,
                        float animationTime, GLuint sceneDepthCopy) const;

    // Dedicated Precursor Stargate singularity deep-space portal path (G-Buffer + Portal forward fallback).
    void DrawStargates(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                       const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                       const glm::vec3& lightDirection, float animationTime,
                       bool writeGBuffer, int* outObjects = nullptr,
                       int* outSubmeshes = nullptr, int* outDrawCalls = nullptr) const;

    // Dedicated WBOIT sci-fi hologram ring & vacuum optical glass curtain path (Portal -> WBOIT -> Weather).
    void DrawHolograms(const glm::mat4& viewProjection, const glm::vec3& eyePos,
                       const glm::vec3& lightDirection, const glm::vec3& sunRadiance,
                       float animationTime, const MaterialLibrary& materials,
                       bool oit) const;

    // Read-only accessors for Step 2 (LTC / DynamicLights / VXGI / InkPeak / CloudVeil / Stargate / Hologram integration)
    const BackdropManifest& Manifest() const { return m_manifest; }
    const std::vector<ResolvedInstance>& Instances() const { return m_instances; }
    const std::vector<ResolvedInstance>& OceanInstances() const { return m_oceanInstances; }
    const std::vector<ResolvedInstance>& FoliageInstances() const { return m_foliageInstances; }
    const std::vector<ResolvedInstance>& InkPeakInstances() const { return m_inkPeakInstances; }
    const std::vector<ResolvedInstance>& CloudVeilInstances() const { return m_cloudVeilInstances; }
    const std::vector<ResolvedInstance>& StargateInstances() const { return m_stargateInstances; }
    const std::vector<ResolvedInstance>& HologramInstances() const { return m_hologramInstances; }
    const std::vector<ResolvedAreaLight>& AreaLights() const { return m_areaLights; }
    const std::vector<ResolvedSpotLight>& SpotLights() const { return m_spotLights; }
    const std::vector<ResolvedPointLight>& PointLights() const { return m_pointLights; }

private:
    struct LoadedAsset {
        std::string id;
        std::unique_ptr<StaticMesh> mesh;
        std::uint32_t mdiHandle = GpuDrivenRenderer::kInvalidDynamicAsset;
        int partCount = 0;
        glm::vec3 localCenter{0.0F};
        glm::vec3 localHalfExtent{0.5F};
        glm::vec3 proxyAlbedo{0.18F, 0.20F, 0.24F};
        glm::vec3 proxyEmissiveColor{0.78F, 0.86F, 1.0F};
        bool isHoloScreen = false;
    };

    void ClearAll();
    void ResolveForGrid(const MapGrid& grid);

    std::filesystem::path m_assetRoot;
    GpuDrivenRenderer m_mdi;
    Shader m_oceanShader;
    Shader m_foliageShader;
    Shader m_foliageShadowShader;
    Shader m_inkPeakShader;
    Shader m_cloudVeilShader;
    Shader m_stargateShader;
    Shader m_hologramShader;
    std::optional<AtmospherePreset> m_loadedPreset;
    BackdropManifest m_manifest;
    std::vector<LoadedAsset> m_assets;
    std::vector<ResolvedInstance> m_instances;
    std::optional<std::size_t> m_iris;
    glm::mat4 m_irisBase{1.0F};
    glm::mat4 m_irisPrevious{1.0F};
    std::vector<ResolvedInstance> m_oceanInstances;
    std::vector<ResolvedInstance> m_foliageInstances;
    std::vector<ResolvedInstance> m_inkPeakInstances;
    std::vector<ResolvedInstance> m_cloudVeilInstances;
    std::vector<ResolvedInstance> m_stargateInstances;
    std::vector<ResolvedInstance> m_hologramInstances;
    std::vector<ResolvedAreaLight> m_areaLights;
    std::vector<ResolvedSpotLight> m_spotLights;
    std::vector<ResolvedPointLight> m_pointLights;
    glm::vec4 m_boardBoundsMinMax{-6.5F, -4.0F, 6.5F, 4.0F};
    float m_prevAnimTime = 0.0F;
    bool m_hasPrevAnimTime = false;
    float m_prevFoliageAnimTime = 0.0F;
    bool m_hasPrevFoliageAnimTime = false;
};
