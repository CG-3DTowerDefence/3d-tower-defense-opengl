#include "RenderPipeline.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <string>
#include <string_view>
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

bool IsDiscreteGpuRenderer(std::string_view renderer) {
    if (renderer.empty()) {
        return false;
    }
    std::string lower;
    lower.reserve(renderer.size());
    for (unsigned char ch : renderer) {
        lower.push_back(static_cast<char>(std::tolower(ch)));
    }
    const auto has = [&](std::string_view needle) {
        return lower.find(needle) != std::string::npos;
    };
    // Explicitly classify common integrated GPUs & software rasterizers as non-discrete.
    if (has("610m") || has("660m") || has("680m") || has("740m") || has("760m") || has("780m") ||
        has("880m") || has("890m") || has("intel(r) uhd") || has("intel uhd") ||
        has("intel(r) iris") || has("intel iris") || has("intel(r) hd") || has("intel hd") ||
        has("vega") || has("microsoft basic") || has("llvmpipe") || has("swiftshader") ||
        has("virgl") || has("radeon(tm) graphics")) {
        return false;
    }
    return has("nvidia") || has("rtx") || has("gtx") || has("geforce") || has("quadro") ||
           has("radeon rx") || has("radeon pro") || has("arc a") || has("arc b") || has("arc(tm)");
}

