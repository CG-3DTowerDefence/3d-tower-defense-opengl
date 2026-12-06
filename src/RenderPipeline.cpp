#include "RenderPipeline.h"

#include <algorithm>

RenderPipeline::SceneTarget::SceneTarget(int width, int height, GLenum colorFormat)
    : color(width, height, colorFormat, GL_LINEAR),
      depth(width, height, GL_DEPTH_COMPONENT24, GL_NEAREST),
      framebuffer(color, &depth) {}

RenderPipeline::PreviewTarget::PreviewTarget(glm::ivec2 extent)
    : size(extent), color(size.x, size.y, GL_RGBA8, GL_LINEAR), framebuffer(color) {}

RenderPipeline::RenderPipeline(const std::filesystem::path& shaderDir)
    : m_present(shaderDir / "fullscreen.vert", shaderDir / "present.frag"),
      m_previewShader(shaderDir / "fullscreen.vert", shaderDir / "depth_preview.frag"),
      m_displayShader(shaderDir / "fullscreen.vert", shaderDir / "display_encode.frag") {
    glCreateVertexArrays(1, &m_fullscreenVao);
}

RenderPipeline::~RenderPipeline() {
    glDeleteVertexArrays(1, &m_fullscreenVao);
}

void RenderPipeline::BeginScene(int width, int height, const RenderSettings& settings) {
    if (m_size != glm::ivec2{width, height}) {
        m_scene.reset();
        m_preview.reset();
        m_output = std::make_unique<SceneTarget>(width, height, GL_RGBA8);
        m_size = {width, height};
    }
    if (settings.offscreen && !m_scene) {
        m_scene = std::make_unique<SceneTarget>(width, height, GL_RGBA16F);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, settings.offscreen ? m_scene->framebuffer.Id() : m_output->framebuffer.Id());
    glViewport(0, 0, width, height);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, settings.wireframe ? GL_LINE : GL_FILL);
}

void RenderPipeline::BeginTransparency() {
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void RenderPipeline::DrawTriangle() const {
    glBindVertexArray(m_fullscreenVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

void RenderPipeline::UpdateDepthPreview(const glm::mat4& projection, float depthRange) {
    const int width = std::min(m_size.x, 448);
    const glm::ivec2 size{width, std::max(1, static_cast<int>(width *
                      (static_cast<double>(m_size.y) / m_size.x)))};
    if (!m_preview || m_preview->size != size) {
        m_preview = std::make_unique<PreviewTarget>(size);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_preview->framebuffer.Id());
    glViewport(0, 0, size.x, size.y);
    glDisable(GL_DEPTH_TEST);
    m_previewShader.Use();
    m_previewShader.SetVec3("uProjectionAndRange", {projection[2][2], projection[3][2], depthRange});
    glBindTextureUnit(0, m_scene->depth.Id());
    DrawTriangle();
}

void RenderPipeline::Present(const RenderSettings& settings, const glm::mat4& projection,
                             float depthRange, bool previewDepth) {
    if (!settings.offscreen) {
        return;
    }
    glDisable(GL_BLEND);
    if (previewDepth) {
        UpdateDepthPreview(projection, depthRange);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_output->framebuffer.Id());
    glViewport(0, 0, m_size.x, m_size.y);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    m_present.Use();
    m_present.SetInt("uAces", settings.aces);
    m_present.SetFloat("uExposure", settings.exposure);
    glBindTextureUnit(0, m_scene->color.Id());
    glBindTextureUnit(1, m_scene->depth.Id());
    DrawTriangle();
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
}

void RenderPipeline::BeginOverlay() {
    glDepthFunc(GL_LEQUAL);
    BeginTransparency();
}

void RenderPipeline::EncodeDisplay() {
    // Present once to the window. A separate linear target avoids sampling or
    // copying from the driver's swap-chain back buffer.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    m_displayShader.Use();
    glBindTextureUnit(0, m_output->color.Id());
    DrawTriangle();
    glBindTextureUnit(0, 0);

    // HUD and ImGui palettes already use display-space RGB.
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}
