#include "ShadowMap.h"

#include "Game.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr GLuint kShadowTextureUnit = 2;
constexpr GLuint kCascadeTextureUnit = 3;
constexpr GLenum kDepthFormat = GL_DEPTH_COMPONENT24;
constexpr float kPitMargin = 0.25F;

void ConfigureDepthTexture(GLuint texture) {
    constexpr GLfloat border[]{1.0F, 1.0F, 1.0F, 1.0F};
    constexpr GLint grayscale[]{GL_RED, GL_RED, GL_RED, GL_ONE};
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    glTextureParameteri(texture, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glTextureParameterfv(texture, GL_TEXTURE_BORDER_COLOR, border);
    glTextureParameteriv(texture, GL_TEXTURE_SWIZZLE_RGBA, grayscale);
}

} // namespace

ShadowMap::Targets::Targets(int resolution)
    : depth(resolution, resolution, kDepthFormat, GL_NEAREST),
      framebuffer(&depth),
      cascadeDepth(resolution, resolution, kCascadeCount, kDepthFormat),
      cascadeFramebuffer(cascadeDepth) {
    ConfigureDepthTexture(depth.Id());
    ConfigureDepthTexture(cascadeDepth.Id());
}

ShadowMap::ShadowMap(const std::filesystem::path& shaderDir, const MapGrid& grid)
    : m_staticShader(shaderDir / "mesh.vert", shaderDir / "shadow_depth.frag"),
      m_skinnedShader(shaderDir / "skinned.vert", shaderDir / "shadow_depth.frag") {
    SetBounds(grid);
    EnsureResolution(kResolution);
}

void ShadowMap::OnLevelRebuilt(const Game& game) {
    SetBounds(game.Grid());
    if (!m_targets) return;
    constexpr float farDepth = 1.0F;
    glClearTexImage(m_targets->depth.Id(), 0, GL_DEPTH_COMPONENT, GL_FLOAT, &farDepth);
    glClearTexImage(m_targets->cascadeDepth.Id(), 0, GL_DEPTH_COMPONENT, GL_FLOAT, &farDepth);
}

void ShadowMap::SetBounds(const MapGrid& grid) {
    m_min = grid.Min() - glm::vec3{grid.TileSize(), 0.0F, grid.TileSize()};
    m_max = grid.Max() + glm::vec3{grid.TileSize(), 3.2F, grid.TileSize()};
    m_min.y = MapGrid::kPitDepth - kPitMargin;
    m_max.y = std::max(m_max.y, 4.8F);
}

ShadowMap::~ShadowMap() {
    glDeleteTextures(kCascadeCount, m_layerViews.data());
}

void ShadowMap::EnsureResolution(int resolution) {
    const int clamped = resolution <= 1024 ? 1024 : 2048;
    if (m_targets && m_resolution == clamped) {
        return;
    }
    glBindTextureUnit(kShadowTextureUnit, 0);
    glBindTextureUnit(kCascadeTextureUnit, 0);
    if (m_layerViews[0] != 0) {
        glDeleteTextures(kCascadeCount, m_layerViews.data());
        m_layerViews.fill(0);
    }
    m_targets.reset();
    m_targets = std::make_unique<Targets>(clamped);
    m_resolution = clamped;

    // ImGui's OpenGL renderer samples 2D textures. Each view aliases one array
    // layer in-place and needs an unused texture name, as required by glTextureView.
    glGenTextures(kCascadeCount, m_layerViews.data());
    for (GLuint layer = 0; layer < m_layerViews.size(); ++layer) {
        glTextureView(m_layerViews[layer], GL_TEXTURE_2D, m_targets->cascadeDepth.Id(), kDepthFormat,
                      0, 1, layer, 1);
        ConfigureDepthTexture(m_layerViews[layer]);
    }
}

