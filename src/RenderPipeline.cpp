#include "RenderPipeline.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_inverse.hpp>

namespace {

glm::ivec2 ComputeRenderSize(int displayWidth, int displayHeight, const RenderSettings& settings) {
    if (displayWidth <= 0 || displayHeight <= 0) {
        return {0, 0};
    }
    float scale = 1.0F;
    if (settings.autoRenderScale) {
        const double pixels = static_cast<double>(displayWidth) * static_cast<double>(displayHeight);
        if (pixels > 1150000.0) {
            scale = std::clamp(static_cast<float>(std::sqrt(1000000.0 / pixels)), 0.50F, 1.0F);
        }
    } else {
        scale = std::clamp(settings.renderScale, 0.50F, 1.0F);
    }
    return {std::max(1, static_cast<int>(std::lround(displayWidth * scale))),
            std::max(1, static_cast<int>(std::lround(displayHeight * scale)))};
}

} // namespace

void ApplyQualityPreset(RenderSettings& settings, QualityPreset preset) {
    if (preset == QualityPreset::Custom) {
        return;
    }
    settings.offscreen = true;
    settings.wireframe = false;
    settings.gbufferView = 0;
    settings.tileHeatmap = false;
    settings.pbr.debugView = 0;
    settings.bloom.only = false;
    settings.ssao.view = SsaoView::Final;
    settings.water.viewDepth = false;
    settings.water.fluidDebugView = 0;
    settings.fxaa.showEdges = false;
    settings.ssr.viewOnly = false;
    settings.volumetric.viewOnly = false;
    settings.dof.viewCoC = false;

    if (preset == QualityPreset::Legacy) {
        settings.path = RenderPath::Legacy;
        settings.aces = false;
        settings.autoRenderScale = false;
        settings.renderScale = 1.0F;
        settings.shadows.enabled = true;
        settings.shadows.cascaded = false;
        settings.shadows.resolution = 1024;
        settings.shadows.pcfMode = 1;
        settings.shadows.tieredFilter = false;
        settings.bloom.enabled = false;
        settings.ssao.enabled = false;
        settings.water.mode = WaterMode::Legacy;
        settings.particles.mode = ParticleMode::CpuLegacy;
        settings.particles.count = ParticleSettings::kMinCount;
        settings.fxaa.enabled = false;
        settings.ssr.opaqueEnabled = false;
        settings.ssr.waterEnabled = false;
        settings.volumetric.enabled = false;
        settings.spotShadows.enabled = false;
        settings.dof.enabled = false;
        return;
    }

    settings.path = RenderPath::DeferredPbr;
    settings.deferredMode = DeferredMode::Tiled;
    settings.aces = true;
    settings.pbr.diffuse = true;
    settings.pbr.specular = true;
    settings.pbr.skybox = true;
    settings.shadows.enabled = true;
    settings.shadows.cascaded = true;
    settings.shadows.pcfMode = 3;
    settings.shadows.cascades.stabilize = true;
    settings.shadows.cascades.blend = true;
    settings.ssao.enabled = true;
    settings.bloom.enabled = true;
    settings.water.mode = WaterMode::ShallowWaterTess;
    settings.particles.mode = ParticleMode::GpuCompute;
    settings.particles.count = 3072;
    settings.fxaa.enabled = true;
    settings.ssr.opaqueEnabled = true;
    settings.ssr.waterEnabled = true;
    settings.volumetric.enabled = true;
    settings.spotShadows.enabled = true;
    settings.spotShadows.volumetricShadows = true;
    settings.dof.enabled = true;
    settings.dof.mode = DofMode::AutoFocusTower;

    if (preset == QualityPreset::HighPerformance) {
        settings.autoRenderScale = true;
        settings.renderScale = 1.0F;
        settings.shadows.resolution = 1024;
        settings.shadows.tieredFilter = true;
        settings.shadows.pcssMaxCascade = 0;
        settings.ssao.sampleCount = 16;
        settings.ssao.fastUpsample = true;
        settings.ssr.maxSteps = 32;
        settings.volumetric.steps = 24;
        settings.dof.sampleCount = 16;
    } else {
        settings.autoRenderScale = false;
        settings.renderScale = 1.0F;
        settings.shadows.resolution = 2048;
        settings.shadows.tieredFilter = false;
        settings.shadows.pcssMaxCascade = 3;
        settings.ssao.sampleCount = 24;
        settings.ssao.fastUpsample = false;
        settings.ssr.maxSteps = 64;
        settings.volumetric.steps = 48;
        settings.dof.sampleCount = 28;
    }
}

