#pragma once

#include "RingSsbo.h"

#include "IRenderModule.h"

#include "HiZPyramid.h"
#include "Shader.h"
#include "StaticModel.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

enum class StaticAssetId : std::uint32_t {
    TowerLinear = 0,
    TowerFan = 1,
    TowerPusher = 2,
    TowerPuller = 3,
    RouteBox = 4,
    Pillar = 5,
    Rubble = 6,
    FloatPad = 7,
    MushroomCluster = 8,
    Count = 9
};

struct GpuDrivenSettings {
    bool enabled = false;
    bool frustumCulling = true;
    bool occlusionCulling = true;
    bool freezeCullFrustum = false;
    int stressInstances = 0;
    int hizPreviewMip = 0;
};

struct GpuDrivenStats {
    int totalObjectInstances = 0;
    int totalSubmeshInstances = 0;
    int frustumCulledInstances = 0;
    int occlusionCulledInstances = 0;
    int visibleSubmeshInstances = 0;
    int pass2VisibleInstances = 0;
    int staticDrawCalls = 0;
    float cullRatioPercent = 0.0F;
};

class GpuDrivenRenderer : public IRenderModule {
public:
    const char* Name() const override { return "GpuDrivenRenderer"; }
    void OnResetHistory() override;

    static constexpr int kTexSize = 256;
    static constexpr int kTexMipLevels = 9; // log2(256) + 1
    static constexpr int kStatsRingSize = 3;
    static constexpr std::uint32_t kInvalidDynamicAsset = 0xFFFFFFFFU;
    static constexpr std::uint32_t kFlagNoShadow = 1U << 0;
    static constexpr std::uint32_t kFlagEmissiveReplace = 1U << 1;
    static constexpr std::uint32_t kFlagEmissiveScale = 1U << 2;

    explicit GpuDrivenRenderer(const std::filesystem::path& shaderDir);
    ~GpuDrivenRenderer();
    GpuDrivenRenderer(const GpuDrivenRenderer&) = delete;
    GpuDrivenRenderer& operator=(const GpuDrivenRenderer&) = delete;

    void RegisterAsset(StaticAssetId id, const StaticModel& model,
                       const std::filesystem::path& imageDirectory = {});
    std::uint32_t RegisterDynamicAsset(const StaticModel& model,
                                       const std::filesystem::path& imageDirectory = {});
    void ResetAssets();
    void Finalize();
    void ReserveInstances(std::size_t submeshInstanceCount);
    bool IsReady() const { return m_ready && !m_submeshes.empty(); }
    bool HasAsset(StaticAssetId id) const;
    bool HasDynamicAsset(std::uint32_t handle) const;

    void BeginFrame();
    void SubmitInstance(StaticAssetId id, const glm::mat4& model, const glm::mat4& prevModel,
                        const glm::vec3& colorTint, float hitFlash = 0.0F,
                        const glm::vec3& emissiveOverride = glm::vec3{0.0F},
                        std::uint32_t flags = 0U);
    void SubmitDynamicInstance(std::uint32_t handle, const glm::mat4& model, const glm::mat4& prevModel,
                               const glm::vec3& colorTint, float hitFlash = 0.0F,
                               const glm::vec3& emissiveOverride = glm::vec3{0.0F},
                               std::uint32_t flags = 0U);

    // Pass 1: Async-reads previous frame stats, uploads instance SSBO, runs Frustum + Prev-Frame Hi-Z culling.
    void UploadAndCullPass1(const glm::mat4& unjitteredViewProj, const glm::mat4& prevUnjitteredViewProj,
                            const HiZPyramid& prevHiZ, const GpuDrivenSettings& settings);

    // Issues ONE single glMultiDrawElementsIndirect call for Pass 1 visible static objects in G-Buffer pass.
    void DrawGeometryPass1(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                           const glm::mat4& prevViewProj, float normalStrength = 1.0F,
                           float rainWetness = 0.0F, float animationTime = 0.0F) const;

