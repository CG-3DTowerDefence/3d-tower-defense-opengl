#pragma once

#include "IRenderModule.h"
#include "MapGrid.h"
#include "RenderTargets.h"
#include "Shader.h"
#include "ShadowProjection.h"

#include <memory>

struct ShadowSettings {
    bool enabled = true;
    bool cascaded = true;
    int resolution = 2048;
    float azimuth = 125.54F;
    float elevation = 49.30F;
    float bias = 0.00035F;
    float slopeBias = 0.0012F;
    int pcfMode = 1;
    bool tieredFilter = false;
    int pcssMaxCascade = 1; // 0: Layer 0 Only, 1: Layer 0-1, 3: All 4 Layers
    float pcfRadius = 1.25F;
    float worldPcfRadius = 0.014F;
    float lightSize = 0.12F;
    float maxFilterRadius = 0.55F;
    CascadeSettings cascades;
};

class ShadowMap : public IRenderModule {
public:
    static constexpr int kResolution = 2048;

    ShadowMap(const std::filesystem::path& shaderDir, const MapGrid& grid);
    ~ShadowMap() override;
    const char* Name() const override { return "ShadowMap"; }
    void OnLevelRebuilt(const Game& game) override;
    void SetBounds(const MapGrid& grid);
    void SetLight(const ShadowSettings& settings, const glm::mat4& view, const glm::mat4& projection);
    void Begin() const;
    int PassCount() const { return m_cascaded ? kCascadeCount : 1; }
    int Resolution() const { return m_resolution; }
    void BeginLayer(int layer) const;
    void End() const;
    void ConfigureLighting(const Shader& shader, const ShadowSettings& settings) const;
    const Shader& StaticShader() const { return m_staticShader; }
    const Shader& SkinnedShader() const { return m_skinnedShader; }
    GLuint DepthTexture() const { return m_targets ? m_targets->depth.Id() : 0; }
    GLuint CascadePreview(int layer) const { return m_layerViews[layer]; }
    const glm::vec4& CascadeSplits() const { return m_layout.splits; }
    const glm::mat4& LayerMatrix(int layer) const {
        return m_cascaded ? m_layout.cascades[static_cast<std::size_t>(layer)].matrix : m_layout.single.matrix;
    }
    glm::vec3 LightDirection() const { return m_lightDirection; }

private:
    struct Targets {
        explicit Targets(int resolution);
        Texture2D depth;
        Framebuffer framebuffer;
        Texture2DArray cascadeDepth;
        Framebuffer cascadeFramebuffer;
    };
    void EnsureResolution(int resolution);

    std::unique_ptr<Targets> m_targets;
    int m_resolution = 0;
    Shader m_staticShader;
    Shader m_skinnedShader;
    glm::vec3 m_min;
    glm::vec3 m_max;
    glm::vec3 m_lightDirection{0.0F};
    glm::mat4 m_view{1.0F};
    ShadowLayout m_layout;
    std::array<GLuint, kCascadeCount> m_layerViews{};
    bool m_cascaded = false;
};
