#pragma once

#include "DynamicLights.h"
#include "IRenderModule.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <glm/glm.hpp>

#include <array>

struct SpotShadowSettings {
    bool enabled = false;
    bool volumetricShadows = true;
    float bias = 0.0022F;
};

// 2048x2048 4x4 (16 x 512x512) depth atlas for dynamic spotlight shadows
// sampled in both direct PBR lighting and volumetric light raymarching.
class SpotShadowAtlas : public IRenderModule {
public:
    static constexpr int kAtlasSize = 2048;
    static constexpr int kGridSize = 4;
    static constexpr int kSlotSize = kAtlasSize / kGridSize;
    static constexpr int kMaxSlots = kGridSize * kGridSize;

    explicit SpotShadowAtlas(const std::filesystem::path& shaderDir);
    const char* Name() const override { return "SpotShadowAtlas"; }
    void OnLevelRebuilt(const Game&) override;

    SpotShadowAtlas(const SpotShadowAtlas&) = delete;
    SpotShadowAtlas& operator=(const SpotShadowAtlas&) = delete;

    // Assigns up to 16 shadow slots to active spotlights, updates their coneType.z
    // slot index in DynamicLights, and uploads the companion SSBO (binding = 4).
    void PrepareSlots(DynamicLights& lights, const SpotShadowSettings& settings);

    void BeginPass() const;
    void BeginSlot(int slot) const;
    void EndPass() const;

    void BindForSampling(const Shader& shader, GLuint textureUnit,
                         const SpotShadowSettings& settings) const;

    int ActiveSlotCount() const { return m_activeSlots; }
    const glm::mat4& SlotViewProj(int slot) const { return m_entries[static_cast<std::size_t>(slot)].viewProj; }
    GLuint UpdatePreview() const;

private:
    struct alignas(16) SpotShadowEntry {
        glm::mat4 viewProj{1.0F};
        glm::vec4 uvRect{0.0F, 0.0F, 1.0F, 1.0F}; // uMin, vMin, uMax, vMax (half-texel inset)
    };
    static_assert(sizeof(SpotShadowEntry) == 80);

    Texture2D m_depth;
    Framebuffer m_framebuffer;
    static constexpr int kPreviewSize = 256;
    Texture2D m_preview{kPreviewSize, kPreviewSize, GL_RGBA8, GL_LINEAR};
    Shader m_previewShader;
    RingSsbo m_ssbo;
    std::array<SpotShadowEntry, kMaxSlots> m_entries{};
    int m_activeSlots = 0;
};