    // Pass 2: Retests Pass-1 Hi-Z occluded candidates against freshly built current-frame Hi-Z to prevent 1-frame pop.
    void CullPass2(const glm::mat4& viewProj, const HiZPyramid& currHiZ);

    // Issues ONE lightweight glMultiDrawElementsIndirect call for any Pass 2 newly revealed static objects.
    void DrawGeometryPass2(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                           const glm::mat4& prevViewProj, float normalStrength = 1.0F,
                           float rainWetness = 0.0F, float animationTime = 0.0F) const;

    // Enqueues non-blocking copy of GPU cull stats into the 3-frame persistent ring buffer.
    void CommitStatsReadback();
    bool NeedsRetest() const { return m_needsRetest; }
    GLuint RetestStatsForRefresh() const { return m_pass2Dispatched ? m_statsBuffer : 0; }

    // Issues ONE single glMultiDrawElementsIndirect call for all (unculled) static shadow casters.
    void DrawShadow(const glm::mat4& lightViewProj) const;

    const GpuDrivenStats& Stats() const { return m_stats; }

private:
    struct SubmeshInfo {
        std::uint32_t indexCount = 0;
        std::uint32_t firstIndex = 0;
        std::int32_t baseVertex = 0;
        std::uint32_t materialId = 0;
        glm::vec3 localCenter{0.0F};
        glm::vec3 localHalfExtent{0.0F};
    };

    struct AssetRange {
        std::uint32_t firstSubmesh = 0;
        std::uint32_t submeshCount = 0;
    };

    // Strict 64-byte std430-aligned material table entry (Step 12B).
    struct alignas(16) GpuMaterial {
        glm::vec4 baseColorFactor{1.0F};
        glm::vec4 emissiveAndStrength{0.0F, 0.0F, 0.0F, 1.0F}; // rgb = emissiveFactor, a = emissiveStrength
        glm::vec4 pbrParams{0.0F, 0.5F, 1.0F, 1.0F};           // x = metallic, y = roughness, z = normalScale, w = aoStrength
        glm::ivec4 texLayers{-1, -1, -1, -1};                  // x = baseColor, y = normal, z = mr, w = emissive
    };
    static_assert(sizeof(GpuMaterial) == 64, "GpuMaterial must be strictly 64 bytes std430-aligned");

    struct alignas(16) GpuInstanceInput {
        glm::mat4 model{1.0F};
        glm::mat4 prevModel{1.0F};
        glm::vec4 worldSphere{0.0F, 0.0F, 0.0F, 1.0F};
        glm::vec4 worldHalfExtent{0.0F};
        glm::vec4 colorTint{1.0F, 1.0F, 1.0F, 0.0F};
        glm::vec4 emissiveOverride{0.0F};
        std::uint32_t submeshId = 0;
        std::uint32_t materialId = 0;
        std::uint32_t flags = 0;
        std::uint32_t pad = 0;
    };

    struct DrawElementsIndirectCommand {
        std::uint32_t count = 0;
        std::uint32_t instanceCount = 0;
        std::uint32_t firstIndex = 0;
        std::int32_t baseVertex = 0;
        std::uint32_t baseInstance = 0;
    };
    static_assert(sizeof(GpuInstanceInput) == 208, "GPU instance layout must match std430");

    struct CullStatsGpu {
        std::uint32_t frustumCulled = 0;
        std::uint32_t occludedPass1 = 0;
        std::uint32_t visiblePass1 = 0;
        std::uint32_t visiblePass2 = 0;
    };

