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

struct RenderSettings {
    bool offscreen = true;
    bool aces = false;
    bool wireframe = false;
    float exposure = 1.0F;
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
    bool UsesHdr() const { return offscreen || path == RenderPath::DeferredPbr; }
};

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
    void DrawBloom(const BloomSettings& settings);
    void Present(const RenderSettings& settings, const glm::mat4& projection,
                 float depthRange, bool previewDepth, bool bloom);
    void BeginOverlay();
    void EncodeDisplay();
    void DrawTileHeatmap(float opacity) const;

    GLuint ColorTexture() const { return m_scene ? m_scene->color.Id() : 0; }
    GLuint DepthPreviewTexture() const { return m_preview ? m_preview->color.Id() : 0; }
    GLuint SsaoPreviewTexture(bool raw) const { return m_screenEffects.SsaoTexture(raw); }
    glm::ivec2 Size() const { return m_size; }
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
    Shader m_deferredShader;
    Shader m_tiledShader;
    Shader m_heatmapShader;
    TileLights m_tiles;
    ScreenEffects m_screenEffects;
    std::unique_ptr<SceneTarget> m_scene;
    std::unique_ptr<PreviewTarget> m_preview;
    std::unique_ptr<SceneTarget> m_output;
    std::unique_ptr<GBuffer> m_geometry;
    glm::ivec2 m_size{0};
    GLenum m_outputFormat = GL_RGBA8;
    GLuint m_fullscreenVao = 0;
};
