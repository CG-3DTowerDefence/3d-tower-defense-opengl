#pragma once

#include "RenderTargets.h"
#include "Shader.h"
#include "ShadowMap.h"
#include "PbrSettings.h"

#include <memory>

struct RenderSettings {
    bool offscreen = true;
    bool aces = false;
    bool wireframe = false;
    float exposure = 1.0F;
    ShadowSettings shadows;
    PbrSettings pbr;
};

class RenderPipeline {
public:
    explicit RenderPipeline(const std::filesystem::path& shaderDir);
    ~RenderPipeline();
    RenderPipeline(const RenderPipeline&) = delete;
    RenderPipeline& operator=(const RenderPipeline&) = delete;

    void BeginScene(int width, int height, const RenderSettings& settings);
    void BeginTransparency();
    void Present(const RenderSettings& settings, const glm::mat4& projection,
                 float depthRange, bool previewDepth);
    void BeginOverlay();
    void EncodeDisplay();

    GLuint ColorTexture() const { return m_scene ? m_scene->color.Id() : 0; }
    GLuint DepthPreviewTexture() const { return m_preview ? m_preview->color.Id() : 0; }
    glm::ivec2 Size() const { return m_size; }

private:
    struct SceneTarget {
        SceneTarget(int width, int height, GLenum colorFormat);
        Texture2D color;
        Texture2D depth;
        Framebuffer framebuffer;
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
    std::unique_ptr<SceneTarget> m_scene;
    std::unique_ptr<PreviewTarget> m_preview;
    std::unique_ptr<SceneTarget> m_output;
    glm::ivec2 m_size{0};
    GLuint m_fullscreenVao = 0;
};
