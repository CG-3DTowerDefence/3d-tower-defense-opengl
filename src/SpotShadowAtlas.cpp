#include "SpotShadowAtlas.h"

#include "Shader.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
constexpr GLuint kSpotShadowSsboBinding = 4;
}

SpotShadowAtlas::SpotShadowAtlas(const std::filesystem::path& shaderDir)
    : m_depth(kAtlasSize, kAtlasSize, GL_DEPTH_COMPONENT24, GL_NEAREST),
      m_framebuffer(&m_depth),
      m_previewShader(shaderDir / "spot_shadow_preview.comp") {
    glTextureParameteri(m_depth.Id(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_depth.Id(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_depth.Id(), GL_TEXTURE_COMPARE_MODE, GL_NONE);

    glCreateBuffers(1, &m_ssbo);
    if (m_ssbo == 0) {
        throw std::runtime_error("Could not create the spotlight shadow buffer.");
    }
    glNamedBufferStorage(m_ssbo, static_cast<GLsizeiptr>(m_entries.size() * sizeof(SpotShadowEntry)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);
}

SpotShadowAtlas::~SpotShadowAtlas() {
    glDeleteBuffers(1, &m_ssbo);
}

void SpotShadowAtlas::PrepareSlots(DynamicLights& lights, const SpotShadowSettings& settings) {
    m_activeSlots = 0;
    auto& list = lights.MutableLights();
    for (auto& light : list) {
        light.coneType.z = -1.0F;
    }

    if (settings.enabled) {
        constexpr float kHalfTexel = 0.5F / static_cast<float>(kAtlasSize);
        constexpr float kSlotUv = 1.0F / static_cast<float>(kGridSize);

        for (auto& light : list) {
            if (m_activeSlots >= kMaxSlots) {
                break;
            }
            if (light.coneType.y <= 0.5F) {
                continue;
            }
            const int slot = m_activeSlots++;
            light.coneType.z = static_cast<float>(slot);

            const glm::vec3 pos{light.positionRadius.x, light.positionRadius.y, light.positionRadius.z};
            const float radius = light.positionRadius.w;
            const glm::vec3 dir = glm::normalize(glm::vec3{light.directionOuter.x, light.directionOuter.y,
                                                           light.directionOuter.z});
            const float outerCos = std::clamp(light.directionOuter.w, 0.05F, 0.99F);
            const float fov = std::clamp(2.0F * std::acos(outerCos),
                                         glm::radians(20.0F), glm::radians(120.0F));
            const glm::vec3 up = std::abs(dir.y) > 0.95F ? glm::vec3{0.0F, 0.0F, 1.0F}
                                                         : glm::vec3{0.0F, 1.0F, 0.0F};
            const glm::mat4 proj = glm::perspective(fov, 1.0F, 0.15F, radius);
            const glm::mat4 view = glm::lookAt(pos, pos + dir, up);

            const int col = slot % kGridSize;
            const int row = slot / kGridSize;
            const float uMin = static_cast<float>(col) * kSlotUv + kHalfTexel;
            const float vMin = static_cast<float>(row) * kSlotUv + kHalfTexel;
            const float uMax = static_cast<float>(col + 1) * kSlotUv - kHalfTexel;
            const float vMax = static_cast<float>(row + 1) * kSlotUv - kHalfTexel;

            auto& entry = m_entries[static_cast<std::size_t>(slot)];
            entry.viewProj = proj * view;
            entry.uvRect = {uMin, vMin, uMax, vMax};
        }
    }

    if (m_activeSlots > 0) {
        glNamedBufferSubData(m_ssbo, 0,
                             static_cast<GLsizeiptr>(static_cast<std::size_t>(m_activeSlots) * sizeof(SpotShadowEntry)),
                             m_entries.data());
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSpotShadowSsboBinding, m_ssbo);
}

void SpotShadowAtlas::BeginPass() const {
    glBindTextureUnit(10, 0);
    glBindTextureUnit(12, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer.Id());
    glViewport(0, 0, kAtlasSize, kAtlasSize);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_BLEND);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.8F, 3.0F);
}

void SpotShadowAtlas::BeginSlot(int slot) const {
    const int col = slot % kGridSize;
    const int row = slot / kGridSize;
    glViewport(col * kSlotSize, row * kSlotSize, kSlotSize, kSlotSize);
    glScissor(col * kSlotSize, row * kSlotSize, kSlotSize, kSlotSize);
}

void SpotShadowAtlas::EndPass() const {
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void SpotShadowAtlas::BindForSampling(const Shader& shader, GLuint textureUnit,
                                      const SpotShadowSettings& settings) const {
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSpotShadowSsboBinding, m_ssbo);
    glBindTextureUnit(textureUnit, m_depth.Id());
    shader.SetInt("uSpotShadowAtlas", static_cast<int>(textureUnit));
    shader.SetInt("uSpotShadowsEnabled", settings.enabled && m_activeSlots > 0);
    shader.SetFloat("uSpotShadowBias", settings.bias);
}

GLuint SpotShadowAtlas::UpdatePreview() const {
    m_previewShader.Use();
    glBindTextureUnit(0, m_depth.Id());
    glBindImageTexture(0, m_preview.Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glDispatchCompute(kPreviewSize / 8, kPreviewSize / 8, 1);
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glBindTextureUnit(0, 0);
    return m_preview.Id();
}