    void ReleaseAssetResources();
    AssetRange RegisterAssetInternal(const StaticModel& model, const std::filesystem::path& imageDirectory);
    void SubmitRange(const AssetRange& range, const glm::mat4& model, const glm::mat4& prevModel,
                     const glm::vec3& colorTint, float hitFlash,
                     const glm::vec3& emissiveOverride, std::uint32_t flags);
    void EnsureCapacity(std::size_t instanceCount);
    void PollAsyncStats();
    void DrawGeometryInternal(GLuint cmdBuffer, GLuint indexBuffer,
                              const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                              const glm::mat4& prevViewProj, float normalStrength,
                              float rainWetness, float animationTime) const;
    static GLuint UploadTextureArray(const std::vector<std::vector<unsigned char>>& layers,
                                     GLenum internalFormat, std::array<unsigned char, 4> fallbackPixel);
    static std::array<glm::vec4, 6> ExtractFrustumPlanes(const glm::mat4& vp);

    Shader m_cullShader;
    Shader m_meshShader;
    Shader m_shadowShader;

    std::vector<StaticVertex> m_stagingVertices;
    std::vector<std::uint32_t> m_stagingIndices;
    std::vector<std::vector<unsigned char>> m_stagingBaseColor;
    std::vector<std::vector<unsigned char>> m_stagingNormal;
    std::vector<std::vector<unsigned char>> m_stagingMr;
    std::vector<std::vector<unsigned char>> m_stagingEmissive;

    std::vector<SubmeshInfo> m_submeshes;
    std::vector<GpuMaterial> m_materials;
    std::array<AssetRange, static_cast<std::size_t>(StaticAssetId::Count)> m_assets{};
    std::vector<AssetRange> m_dynamicAssets;

    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLuint m_ebo = 0;
    GLuint m_materialBuffer = 0;
    RingSsbo m_instanceBuffer;
    GLuint m_drawCmdBuffer = 0;
    GLuint m_visibleIndexBuffer = 0;
    GLuint m_pass2CmdBuffer = 0;
    GLuint m_pass2VisibleIndexBuffer = 0;
    GLuint m_retestIndexBuffer = 0;
    GLuint m_retestDispatchBuffer = 0;
    RingSsbo m_shadowCmdBuffer;
    RingSsbo m_cullCommandTemplate;
    RingSsbo m_shadowIndexBuffer;
    GLuint m_statsBuffer = 0;
    std::array<GLuint, kStatsRingSize> m_statsReadback{};
    std::array<const CullStatsGpu*, kStatsRingSize> m_statsMapped{};
    std::array<GLsync, kStatsRingSize> m_statsFences{};
    struct StatsFrame {
        std::uint64_t frame = 0;
        int objects = 0;
        int submeshes = 0;
        int drawCalls = 0;
    };
    std::array<StatsFrame, kStatsRingSize> m_statsFrames{};
    std::uint64_t m_frameSerial = 0;
    std::uint64_t m_lastStatsSerial = 0;
    int m_statsWriteSlot = 0;
    int m_currentDrawCalls = 0;

    GLuint m_baseColorArray = 0;
    GLuint m_normalArray = 0;
    GLuint m_mrArray = 0;
    GLuint m_emissiveArray = 0;
    std::size_t m_instanceCapacity = 0;

    std::vector<GpuInstanceInput> m_frameInstances;
    std::vector<std::uint32_t> m_submeshCounts;
    std::vector<std::uint32_t> m_submeshShadowCounts;
    std::vector<std::uint32_t> m_shadowCursor;
    std::vector<DrawElementsIndirectCommand> m_cpuCmds;
    std::vector<DrawElementsIndirectCommand> m_cpuShadowCmds;
    std::vector<std::uint32_t> m_cpuShadowIndices;
    std::uint32_t m_frameShadowInstanceCount = 0U;

    std::array<glm::vec4, 6> m_frozenPlanes{};
    bool m_hasFrozenPlanes = false;
    bool m_hasFrozenCull = false;
    std::size_t m_frozenInstanceCount = 0;
    bool m_pass2Dispatched = false;
    bool m_needsRetest = false;
    bool m_statsDirty = false;
    bool m_ready = false;
    int m_frameObjectCount = 0;
    GpuDrivenStats m_stats{};
};