QualityPreset DetectQualityPreset(const RenderSettings& settings) {
    if (settings.path == RenderPath::Legacy &&
        !settings.aces &&
        !settings.shadows.cascaded &&
        !settings.bloom.enabled &&
        !settings.ssao.enabled &&
        !settings.fxaa.enabled &&
        settings.water.mode == WaterMode::Legacy &&
        settings.particles.mode == ParticleMode::CpuLegacy) {
        return QualityPreset::Legacy;
    }
    const bool commonDeferred =
        settings.path == RenderPath::DeferredPbr &&
        settings.deferredMode == DeferredMode::Tiled &&
        settings.aces &&
        settings.pbr.diffuse &&
        settings.pbr.specular &&
        settings.shadows.enabled &&
        settings.shadows.cascaded &&
        settings.shadows.pcfMode == 3 &&
        settings.ssao.enabled &&
        settings.bloom.enabled &&
        settings.fxaa.enabled &&
        settings.water.mode == WaterMode::ShallowWaterTess &&
        settings.particles.mode == ParticleMode::GpuCompute &&
        settings.particles.count == 3072;
    if (commonDeferred) {
        if (settings.shadows.resolution == 1024 &&
            settings.shadows.tieredFilter &&
            settings.shadows.pcssMaxCascade == 0 &&
            settings.autoRenderScale) {
            return QualityPreset::HighPerformance;
        }
        if (settings.shadows.resolution == 2048 &&
            !settings.shadows.tieredFilter &&
            !settings.autoRenderScale &&
            std::abs(settings.renderScale - 1.0F) < 0.01F) {
            return QualityPreset::ShowcaseUltra;
        }
    }
    return QualityPreset::Custom;
}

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
      m_fxaaShader(shaderDir / "fullscreen.vert", shaderDir / "fxaa.frag"),
      m_ssrShader(shaderDir / "fullscreen.vert", shaderDir / "ssr_opaque.frag"),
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
    m_displaySize = {width, height};
    const glm::ivec2 renderSize = ComputeRenderSize(width, height, settings);
    if (m_size != renderSize) {
        m_scene.reset();
        m_preview.reset();
        m_ldr.reset();
        m_fxaaOut.reset();
        m_geometry.reset();
        m_output.reset();
        m_colorCopy.reset();
        m_depthCopy.reset();
        m_size = renderSize;
        m_screenEffects.Resize(m_size);
    }
    // Preserve soft glow tails through the final sRGB encode. The ordinary
    // presentation keeps its existing 8-bit linear target for exact A/B comparisons.
    const GLenum outputFormat = bloom ? GL_RGBA16F : GL_RGBA8;
    if (!m_output || m_outputFormat != outputFormat) {
        m_output = std::make_unique<SceneTarget>(m_size.x, m_size.y, outputFormat);
        m_outputFormat = outputFormat;
    }
    if (settings.UsesHdr() && !m_scene) {
        m_scene = std::make_unique<SceneTarget>(m_size.x, m_size.y, GL_RGBA16F);
    }
    if (settings.path == RenderPath::DeferredPbr) {
        if (!m_geometry) {
            m_geometry = std::make_unique<GBuffer>(m_size.x, m_size.y);
            m_scene->colorOnly = std::make_unique<Framebuffer>(m_scene->color);
        }
        m_geometry->Begin(settings.wireframe);
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, settings.UsesHdr() ? m_scene->framebuffer.Id() : m_output->framebuffer.Id());
    glViewport(0, 0, m_size.x, m_size.y);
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
        shader.SetInt("uFastSsaoUpsample", ssao->fastUpsample);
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