void ShadowMap::SetLight(const ShadowSettings& settings, const glm::mat4& view, const glm::mat4& projection) {
    EnsureResolution(settings.resolution);
    const float azimuth = glm::radians(settings.azimuth);
    const float elevation = glm::radians(settings.elevation);
    m_lightDirection = {std::cos(elevation) * std::cos(azimuth),
                        std::sin(elevation),
                        std::cos(elevation) * std::sin(azimuth)};
    m_cascaded = settings.cascaded;
    m_view = view;
    if (settings.enabled) {
        // Keep the same guard band when comparing filters at a fixed camera pose.
        // Clamp shadow frustum elevation >= 5 deg so twilight sun angles (-5..5 deg) never invert shadows.
        const float shadowElev = glm::radians(std::max(settings.elevation, 5.0F));
        const glm::vec3 shadowDir{std::cos(shadowElev) * std::cos(azimuth),
                                  std::sin(shadowElev),
                                  std::cos(shadowElev) * std::sin(azimuth)};
        const float margin = std::max(settings.worldPcfRadius, settings.maxFilterRadius);
        CascadeSettings effectiveCascades = settings.cascades;
        const float mapDiag = glm::length(glm::vec2{m_max.x - m_min.x, m_max.z - m_min.z});
        effectiveCascades.maxDistance = std::max(effectiveCascades.maxDistance, mapDiag * 2.25F);
        m_layout = FitShadows(m_min, m_max, shadowDir, view, projection,
                              effectiveCascades, m_cascaded, m_resolution, margin);
    }
}

void ShadowMap::Begin() const {
    glBindTextureUnit(kShadowTextureUnit, 0);
    glBindTextureUnit(kCascadeTextureUnit, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, m_cascaded ? m_targets->cascadeFramebuffer.Id() : m_targets->framebuffer.Id());
    glViewport(0, 0, m_resolution, m_resolution);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
}

void ShadowMap::BeginLayer(int layer) const {
    if (m_cascaded) {
        m_targets->cascadeFramebuffer.AttachDepthLayer(m_targets->cascadeDepth, layer);
    }
    const auto& volume = m_cascaded ? m_layout.cascades[layer] : m_layout.single;
    glClear(GL_DEPTH_BUFFER_BIT);
    m_skinnedShader.Use();
    m_skinnedShader.SetMat4("uViewProjection", volume.matrix);
    m_staticShader.Use();
    m_staticShader.SetMat4("uViewProjection", volume.matrix);
}

void ShadowMap::End() const {
    glDisable(GL_CULL_FACE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ShadowMap::ConfigureLighting(const Shader& shader, const ShadowSettings& settings) const {
    shader.SetVec3("uLightDirection", m_lightDirection);
    shader.SetInt("uShadows", settings.enabled);
    shader.SetInt("uUseCascades", settings.enabled && m_cascaded);
    shader.SetInt("uVisualizeCascades", settings.enabled && m_cascaded && settings.cascades.visualize);
    if (!settings.enabled) {
        return;
    }

    glBindTextureUnit(kShadowTextureUnit, m_cascaded ? 0 : m_targets->depth.Id());
    glBindTextureUnit(kCascadeTextureUnit, m_cascaded ? m_targets->cascadeDepth.Id() : 0);
    shader.SetInt("uFilterMode", settings.pcfMode);
    shader.SetInt("uPcssMaxCascade",
                  (m_cascaded && settings.pcfMode == 3 && settings.tieredFilter)
                      ? std::clamp(settings.pcssMaxCascade, 0, kCascadeCount - 1)
                      : kCascadeCount - 1);
    shader.SetFloat("uShadowResolution", static_cast<float>(m_resolution));
    shader.SetFloat("uCascadeBlend", settings.cascades.blend ? kCascadeBlendFraction : 0.0F);
    shader.SetFloat("uShadowNear", m_layout.cameraNear);
    shader.SetVec4("uCascadeSplits", m_layout.splits);
    shader.SetMat4("uView", m_view);
    // The 2A UI bias is normalized to the full-map projection. Convert it to
    // world units before comparing, so cascades and Single stay consistent.
    shader.SetVec4("uShadowFilter", {settings.bias * m_layout.single.depthSpan,
                                    settings.slopeBias * m_layout.single.depthSpan,
                                    m_cascaded ? settings.worldPcfRadius : settings.pcfRadius,
                                    settings.lightSize});
    shader.SetFloat("uMaxFilterRadius", settings.maxFilterRadius);

    std::array<glm::mat4, kCascadeCount> matrices;
    std::array<glm::vec4, kCascadeCount> metrics;
    const int count = PassCount();
    for (int layer = 0; layer < count; ++layer) {
        const auto& volume = m_cascaded ? m_layout.cascades[layer] : m_layout.single;
        matrices[layer] = volume.matrix;
        metrics[layer] = {volume.extent, volume.depthSpan, 0.0F};
    }
    shader.SetMat4Array("uShadowMatrices", matrices.data(), count);
    shader.SetVec4Array("uShadowMetrics", metrics.data(), count);
}
