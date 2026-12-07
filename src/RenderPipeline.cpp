#include "RenderPipeline.h"

#include <algorithm>
#include <glm/gtc/matrix_inverse.hpp>

RenderPipeline::SceneTarget::SceneTarget(int width, int height, GLenum colorFormat)
    : color(width, height, colorFormat, GL_LINEAR),
      depth(width, height, GL_DEPTH_COMPONENT24, GL_NEAREST),
      framebuffer(color, &depth) {}

RenderPipeline::PreviewTarget::PreviewTarget(glm::ivec2 extent)
    : size(extent), color(size.x, size.y, GL_RGBA8, GL_LINEAR), framebuffer(color) {}

RenderPipeline::RenderPipeline(const std::filesystem::path& shaderDir)
    : m_present(shaderDir / "fullscreen.vert", shaderDir / "present.frag"),
      m_previewShader(shaderDir / "fullscreen.vert", shaderDir / "depth_preview.frag"),
      m_displayShader(shaderDir / "fullscreen.vert", shaderDir / "display_encode.frag"),
      m_deferredShader(shaderDir / "fullscreen.vert", shaderDir / "deferred_light.frag"),
      m_tiledShader(shaderDir / "fullscreen.vert", shaderDir / "deferred_light.frag",
                    "#define TD_TILED_DEFERRED\n"),
      m_heatmapShader(shaderDir / "fullscreen.vert", shaderDir / "tile_heatmap.frag"),
      m_tiles(shaderDir),
      m_screenEffects(shaderDir) {
    glCreateVertexArrays(1, &m_fullscreenVao);
}

RenderPipeline::~RenderPipeline() {
    glDeleteVertexArrays(1, &m_fullscreenVao);
}

void RenderPipeline::BeginScene(int width, int height, const RenderSettings& settings, bool bloom) {
    if (width <= 0 || height <= 0) {
        return;
    }
    if (m_size != glm::ivec2{width, height}) {
        m_scene.reset();
        m_preview.reset();
        m_geometry.reset();
        m_output.reset();
        m_size = {width, height};
        m_screenEffects.Resize(m_size);
    }
    // Preserve soft glow tails through the final sRGB encode. The ordinary
    // presentation keeps its existing 8-bit linear target for exact A/B comparisons.
    const GLenum outputFormat = bloom ? GL_RGBA16F : GL_RGBA8;
    if (!m_output || m_outputFormat != outputFormat) {
        m_output = std::make_unique<SceneTarget>(width, height, outputFormat);
        m_outputFormat = outputFormat;
    }
    if (settings.UsesHdr() && !m_scene) {
        m_scene = std::make_unique<SceneTarget>(width, height, GL_RGBA16F);
    }
    if (settings.path == RenderPath::DeferredPbr) {
        if (!m_geometry) {
            m_geometry = std::make_unique<GBuffer>(width, height);
            m_scene->colorOnly = std::make_unique<Framebuffer>(m_scene->color);
        }
        m_geometry->Begin(settings.wireframe);
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, settings.UsesHdr() ? m_scene->framebuffer.Id() : m_output->framebuffer.Id());
    glViewport(0, 0, width, height);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, settings.wireframe ? GL_LINE : GL_FILL);
}

void RenderPipeline::CullScene(const glm::mat4& view, const glm::mat4& projection, int lightCount) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->colorOnly->Id());
    m_tiles.Cull(m_geometry->DepthTexture(), m_size, view, projection, lightCount);
}

void RenderPipeline::DrawSsao(const glm::mat4& view, const glm::mat4& projection, const SsaoSettings& settings) {
    m_screenEffects.DrawSsao(m_fullscreenVao, *m_geometry, view, projection, settings);
}

void RenderPipeline::ResolveScene(const glm::mat4& viewProjection, const glm::mat4& projection, float depthRange,
                                  bool tiled, const SsaoSettings* ssao) {
    Resolve(*m_geometry, *m_scene->colorOnly, m_scene->framebuffer, viewProjection,
            {projection[2][2], projection[3][2], depthRange}, tiled, ssao);
}

void RenderPipeline::Resolve(const GBuffer& geometry, const Framebuffer& colorOnly, const Framebuffer& withDepth,
                             const glm::mat4& viewProjection, glm::vec3 projectionAndRange, bool tiled,
                             const SsaoSettings* ssao) const {
    glBindFramebuffer(GL_FRAMEBUFFER, colorOnly.Id());
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glClear(GL_COLOR_BUFFER_BIT);
    const auto& shader = DeferredShader(tiled);
    shader.Use();
    shader.SetMat4("uInvViewProj", glm::inverse(viewProjection));
    shader.SetVec3("uProjectionAndRange", projectionAndRange);
    shader.SetInt("uSsaoMode", ssao ? 1 + static_cast<int>(ssao->view) : 0);
    if (ssao) {
        shader.SetFloat("uSsaoRadius", ssao->radius);
        shader.SetFloat("uSsaoPower", ssao->power);
        glBindTextureUnit(11, m_screenEffects.SsaoTexture(ssao->view == SsaoView::Raw));
    }
    if (tiled) {
        shader.SetInt("uTileColumns", m_tiles.Grid().x);
    }
    geometry.BindSamples();
    DrawTriangle();

    // The depth texture was sampled only while the draw FBO held HDR color.
    geometry.UnbindSamples();
    if (ssao) {
        glBindTextureUnit(11, 0);
    }
    geometry.TransferDepth(withDepth);
    glBindFramebuffer(GL_FRAMEBUFFER, withDepth.Id());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void RenderPipeline::DrawBloom(const BloomSettings& settings) {
    m_screenEffects.DrawBloom(m_fullscreenVao, m_scene->color.Id(), settings);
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
                             float depthRange, bool previewDepth, bool bloom) {
    if (!settings.UsesHdr()) {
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
    m_present.SetFloat("uBloomIntensity", bloom ? settings.bloom.intensity : 0.0F);
    m_present.SetInt("uBloomOnly", bloom && settings.bloom.only);
    glBindTextureUnit(0, m_scene->color.Id());
    glBindTextureUnit(1, m_scene->depth.Id());
    if (bloom) {
        glBindTextureUnit(12, m_screenEffects.BloomTexture());
    }
    DrawTriangle();
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    if (bloom) {
        glBindTextureUnit(12, 0);
    }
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

void RenderPipeline::DrawTileHeatmap(float opacity) const {
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    m_heatmapShader.Use();
    m_heatmapShader.SetInt("uTileColumns", m_tiles.Grid().x);
    m_heatmapShader.SetFloat("uOpacity", opacity);
    DrawTriangle();
    glDisable(GL_BLEND);
}
