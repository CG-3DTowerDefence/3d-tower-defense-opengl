#pragma once

#include "IRenderModule.h"

#include "Shader.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <filesystem>

// Pure OpenGL 4.5 Core dual-channel (R = MinDepth for Hi-Z SSR, G = MaxDepth for GPU Occlusion Culling)
// Hierarchical-Z depth pyramid with conservative odd-dimension reduction and F1 preview thumbnail (Step 13B).
class HiZPyramid : public IRenderModule {
public:
    const char* Name() const override { return "HiZPyramid"; }
    void OnResize(glm::ivec2) override { Invalidate(); }
    void OnResetHistory() override { Invalidate(); }

    explicit HiZPyramid(const std::filesystem::path& shaderDir);
    ~HiZPyramid();

    HiZPyramid(const HiZPyramid&) = delete;
    HiZPyramid& operator=(const HiZPyramid&) = delete;

    // Rebuilds all mip levels from a read-only depth texture (GL_DEPTH_COMPONENT24/32F).
    // Safely no-ops if width <= 0 || height <= 0 || depthTexture == 0.
    void Build(GLuint depthTexture, int width, int height, GLuint retestStats = 0);

    // Renders a contrast-enhanced preview of the selected mip level into a 256x144 RGBA8 thumbnail for F1 panel.
    void UpdatePreview(int mipLevel);

    void Invalidate() { m_valid = false; }

    GLuint Texture() const { return m_pyramid; }
    GLuint PreviewTexture() const { return m_previewTex; }
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    int MipCount() const { return m_mipCount; }
    bool IsValid() const { return m_valid && m_pyramid != 0 && m_width > 0 && m_height > 0; }

private:
    void EnsureSize(int width, int height);
    void Release();

    Shader m_buildShader;
    Shader m_previewShader;
    GLuint m_pyramid = 0;
    GLuint m_previewTex = 0;
    int m_width = 0;
    int m_height = 0;
    int m_mipCount = 0;
    bool m_valid = false;
};