bool PreferNativeHighRenderScale() {
    if (glGetString == nullptr) {
        return false;
    }
    const auto* raw = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    return raw != nullptr && IsDiscreteGpuRenderer(raw);
}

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
    settings.ssgi.viewOnly = false;
    settings.vxgi.viewOnly = false;
    settings.clouds = {};
    settings.ltc = {};
    settings.combatVfx = {};
    settings.water.viewDepth = false;
    settings.water.fluidDebugView = 0;
    settings.fxaa.showEdges = false;
    settings.ssr.viewOnly = false;
    settings.volumetric.viewOnly = false;
    settings.dof.viewCoC = false;
    settings.vxgi.filter = preset == QualityPreset::Legacy ? VxgiFilter::Isotropic : VxgiFilter::Directional;
    settings.taa.viewRejection = false;
    settings.taa.temporalRejection = preset != QualityPreset::Legacy;
    settings.ssr.viewConfidence = false;
    settings.ssr.smoothConfidence = preset != QualityPreset::Legacy;
    settings.motionBlur.viewTileVelocity = false;
    settings.contactShadows.viewOnly = false;
    settings.decals.showBounds = false;
    settings.terrain.viewWetness = false;
    settings.gpuDriven.freezeCullFrustum = false;
    settings.ssss.debugView = 0;

    if (preset == QualityPreset::Legacy) {
        settings.path = RenderPath::Legacy;
        settings.aces = false;
        settings.atmosphere.mode = SkyMode::LegacyHdri;
        settings.atmosphere.dynamicIbl = false;
        settings.atmosphere.sunTransmittance = false;
        settings.gpuDriven.enabled = false;
        settings.gpuDriven.occlusionCulling = false;
        settings.autoRenderScale = false;
        settings.renderScale = 1.0F;
        settings.shadows.enabled = true;
        settings.shadows.cascaded = false;
        settings.shadows.resolution = 1024;
        settings.shadows.pcfMode = 1;
        settings.shadows.tieredFilter = false;
        settings.bloom.enabled = false;
        settings.ssao.enabled = false;
        settings.giMode = GiMode::Off;
        settings.pom.enabled = false;
        settings.terrain.enabled = false;
        settings.terrain.dynamicWetness = false;
        settings.contactShadows.enabled = false;
        settings.decals.enabled = false;
        settings.water.mode = WaterMode::Legacy;
        settings.particles.mode = ParticleMode::CpuLegacy;
        settings.particles.count = ParticleSettings::kMinCount;
        settings.particles.softParticles = false;
        settings.aaMode = AaMode::Off;
        settings.fxaa.enabled = false;
        settings.taa.viewVelocity = false;
        settings.motionBlur.enabled = false;
        settings.autoExposure.enabled = false;
        settings.colorGrading.lutEnabled = false;
        settings.colorGrading.vignetteIntensity = 0.0F;
        settings.ssr.opaqueEnabled = false;
        settings.ssr.waterEnabled = false;
        settings.volumetric.mode = VolumetricMode::Off;
        settings.spotShadows.enabled = false;
        settings.dof.enabled = false;
        settings.ssss.enabled = false;
        return;
    }

    settings.path = RenderPath::DeferredPbr;
    settings.deferredMode = DeferredMode::Tiled;
    settings.aces = true;
    settings.pbr.diffuse = true;
    settings.pbr.specular = true;
    settings.pbr.skybox = true;
    settings.atmosphere.mode = SkyMode::Hillaire2020;
    settings.atmosphere.dynamicIbl = true;
    settings.atmosphere.sunTransmittance = true;
    settings.gpuDriven.enabled = true;
    settings.gpuDriven.frustumCulling = true;
    settings.gpuDriven.occlusionCulling = true;
    settings.shadows.enabled = true;
    settings.shadows.cascaded = true;
    settings.shadows.pcfMode = 3;
    settings.shadows.cascades.stabilize = true;
    settings.shadows.cascades.blend = true;
    settings.ssao.enabled = true;
    settings.giMode = GiMode::Vxgi;
    settings.clouds.enabled = true;
    settings.ltc.enabled = true;
    settings.combatVfx = {true, true, true, 1.0F, 1.0F};
    settings.clouds.shadows = true;
    settings.clouds.steps = preset == QualityPreset::ShowcaseUltra ? 32 : 24;
    settings.pom.enabled = true;
    settings.pom.selfShadow = true;
    settings.terrain.enabled = true;
    settings.terrain.dynamicWetness = true;
    settings.contactShadows.enabled = true;
    settings.decals.enabled = true;
    settings.decals.resonance = true;
    settings.decals.frost = true;
    settings.decals.scorch = true;
    settings.bloom.enabled = true;
    settings.water.mode = WaterMode::ShallowWaterTess;
    settings.particles.mode = ParticleMode::GpuCompute;
    settings.particles.count = 3072;
    settings.particles.softParticles = true;
    settings.particles.softParticleFade = 0.25F;
    settings.aaMode = AaMode::Taa;
    settings.fxaa.enabled = false;
    settings.taa.viewVelocity = false;
    settings.motionBlur.enabled = true;
    settings.motionBlur.shutterStrength = 1.0F;
    settings.motionBlur.maxBlurPx = 24.0F;
    settings.autoExposure.enabled = true;
    settings.colorGrading.lutEnabled = true;
    settings.colorGrading.lutStrength = 0.65F;
    settings.colorGrading.vignetteIntensity = 0.15F;
    settings.ssr.opaqueEnabled = true;
    settings.ssr.waterEnabled = true;
    settings.volumetric.mode = VolumetricMode::Froxel3D;
    settings.volumetric.sunGodRays = true;
    settings.volumetric.spotShadowBeams = true;
    settings.volumetric.temporalReprojection = true;
    settings.volumetric.overrideEnvDensity = false;
    settings.spotShadows.enabled = true;
    settings.spotShadows.volumetricShadows = true;
    settings.dof.enabled = true;
    settings.dof.mode = DofMode::AutoFocusTower;
    settings.ssss.enabled = true;
    settings.portal.mode = PortalRenderMode::TruePerspective;
    settings.portal.obliqueClip = true;

    if (preset == QualityPreset::HighPerformance) {
        settings.ssgi.rays = 4;
        settings.ssgi.steps = 12;
        settings.pom.minLayers = 8;
        settings.pom.maxLayers = 12;
        settings.autoRenderScale = !PreferNativeHighRenderScale();
        settings.renderScale = 1.0F;
        settings.shadows.resolution = 1024;
        settings.shadows.tieredFilter = true;
        settings.shadows.pcssMaxCascade = 0;
        settings.ssao.sampleCount = 16;
        settings.ssao.fastUpsample = true;
        settings.ssr.hierarchySteps = 20;
        settings.dof.sampleCount = 16;
        settings.motionBlur.sampleCount = 7;
        settings.contactShadows.steps = 8;
    } else {
        settings.ssgi.rays = 8;
        settings.ssgi.steps = 16;
        settings.pom.minLayers = 12;
        settings.pom.maxLayers = 20;
        settings.autoRenderScale = false;
        settings.renderScale = 1.0F;
        settings.shadows.resolution = 2048;
        settings.shadows.tieredFilter = false;
        settings.shadows.pcssMaxCascade = 3;
        settings.ssao.sampleCount = 24;
        settings.ssao.fastUpsample = false;
        settings.ssr.hierarchySteps = 28;
        settings.dof.sampleCount = 28;
        settings.motionBlur.sampleCount = 13;
        settings.contactShadows.steps = 12;
    }
}