void RenderPipeline::DrawVolumetric(const glm::mat4& viewProjection, const glm::mat4& projection,
                                    const glm::vec3& eye, int lightCount, float time, glm::vec2 windDir,
                                    float envDensityScale, bool darknessMode, GLuint sceneDepthCopy,
                                    const VolumetricSettings& settings,
                                    const SpotShadowAtlas* spotShadows, const SpotShadowSettings& spotSettings) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || sceneDepthCopy == 0) {
        return;
    }
    if (!m_scene->colorOnly) {
        m_scene->colorOnly = std::make_unique<Framebuffer>(m_scene->color);
    }
    m_screenEffects.DrawVolumetric(m_fullscreenVao, m_scene->colorOnly->Id(), sceneDepthCopy,
                                   viewProjection, projection, eye, lightCount, time, windDir,
                                   envDensityScale, darknessMode, settings, spotShadows, spotSettings);
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glViewport(0, 0, m_size.x, m_size.y);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void RenderPipeline::DrawDof(const glm::mat4& projection, float focusDistance, float intensity,
                             GLuint sceneDepthCopy, const DofSettings& settings) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || sceneDepthCopy == 0) {
        return;
    }
    if (!m_scene->colorOnly) {
        m_scene->colorOnly = std::make_unique<Framebuffer>(m_scene->color);
    }
    // Copy linear HDR scene color to read-only texture so DoF never creates an FBO feedback loop.
    const GLuint hdrColorCopy = CopySceneColor(false);
    m_screenEffects.DrawDof(m_fullscreenVao, m_scene->colorOnly->Id(), hdrColorCopy, sceneDepthCopy,
                            projection, focusDistance, intensity, settings);
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glViewport(0, 0, m_size.x, m_size.y);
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

GLuint RenderPipeline::CopySceneColor(bool generateMipmaps) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene) {
        return 0;
    }
    if (!m_colorCopy) {
        const int maxDim = std::max(m_size.x, m_size.y);
        const int levels = std::min(5, 1 + static_cast<int>(std::floor(std::log2(maxDim))));
        m_colorCopy = std::make_unique<Texture2D>(m_size.x, m_size.y, GL_RGBA16F, GL_LINEAR, levels);
        glTextureParameteri(m_colorCopy->Id(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    glCopyImageSubData(m_scene->color.Id(), GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_colorCopy->Id(), GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_size.x, m_size.y, 1);
    if (generateMipmaps) {
        glGenerateTextureMipmap(m_colorCopy->Id());
    }
    return m_colorCopy->Id();
}

GLuint RenderPipeline::CopySceneDepth(bool usesHdr) {
    if (m_size.x <= 0 || m_size.y <= 0) {
        return 0;
    }
    const SceneTarget* source = usesHdr ? m_scene.get() : m_output.get();
    if (!source) {
        return 0;
    }
    if (!m_depthCopy) {
        m_depthCopy = std::make_unique<Texture2D>(m_size.x, m_size.y, GL_DEPTH_COMPONENT24, GL_NEAREST);
    }
    glCopyImageSubData(source->depth.Id(), GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_depthCopy->Id(), GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_size.x, m_size.y, 1);
    return m_depthCopy->Id();
}

void RenderPipeline::DrawOpaqueSsr(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye,
                                   const PbrSettings& pbr, const glm::vec3& envRadiance, const SsrSettings& ssr,
                                   GLuint sceneColorCopy, GLuint sceneDepthCopy) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || !m_scene->colorOnly || !m_geometry ||
        sceneColorCopy == 0 || sceneDepthCopy == 0) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->colorOnly->Id());
    glViewport(0, 0, m_size.x, m_size.y);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    m_ssrShader.Use();
    m_ssrShader.SetMat4("uSsrProjection", projection);
    glUniform2f(glGetUniformLocation(m_ssrShader.Id(), "uSsrProjZ"), projection[2][2], projection[3][2]);
    m_ssrShader.SetInt("uSsrMaxSteps", ssr.maxSteps);
    m_ssrShader.SetFloat("uSsrMaxDistance", ssr.maxDistance);
    m_ssrShader.SetFloat("uSsrThickness", ssr.thickness);
    m_ssrShader.SetMat4("uInvProj", glm::inverse(projection));
    m_ssrShader.SetMat4("uView", view);
    m_ssrShader.SetMat4("uInvView", glm::inverse(view));
    m_ssrShader.SetVec3("uEye", eye);
    m_ssrShader.SetVec3("uEnvironmentRadiance", envRadiance);
    m_ssrShader.SetInt("uIblSpecular", pbr.specular);
    m_ssrShader.SetFloat("uSsrMaxRoughness", ssr.maxRoughness);
    m_ssrShader.SetFloat("uSsrIntensity", ssr.intensity);
    m_ssrShader.SetInt("uSsrViewOnly", ssr.viewOnly);

    m_geometry->BindSamples();
    glBindTextureUnit(10, sceneColorCopy);
    glBindTextureUnit(15, sceneDepthCopy);
    DrawTriangle();
    glBindTextureUnit(10, 0);
    glBindTextureUnit(15, 0);
    m_geometry->UnbindSamples();

    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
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

