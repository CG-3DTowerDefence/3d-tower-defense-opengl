#include "PortalRenderer.h"

#include "Game.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kPortalCenterY = 0.56F;
constexpr float kApertureHalfW = 0.39F;
constexpr float kApertureHalfH = 0.50F;
constexpr int kPreviewSize = 256;

glm::vec3 FacingForwardVec(Facing facing) {
    switch (facing) {
        case Facing::North: return {0.0F, 0.0F, -1.0F};
        case Facing::South: return {0.0F, 0.0F,  1.0F};
        case Facing::East:  return { 1.0F, 0.0F, 0.0F};
        case Facing::West:  return {-1.0F, 0.0F, 0.0F};
    }
    return {0.0F, 0.0F, 1.0F};
}

} // namespace

PortalRenderer::PortalRenderer(const std::filesystem::path& shaderDir)
    : m_surfaceShader(shaderDir / "portal_surface.vert", shaderDir / "portal_surface.frag"),
      m_previewShader(shaderDir / "fullscreen.vert", shaderDir / "portal_preview.frag") {
    // Aperture quad centered at origin in local XY plane (Z = 0), matching attributes 0 (pos) & 5 (uv).
    constexpr float verts[]{
        // x, y, z, u, v
        -kApertureHalfW, -kApertureHalfH, 0.0F,  0.0F, 0.0F,
         kApertureHalfW, -kApertureHalfH, 0.0F,  1.0F, 0.0F,
         kApertureHalfW,  kApertureHalfH, 0.0F,  1.0F, 1.0F,
        -kApertureHalfW, -kApertureHalfH, 0.0F,  0.0F, 0.0F,
         kApertureHalfW,  kApertureHalfH, 0.0F,  1.0F, 1.0F,
        -kApertureHalfW,  kApertureHalfH, 0.0F,  0.0F, 1.0F,
    };
    glCreateVertexArrays(1, &m_quadVao);
    glCreateBuffers(1, &m_quadVbo);
    glNamedBufferData(m_quadVbo, sizeof(verts), verts, GL_STATIC_DRAW);
    glVertexArrayVertexBuffer(m_quadVao, 0, m_quadVbo, 0, 5 * sizeof(float));
    glVertexArrayAttribFormat(m_quadVao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribFormat(m_quadVao, 5, 2, GL_FLOAT, GL_FALSE, 3 * sizeof(float));
    glVertexArrayAttribBinding(m_quadVao, 0, 0);
    glVertexArrayAttribBinding(m_quadVao, 5, 0);
    glEnableVertexArrayAttrib(m_quadVao, 0);
    glEnableVertexArrayAttrib(m_quadVao, 5);

    glCreateVertexArrays(1, &m_fullscreenVao);
    m_previewColor = std::make_unique<Texture2D>(kPreviewSize, kPreviewSize, GL_RGBA8, GL_LINEAR);
    m_previewFbo = std::make_unique<Framebuffer>(*m_previewColor);
}

PortalRenderer::~PortalRenderer() {
    ReleaseSlots();
    if (m_fullscreenVao != 0) glDeleteVertexArrays(1, &m_fullscreenVao);
    if (m_quadVbo != 0) glDeleteBuffers(1, &m_quadVbo);
    if (m_quadVao != 0) glDeleteVertexArrays(1, &m_quadVao);
}

void PortalRenderer::OnResetHistory() {
    // GPU targets survive a restart / camera jump, but stale layers must never be
    // sampled as "ready": next frame re-renders every visible door from scratch.
    m_slotReady.fill(false);
}

void PortalRenderer::OnLevelRebuilt(const Game& game) {
    const int doors = std::clamp(static_cast<int>(game.Portals().size()) * 2, 0, kMaxSlots);
    EnsureSlots(doors, m_resolution > 0 ? m_resolution : 512);
    m_slotReady.fill(false);
}

void PortalRenderer::ReleaseSlots() {
    if (m_fbo != 0) {
        glDeleteFramebuffers(1, &m_fbo);
        m_fbo = 0;
    }
    if (m_depthArray != 0) {
        glDeleteTextures(1, &m_depthArray);
        m_depthArray = 0;
    }
    if (m_colorArray != 0) {
        glDeleteTextures(1, &m_colorArray);
        m_colorArray = 0;
    }
    m_slotCount = 0;
    m_slotReady.fill(false);
}

void PortalRenderer::EnsureSlots(int doorCount, int resolution) {
    const int targetResolution = resolution <= 256 ? 256 : 512;
    const int targetCount = std::clamp(doorCount, 0, kMaxSlots);
    const bool sameCount = targetCount == m_slotCount;
    const bool sameResolution = targetCount == 0 || targetResolution == m_resolution;
    if (sameCount && sameResolution && (targetCount == 0 || m_colorArray != 0)) {
        return;
    }
    ReleaseSlots();
    m_slotCount = targetCount;
    m_resolution = targetResolution;
    if (targetCount == 0) {
        return;
    }

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &m_colorArray);
    glTextureStorage3D(m_colorArray, 1, GL_RGBA16F, targetResolution, targetResolution, targetCount);
    glTextureParameteri(m_colorArray, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_colorArray, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_colorArray, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_colorArray, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &m_depthArray);
    glTextureStorage3D(m_depthArray, 1, GL_DEPTH_COMPONENT24, targetResolution, targetResolution, targetCount);
    glTextureParameteri(m_depthArray, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_depthArray, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(m_depthArray, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_depthArray, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glCreateFramebuffers(1, &m_fbo);
    // Layer 0 is attached for completeness; BeginSlot re-attaches the exact door layer.
    glNamedFramebufferTextureLayer(m_fbo, GL_COLOR_ATTACHMENT0, m_colorArray, 0, 0);
    glNamedFramebufferTextureLayer(m_fbo, GL_DEPTH_ATTACHMENT, m_depthArray, 0, 0);
}

bool PortalRenderer::SlotReady(int slot) const {
    return slot >= 0 && slot < m_slotCount && slot < kMaxSlots && m_slotReady[static_cast<std::size_t>(slot)];
}

void PortalRenderer::MarkSlotReady(int slot) {
    if (slot >= 0 && slot < m_slotCount && slot < kMaxSlots) {
        m_slotReady[static_cast<std::size_t>(slot)] = true;
    }
}

glm::mat4 PortalRenderer::PortalFrame(const MapGrid& grid, TileCoord cell, Facing facing) {
    const glm::vec3 center = grid.CellCenter(cell) + glm::vec3{0.0F, kPortalCenterY, 0.0F};
    const glm::vec3 fwd = FacingForwardVec(facing);
    const glm::vec3 up{0.0F, 1.0F, 0.0F};
    const glm::vec3 right = glm::normalize(glm::cross(up, fwd));
    glm::mat4 m{1.0F};
    m[0] = glm::vec4(right, 0.0F);
    m[1] = glm::vec4(up, 0.0F);
    m[2] = glm::vec4(fwd, 0.0F);
    m[3] = glm::vec4(center, 1.0F);
    return m;
}

PortalVirtualCamera PortalRenderer::ComputeVirtualCamera(const glm::mat4& mainView,
                                                         const glm::mat4& mainUnjitteredProj,
                                                         const glm::vec3& mainEye,
                                                         const glm::mat4& srcPortal,
                                                         const glm::mat4& dstPortal,
                                                         bool obliqueClip) {
    PortalVirtualCamera out;
    const glm::vec3 srcOrigin = glm::vec3(srcPortal[3]);
    const glm::vec3 srcFwd = glm::normalize(glm::vec3(srcPortal[2]));

    constexpr glm::mat4 kRotY180{
        -1.0F, 0.0F,  0.0F, 0.0F,
         0.0F, 1.0F,  0.0F, 0.0F,
         0.0F, 0.0F, -1.0F, 0.0F,
         0.0F, 0.0F,  0.0F, 1.0F
    };

    // Keep freestanding portal arches seamless from 360-degree RTS orbit angles:
    // if viewing from the back side of srcPortal, flip srcPortal by 180 deg around Y
    // so the virtual camera always stays cleanly behind dstPortal looking OUT +Z_dst!
    const glm::mat4 srcEffective = (glm::dot(mainEye - srcOrigin, srcFwd) < 0.0F)
        ? (srcPortal * kRotY180)
        : srcPortal;

    out.view = mainView * srcEffective * kRotY180 * glm::inverse(dstPortal);
    out.eye = glm::vec3(glm::inverse(out.view)[3]);
    out.projection = mainUnjitteredProj;
    out.valid = true;

    if (obliqueClip) {
        // Lengyel (2007) Oblique Near-Plane Projection (OpenGL right-handed NDC z in [-1, +1]).
        // Clips all geometry strictly behind the destination portal plane (e.g., dam wall behind exit).
        const glm::vec3 dstOrigin = glm::vec3(dstPortal[3]);
        const glm::vec3 dstNormal = glm::normalize(glm::vec3(dstPortal[2]));
        const glm::vec3 pVS = glm::vec3(out.view * glm::vec4(dstOrigin + dstNormal * 0.02F, 1.0F));
        const glm::vec3 nVS = glm::normalize(glm::mat3(out.view) * dstNormal);
        const float d = -glm::dot(nVS, pVS);
        if (nVS.z < -0.02F && d < -0.02F) {
            const glm::vec4 clipPlane{nVS.x, nVS.y, nVS.z, d};
            const glm::vec4 qClip{
                clipPlane.x < 0.0F ? -1.0F : 1.0F,
                clipPlane.y < 0.0F ? -1.0F : 1.0F,
                1.0F, 1.0F
            };
            const glm::vec4 q = glm::inverse(mainUnjitteredProj) * qClip;
            const float denom = glm::dot(clipPlane, q);
            if (std::abs(denom) > 1e-5F) {
                const glm::vec4 c = clipPlane * (2.0F / denom);
                out.projection[0][2] = c.x;
                out.projection[1][2] = c.y;
                out.projection[2][2] = c.z + 1.0F;
                out.projection[3][2] = c.w;
            }
        }
    }
    return out;
}

bool PortalRenderer::BeginSlot(int slot) {
    if (m_colorArray == 0 || m_depthArray == 0 || m_fbo == 0 || slot < 0 || slot >= m_slotCount) {
        return false;
    }
    glNamedFramebufferTextureLayer(m_fbo, GL_COLOR_ATTACHMENT0, m_colorArray, 0, slot);
    glNamedFramebufferTextureLayer(m_fbo, GL_DEPTH_ATTACHMENT, m_depthArray, 0, slot);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, m_resolution, m_resolution);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glClearColor(0.06F, 0.08F, 0.14F, 1.0F);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return true;
}

void PortalRenderer::EndSlot() const {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void PortalRenderer::DrawSurface(int slot, const glm::mat4& portalModel, const glm::vec3& color,
                                 const glm::mat4& viewProj, const glm::mat4& unjitteredViewProj,
                                 float animTime, const PortalSettings& settings) const {
    const bool perspective = settings.mode == PortalRenderMode::TruePerspective && SlotReady(slot);
    m_surfaceShader.Use();
    m_surfaceShader.SetMat4("uViewProj", viewProj);
    m_surfaceShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_surfaceShader.SetMat4("uModel", portalModel);
    m_surfaceShader.SetVec3("uPortalColor", color);
    m_surfaceShader.SetFloat("uTime", animTime);
    m_surfaceShader.SetInt("uPerspectiveMode", perspective ? 1 : 0);
    m_surfaceShader.SetInt("uLayer", perspective ? slot : 0);
    if (perspective) {
        glBindTextureUnit(0, m_colorArray);
    }
    glDisable(GL_CULL_FACE);
    glBindVertexArray(m_quadVao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    if (perspective) {
        glBindTextureUnit(0, 0);
    }
}

GLuint PortalRenderer::SlotColorTexture(int slot) const {
    if (m_colorArray == 0 || slot < 0 || slot >= m_slotCount) {
        return 0;
    }
    return m_colorArray;
}

GLuint PortalRenderer::PreviewTexture(int slot) {
    const GLuint src = SlotColorTexture(slot);
    if (src == 0 || !m_previewFbo || !m_previewColor) {
        return 0;
    }
    GLint prevFbo = 0;
    GLint prevViewport[4]{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    glBindFramebuffer(GL_FRAMEBUFFER, m_previewFbo->Id());
    glViewport(0, 0, kPreviewSize, kPreviewSize);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    m_previewShader.Use();
    m_previewShader.SetFloat("uExposure", 1.15F);
    m_previewShader.SetInt("uLayer", slot);
    glBindTextureUnit(0, src);
    glBindVertexArray(m_fullscreenVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glBindTextureUnit(0, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    return m_previewColor->Id();
}