QualityPreset DetectQualityPreset(const RenderSettings& settings) {
    if (settings.path == RenderPath::Legacy &&
        !settings.aces &&
        settings.atmosphere.mode == SkyMode::LegacyHdri &&
        !settings.clouds.enabled && !settings.clouds.shadows &&
        !settings.ltc.enabled &&
        !settings.combatVfx.enabled && !settings.combatVfx.wboit && !settings.combatVfx.refraction &&
        !settings.gpuDriven.enabled &&
        !settings.shadows.cascaded &&
        !settings.bloom.enabled &&
        !settings.ssao.enabled && settings.giMode == GiMode::Off && !settings.pom.enabled &&
        !settings.terrain.enabled && !settings.terrain.dynamicWetness &&
        !settings.contactShadows.enabled && !settings.decals.enabled &&
        settings.aaMode == AaMode::Off &&
        !settings.motionBlur.enabled &&
        !settings.autoExposure.enabled &&
        !settings.colorGrading.lutEnabled &&
        !settings.ssss.enabled &&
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
        settings.atmosphere.mode == SkyMode::Hillaire2020 &&
        settings.atmosphere.dynamicIbl &&
        settings.clouds.enabled && settings.clouds.shadows &&
        settings.ltc.enabled &&
        settings.combatVfx.enabled && settings.combatVfx.wboit && settings.combatVfx.refraction &&
        settings.gpuDriven.enabled &&
        settings.gpuDriven.occlusionCulling &&
        settings.shadows.enabled &&
        settings.shadows.cascaded &&
        settings.shadows.pcfMode == 3 &&
        settings.ssao.enabled && settings.giMode == GiMode::Vxgi && settings.pom.enabled && settings.pom.selfShadow &&
        settings.terrain.enabled && settings.terrain.dynamicWetness &&
        settings.contactShadows.enabled && settings.decals.enabled &&
        settings.bloom.enabled &&
        settings.aaMode == AaMode::Taa &&
        settings.motionBlur.enabled &&
        settings.autoExposure.enabled &&
        settings.colorGrading.lutEnabled &&
        settings.ssss.enabled &&
        settings.portal.mode == PortalRenderMode::TruePerspective &&
        settings.water.mode == WaterMode::ShallowWaterTess &&
        settings.particles.mode == ParticleMode::GpuCompute &&
        settings.particles.count == 3072;
    if (commonDeferred) {
        const bool expectedHighAutoScale = !PreferNativeHighRenderScale();
        if (settings.shadows.resolution == 1024 &&
            settings.shadows.tieredFilter &&
            settings.shadows.pcssMaxCascade == 0 &&
            settings.autoRenderScale == expectedHighAutoScale &&
            (expectedHighAutoScale || std::abs(settings.renderScale - 1.0F) < 0.01F) &&
            settings.ssgi.rays == 4 && settings.pom.maxLayers == 12) {
            return QualityPreset::HighPerformance;
        }
        if (settings.shadows.resolution == 2048 &&
            !settings.shadows.tieredFilter &&
            !settings.autoRenderScale &&
            std::abs(settings.renderScale - 1.0F) < 0.01F && settings.ssgi.rays == 8 && settings.pom.maxLayers == 20) {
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

RenderPipeline::SsssTargets::SsssTargets(int width, int height)
    : diffuse(width, height, GL_RGBA16F, GL_NEAREST),
      specular(width, height, GL_RGBA16F, GL_NEAREST),
      temp(width, height, GL_RGBA16F, GL_NEAREST),
      splitFbo(std::array<GLuint, 2>{diffuse.Id(), specular.Id()}),
      horizFbo(temp) {}

RenderPipeline::RenderPipeline(const std::filesystem::path& shaderDir)
    : m_present(shaderDir / "fullscreen.vert", shaderDir / "present.frag"),
      m_previewShader(shaderDir / "fullscreen.vert", shaderDir / "depth_preview.frag"),
      m_displayShader(shaderDir / "fullscreen.vert", shaderDir / "display_encode.frag"),
      m_fxaaShader(shaderDir / "fullscreen.vert", shaderDir / "fxaa.frag"),
      m_ssrShader(shaderDir / "fullscreen.vert", shaderDir / "ssr_opaque.frag"),
      m_deferredShader(shaderDir / "fullscreen.vert", shaderDir / "deferred_light.frag"),
      m_tiledShader(shaderDir / "fullscreen.vert", shaderDir / "deferred_light.frag",
                    "#define TD_TILED_DEFERRED\n"),
      m_ssssShader(shaderDir / "fullscreen.vert", shaderDir / "ssss_blur.frag"),
      m_heatmapShader(shaderDir / "fullscreen.vert", shaderDir / "tile_heatmap.frag"),
      m_tiles(shaderDir),
      m_screenEffects(shaderDir) {
    glCreateVertexArrays(1, &m_fullscreenVao);
}

RenderPipeline::~RenderPipeline() {
    glDeleteVertexArrays(1, &m_fullscreenVao);
}

glm::ivec2 RenderPipeline::RenderSizeFor(glm::ivec2 framebuffer, const RenderSettings& settings) {
    return ComputeRenderSize(framebuffer.x, framebuffer.y, settings);
}

void RenderPipeline::OnResize(glm::ivec2 renderSize) {
    m_scene.reset();
    m_ssss.reset();
    m_preview.reset();
    m_ldr.reset();
    m_fxaaOut.reset();
    m_geometry.reset();
    m_output.reset();
    m_colorCopy.reset();
    m_depthCopy.reset();
    m_reactiveMask.reset();
    m_size = renderSize;
    m_reactiveActive = false;
}

void RenderPipeline::BeginScene(int width, int height, const RenderSettings& settings, bool bloom) {
    if (width <= 0 || height <= 0) {
        return;
    }
    m_displaySize = {width, height};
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

GLuint RenderPipeline::CopyGBufferDepth() {
    if (!m_geometry || m_size.x <= 0 || m_size.y <= 0) {
        return 0;
    }
    if (!m_depthCopy) {
        m_depthCopy = std::make_unique<Texture2D>(m_size.x, m_size.y, GL_DEPTH_COMPONENT24, GL_NEAREST);
    }
    glCopyImageSubData(m_geometry->DepthTexture(), GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_depthCopy->Id(), GL_TEXTURE_2D, 0, 0, 0, 0,
                       m_size.x, m_size.y, 1);
    return m_depthCopy->Id();
}

void RenderPipeline::BeginDecalPass() const {
    if (m_geometry) {
        m_geometry->BeginDecals();
    }
}

void RenderPipeline::EndDecalPass() const {
    if (m_geometry) {
        m_geometry->EndDecals();
    }
}

void RenderPipeline::CullScene(const glm::mat4& view, const glm::mat4& projection,
                               int lightCount, bool collectHistogram) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->colorOnly->Id());
    m_tiles.Cull(m_geometry->DepthTexture(), m_size, view, projection, lightCount, collectHistogram);
}

void RenderPipeline::DrawSsao(const glm::mat4& view, const glm::mat4& projection, const SsaoSettings& settings) {
    m_screenEffects.DrawSsao(m_fullscreenVao, *m_geometry, view, projection, settings);
}

void RenderPipeline::ResolveScene(const glm::mat4& view, const glm::mat4& viewProjection,
                                  const glm::mat4& projection, float depthRange,
                                  bool tiled, const SsaoSettings* ssao,
                                  const ContactShadowSettings* contact, bool splitSpecular) {
    const Framebuffer* splitTarget = nullptr;
    if (splitSpecular && m_size.x > 0 && m_size.y > 0) {
        if (!m_ssss) {
            m_ssss = std::make_unique<SsssTargets>(m_size.x, m_size.y);
        }
        splitTarget = &m_ssss->splitFbo;
    }
    Resolve(*m_geometry, *m_scene->colorOnly, m_scene->framebuffer, view, viewProjection, projection,
            {projection[2][2], projection[3][2], depthRange}, tiled, ssao, contact,
            splitTarget != nullptr, splitTarget);
}

void RenderPipeline::Resolve(const GBuffer& geometry, const Framebuffer& colorOnly, const Framebuffer& withDepth,
                             const glm::mat4& view, const glm::mat4& viewProjection, const glm::mat4& projection,
                             glm::vec3 projectionAndRange, bool tiled,
                             const SsaoSettings* ssao,
                             const ContactShadowSettings* contact,
                             bool splitSpecular, const Framebuffer* splitTarget) const {
    const bool useSplit = splitSpecular && splitTarget != nullptr;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (useSplit) {
        // Keep the scene clear color intact for sky pixels discarded by both DeferredLight and SsssPass.
        glBindFramebuffer(GL_FRAMEBUFFER, colorOnly.Id());
        glClear(GL_COLOR_BUFFER_BIT);
        glBindFramebuffer(GL_FRAMEBUFFER, splitTarget->Id());
        constexpr GLfloat zero[4]{0.0F, 0.0F, 0.0F, 0.0F};
        glClearNamedFramebufferfv(splitTarget->Id(), GL_COLOR, 0, zero);
        glClearNamedFramebufferfv(splitTarget->Id(), GL_COLOR, 1, zero);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, colorOnly.Id());
        glClear(GL_COLOR_BUFFER_BIT);
    }
    const auto& shader = DeferredShader(tiled);
    shader.Use();
    shader.SetInt("uSplitSpecular", useSplit ? 1 : 0);
    shader.SetMat4("uInvViewProj", glm::inverse(viewProjection));
    shader.SetMat4("uContactView", view);
    shader.SetMat4("uContactProj", projection);
    shader.SetVec3("uProjectionAndRange", projectionAndRange);
    shader.SetInt("uSsaoMode", ssao ? 1 + static_cast<int>(ssao->view) : 0);
    if (ssao) {
        shader.SetInt("uFastSsaoUpsample", ssao->fastUpsample);
        shader.SetFloat("uSsaoRadius", ssao->radius);
        shader.SetFloat("uSsaoPower", ssao->power);
        glBindTextureUnit(11, m_screenEffects.SsaoTexture(ssao->view == SsaoView::Raw));
    }
    const bool enableContact = contact && contact->enabled;
    const bool viewContact = contact && contact->viewOnly;
    shader.SetInt("uEnableContactShadows", enableContact ? 1 : 0);
    shader.SetInt("uViewContactShadows", viewContact ? 1 : 0);
    if (enableContact || viewContact) {
        shader.SetInt("uContactSteps", contact->steps);
        shader.SetFloat("uContactMaxDistance", contact->maxDistance);
        shader.SetFloat("uContactThickness", contact->thickness);
        shader.SetFloat("uContactIntensity", contact->intensity);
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

void RenderPipeline::DrawSsss(const glm::mat4& projection, const SsssSettings& settings) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || !m_geometry || !m_ssss) {
        return;
    }
    if (!m_scene->colorOnly) {
        m_scene->colorOnly = std::make_unique<Framebuffer>(m_scene->color);
    }
    glViewport(0, 0, m_size.x, m_size.y);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    m_ssssShader.Use();
    glUniform2f(glGetUniformLocation(m_ssssShader.Id(), "uProjectionZ"), projection[2][2], projection[3][2]);
    glUniform2f(glGetUniformLocation(m_ssssShader.Id(), "uProjScale"), projection[0][0], projection[1][1]);
    m_ssssShader.SetFloat("uSssWidth", settings.width);
    m_ssssShader.SetFloat("uFollowSurface", settings.followSurface);
    m_ssssShader.SetFloat("uGiantStrength", settings.giantStrength);
    m_ssssShader.SetFloat("uMonsterStrength", settings.monsterStrength);

    glBindTextureUnit(1, m_ssss->specular.Id());
    glBindTextureUnit(2, m_geometry->DepthTexture());
    glBindTextureUnit(3, m_geometry->VelocityTexture());
    glBindTextureUnit(4, m_ssss->diffuse.Id());

    // Pass 1: Horizontal 1D depth-aware separable diffusion (HdrDiffuse -> SsssTemp)
    glBindFramebuffer(GL_FRAMEBUFFER, m_ssss->horizFbo.Id());
    glBindTextureUnit(0, m_ssss->diffuse.Id());
    glUniform2f(glGetUniformLocation(m_ssssShader.Id(), "uDir"), 1.0F, 0.0F);
    m_ssssShader.SetInt("uCombineSpecular", 0);
    m_ssssShader.SetInt("uDebugView", 0);
    DrawTriangle();

    // Pass 2: Vertical 1D diffusion + Specular recombine (SsssTemp + HdrSpecular -> HdrColor)
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->colorOnly->Id());
    glBindTextureUnit(0, m_ssss->temp.Id());
    glUniform2f(glGetUniformLocation(m_ssssShader.Id(), "uDir"), 0.0F, 1.0F);
    m_ssssShader.SetInt("uCombineSpecular", 1);
    m_ssssShader.SetInt("uDebugView", settings.debugView);
    DrawTriangle();

    const GLuint nulls[5]{};
    glBindTextures(0, 5, nulls);
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void RenderPipeline::DrawFroxelVolumetric(GLuint sceneDepthCopy, const FroxelParams& params,
                                          const VolumetricSettings& settings) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || sceneDepthCopy == 0) {
        return;
    }
    if (!m_scene->colorOnly) {
        m_scene->colorOnly = std::make_unique<Framebuffer>(m_scene->color);
    }
    m_screenEffects.DrawFroxelVolumetric(m_fullscreenVao, m_scene->colorOnly->Id(), sceneDepthCopy,
                                         params, settings);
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

void RenderPipeline::DrawTaa(const glm::mat4& invCurrViewProj, const glm::mat4& prevViewProj,
                             glm::vec2 projectionZ, glm::vec2 historyUvOffset, glm::vec2 currJitter,
                             bool resetHistory, bool advanceHistory, bool waterActive, GLuint sceneDepthCopy,
                             const TaaSettings& settings) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || !m_geometry || sceneDepthCopy == 0) {
        return;
    }
    const GLuint currentHdr = CopySceneColor(false);
    const GLuint resolvedTex = m_screenEffects.DrawTaa(
        m_fullscreenVao, currentHdr, m_geometry->VelocityTexture(), sceneDepthCopy,
        invCurrViewProj, prevViewProj, ReactiveMask(), projectionZ, historyUvOffset, currJitter,
        resetHistory, advanceHistory, waterActive, settings);
    if (resolvedTex != 0) {
        glCopyImageSubData(resolvedTex, GL_TEXTURE_2D, 0, 0, 0, 0,
                           m_scene->color.Id(), GL_TEXTURE_2D, 0, 0, 0, 0,
                           m_size.x, m_size.y, 1);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glViewport(0, 0, m_size.x, m_size.y);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void RenderPipeline::DrawBloom(const BloomSettings& settings) {
    m_screenEffects.DrawBloom(m_fullscreenVao, m_scene->color.Id(), settings);
}

void RenderPipeline::PrepareReactiveMask(bool enabled) {
    m_reactiveActive = enabled && m_scene && m_size.x > 0 && m_size.y > 0;
    if (!m_reactiveActive) return;
    if (!m_reactiveMask) {
        m_reactiveMask = std::make_unique<Texture2D>(m_size.x, m_size.y, GL_R8, GL_LINEAR);
    }
    constexpr std::uint8_t zero = 0;
    glClearTexImage(m_reactiveMask->Id(), 0, GL_RED, GL_UNSIGNED_BYTE, &zero);
}

void RenderPipeline::SetReactiveOutput(bool enabled) const {
    if (!m_reactiveActive) return;
    const GLuint fbo = m_scene->framebuffer.Id();
    constexpr GLenum outputs[]{GL_COLOR_ATTACHMENT0, GL_NONE, GL_COLOR_ATTACHMENT2};
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT2, enabled ? ReactiveMask() : 0, 0);
    glNamedFramebufferDrawBuffers(fbo, enabled ? 3 : 1, outputs);
    glBlendEquationi(2, enabled ? GL_MAX : GL_FUNC_ADD);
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
                                   GLuint sceneColorCopy, GLuint sceneDepthCopy,
                                   GLuint hizPyramid, int hizMipCount) {
    if (m_size.x <= 0 || m_size.y <= 0 || !m_scene || !m_scene->colorOnly || !m_geometry ||
        sceneColorCopy == 0 || sceneDepthCopy == 0) {
        return;
    }
    if (hizPyramid == 0 || hizMipCount <= 1) return;
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->colorOnly->Id());
    glViewport(0, 0, m_size.x, m_size.y);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    m_ssrShader.Use();
    m_ssrShader.SetMat4("uSsrProjection", projection);
    glUniform2f(glGetUniformLocation(m_ssrShader.Id(), "uSsrProjZ"), projection[2][2], projection[3][2]);
    m_ssrShader.SetInt("uSsrMaxSteps", ssr.hierarchySteps);
    m_ssrShader.SetFloat("uSsrMaxDistance", ssr.maxDistance);
    m_ssrShader.SetFloat("uSsrThickness", ssr.thickness);
    m_ssrShader.SetInt("uSsrHiZMaxMip", hizMipCount - 1);
    m_ssrShader.SetMat4("uInvProj", glm::inverse(projection));
    m_ssrShader.SetMat4("uView", view);
    m_ssrShader.SetMat4("uInvView", glm::inverse(view));
    m_ssrShader.SetVec3("uEye", eye);
    m_ssrShader.SetVec3("uEnvironmentRadiance", envRadiance);
    m_ssrShader.SetInt("uIblSpecular", pbr.specular);
    m_ssrShader.SetFloat("uSsrMaxRoughness", ssr.maxRoughness);
    m_ssrShader.SetFloat("uSsrIntensity", ssr.intensity);
    m_ssrShader.SetInt("uSsrViewOnly", ssr.viewOnly);
    m_ssrShader.SetInt("uSsrViewConfidence", ssr.viewConfidence);
    m_ssrShader.SetInt("uSsrSmoothConfidence", ssr.smoothConfidence);
    m_ssrShader.SetFloat("uSsrConfidenceSoftness", ssr.confidenceSoftness);

    m_geometry->BindSamples();
    glBindTextureUnit(10, sceneColorCopy);
    glBindTextureUnit(11, hizPyramid);
    glBindTextureUnit(15, sceneDepthCopy);
    DrawTriangle();
    glBindTextureUnit(10, 0);
    glBindTextureUnit(11, 0);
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