void RenderPipeline::EncodeDisplay(bool toIntermediate) {
    if (m_size.x <= 0 || m_size.y <= 0 || m_displaySize.x <= 0 || m_displaySize.y <= 0) {
        return;
    }
    const bool scaled = m_size != m_displaySize;
    const bool useLdr = toIntermediate || scaled;
    if (useLdr) {
        if (!m_ldr || m_ldr->size != m_size) {
            m_ldr = std::make_unique<PreviewTarget>(m_size);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_ldr->framebuffer.Id());
        glViewport(0, 0, m_size.x, m_size.y);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, m_displaySize.x, m_displaySize.y);
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    m_displayShader.Use();
    glBindTextureUnit(0, m_output->color.Id());
    DrawTriangle();
    glBindTextureUnit(0, 0);

    if (!toIntermediate && scaled) {
        glBlitNamedFramebuffer(m_ldr->framebuffer.Id(), 0,
                               0, 0, m_size.x, m_size.y,
                               0, 0, m_displaySize.x, m_displaySize.y,
                               GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, m_displaySize.x, m_displaySize.y);
    }

    // HUD and ImGui palettes already use display-space RGB.
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void RenderPipeline::DrawFxaa(const FxaaSettings& settings) const {
    if (m_size.x <= 0 || m_size.y <= 0 || m_displaySize.x <= 0 || m_displaySize.y <= 0 || !m_ldr) {
        return;
    }
    const bool scaled = m_size != m_displaySize;
    if (scaled) {
        if (!m_fxaaOut || m_fxaaOut->size != m_size) {
            const_cast<std::unique_ptr<PreviewTarget>&>(m_fxaaOut) = std::make_unique<PreviewTarget>(m_size);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_fxaaOut->framebuffer.Id());
        glViewport(0, 0, m_size.x, m_size.y);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, m_displaySize.x, m_displaySize.y);
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    m_fxaaShader.Use();
    m_fxaaShader.SetFloat("uContrastThreshold", settings.contrastThreshold);
    m_fxaaShader.SetFloat("uRelativeThreshold", settings.relativeThreshold);
    m_fxaaShader.SetFloat("uSubpixelBlending", settings.subpixelBlending);
    m_fxaaShader.SetInt("uShowEdges", settings.showEdges);
    glBindTextureUnit(0, m_ldr->color.Id());
    DrawTriangle();
    glBindTextureUnit(0, 0);
    if (scaled) {
        glBlitNamedFramebuffer(m_fxaaOut->framebuffer.Id(), 0,
                               0, 0, m_size.x, m_size.y,
                               0, 0, m_displaySize.x, m_displaySize.y,
                               GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, m_displaySize.x, m_displaySize.y);
    }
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
    const float sx = m_displaySize.x > 0 ? static_cast<float>(m_size.x) / static_cast<float>(m_displaySize.x) : 1.0F;
    const float sy = m_displaySize.y > 0 ? static_cast<float>(m_size.y) / static_cast<float>(m_displaySize.y) : 1.0F;
    glUniform2f(glGetUniformLocation(m_heatmapShader.Id(), "uPixelScale"), sx, sy);
    DrawTriangle();
    glDisable(GL_BLEND);
}
