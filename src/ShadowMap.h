#pragma once

#include "MapGrid.h"
#include "RenderTargets.h"
#include "Shader.h"
#include "ShadowProjection.h"

struct ShadowSettings {
    bool enabled = true;
    bool cascaded = true;
    float azimuth = 125.54F;
    float elevation = 49.30F;
    float bias = 0.00035F;
    float slopeBias = 0.0012F;
    int pcfMode = 1;
    float pcfRadius = 1.25F;
    float worldPcfRadius = 0.014F;
    float lightSize = 0.12F;
    float maxFilterRadius = 0.55F;
    CascadeSettings cascades;
};

class ShadowMap {
public:
    static constexpr int kResolution = 2048;

    ShadowMap(const std::filesystem::path& shaderDir, const MapGrid& grid);
    ~ShadowMap();
    void SetLight(const ShadowSettings& settings, const glm::mat4& view, const glm::mat4& projection);
    void Begin() const;
    int PassCount() const { return m_cascaded ? kCascadeCount : 1; }
    void BeginLayer(int layer) const;
    void End() const;
    void ConfigureLighting(const Shader& shader, const ShadowSettings& settings) const;
    const Shader& StaticShader() const { return m_staticShader; }
    const Shader& SkinnedShader() const { return m_skinnedShader; }
    GLuint DepthTexture() const { return m_depth.Id(); }
    GLuint CascadePreview(int layer) const { return m_layerViews[layer]; }
    const glm::vec4& CascadeSplits() const { return m_layout.splits; }
    glm::vec3 LightDirection() const { return m_lightDirection; }

private:
    Texture2D m_depth;
    Framebuffer m_framebuffer;
    Texture2DArray m_cascadeDepth;
    Framebuffer m_cascadeFramebuffer;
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