void RenderPipeline::DrawSsgi(const glm::mat4& view, const glm::mat4& projection,
                              GLuint sceneColorCopy, GLuint sceneDepthCopy, const SsgiSettings& settings,
                              bool useSsao) {
    if (!m_scene || !m_scene->colorOnly || !m_geometry || !sceneColorCopy || !sceneDepthCopy) {
        return;
    }
    m_screenEffects.DrawSsgi(m_fullscreenVao, m_scene->colorOnly->Id(), sceneColorCopy, sceneDepthCopy,
                             *m_geometry, view, projection, settings, useSsao);
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void RenderPipeline::DrawVxgi(Vxgi& vxgi, const glm::mat4& viewProjection, glm::vec3 eye,
                             const VxgiSettings& settings, int samplePhase) {
    if (!m_scene || !m_scene->colorOnly || !m_geometry || m_size.x <= 0 || m_size.y <= 0) {
        return;
    }
    vxgi.Trace(m_fullscreenVao, m_scene->colorOnly->Id(), *m_geometry, m_size, viewProjection, eye, settings, samplePhase);
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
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

void RenderPipeline::DrawMotionBlur(const glm::mat4& projection, const glm::mat4& invCurrViewProj,
                                    const glm::mat4& prevViewProj, GLuint sceneDepthCopy,
                                    const MotionBlurSettings& settings) {
    if (!m_scene || !m_scene->colorOnly || !m_geometry || sceneDepthCopy == 0) {
        return;
    }
    const GLuint colorCopy = CopySceneColor(false);
    if (colorCopy == 0) {
        return;
    }
    m_screenEffects.DrawMotionBlur(m_fullscreenVao, m_scene->colorOnly->Id(), colorCopy,
                                   m_geometry->VelocityTexture(), sceneDepthCopy, projection,
                                   invCurrViewProj, prevViewProj, settings);
    glBindFramebuffer(GL_FRAMEBUFFER, m_scene->framebuffer.Id());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
}

void RenderPipeline::UpdateAutoExposure(float deltaSeconds, bool reset, const AutoExposureSettings& settings) {
    if (!m_scene) {
        return;
    }
    m_screenEffects.UpdateAutoExposure(m_scene->color.Id(), deltaSeconds, reset, settings);
}

void RenderPipeline::Present(const RenderSettings& settings, const glm::mat4& projection,
                             float depthRange, bool previewDepth, bool bloom,
                             int lutEnvA, int lutEnvB, float lutBlend) {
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
    m_present.SetInt("uUseAutoExposure", settings.autoExposure.enabled ? 1 : 0);
    m_present.SetFloat("uBloomIntensity", bloom ? settings.bloom.intensity : 0.0F);
    m_present.SetInt("uBloomOnly", bloom && settings.bloom.only);
    m_present.SetInt("uLutEnabled", settings.colorGrading.lutEnabled ? 1 : 0);
    m_present.SetFloat("uLutStrength", settings.colorGrading.lutStrength);
    m_present.SetFloat("uLutBlend", lutBlend);
    m_present.SetFloat("uVignetteIntensity", settings.colorGrading.vignetteIntensity);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, m_screenEffects.ExposureBuffer());
    glBindTextureUnit(0, m_scene->color.Id());
    glBindTextureUnit(1, m_scene->depth.Id());
    if (bloom) {
        glBindTextureUnit(12, m_screenEffects.BloomTexture());
    }
    glBindTextureUnit(13, m_screenEffects.LutTexture(lutEnvA));
    glBindTextureUnit(14, m_screenEffects.LutTexture(lutEnvB));
    DrawTriangle();
    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    if (bloom) {
        glBindTextureUnit(12, 0);
    }
    glBindTextureUnit(13, 0);
    glBindTextureUnit(14, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, 0);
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
