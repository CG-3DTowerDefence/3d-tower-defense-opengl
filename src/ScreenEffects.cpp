#include "ScreenEffects.h"

#include <cmath>
#include <random>

namespace {

glm::ivec2 HalfSize(glm::ivec2 size) {
    return glm::max(size / 2, glm::ivec2{1});
}

void BeginFullscreen(GLuint vao) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glBindVertexArray(vao);
}

} // namespace

ScreenEffects::Target::Target(glm::ivec2 extent, GLenum format, GLint filter)
    : size(extent), color(size.x, size.y, format, filter), framebuffer(color) {}

void ScreenEffects::Target::Bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer.Id());
    glViewport(0, 0, size.x, size.y);
}

ScreenEffects::SsaoTargets::SsaoTargets(glm::ivec2 extent)
    : raw(extent, GL_R16F, GL_NEAREST),
      horizontal(extent, GL_R16F, GL_NEAREST),
      filtered(extent, GL_R16F, GL_NEAREST) {
    constexpr GLint grayscale[]{GL_RED, GL_RED, GL_RED, GL_ONE};
    glTextureParameteriv(raw.color.Id(), GL_TEXTURE_SWIZZLE_RGBA, grayscale);
    glTextureParameteriv(filtered.color.Id(), GL_TEXTURE_SWIZZLE_RGBA, grayscale);
}

ScreenEffects::ScreenEffects(const std::filesystem::path& shaderDir)
    : m_downsample(shaderDir / "fullscreen.vert", shaderDir / "bloom_downsample.frag"),
      m_upsample(shaderDir / "fullscreen.vert", shaderDir / "bloom_upsample.frag"),
      m_ssao(shaderDir / "fullscreen.vert", shaderDir / "ssao.frag"),
      m_bilateral(shaderDir / "fullscreen.vert", shaderDir / "ssao_bilateral.frag"),
      m_noise(4, 4, GL_RG16F, GL_NEAREST) {
    std::mt19937 random{5401};
    std::uniform_real_distribution<float> unit{0.0F, 1.0F};
    constexpr float tau = 6.28318530718F;
    std::array<glm::vec4, 24> kernel;
    for (std::size_t i = 0; i < kernel.size(); ++i) {
        const float z = unit(random);
        const float phi = unit(random) * tau;
        const float xy = std::sqrt(1.0F - z * z);
        const float t = static_cast<float>(i) / static_cast<float>(kernel.size() - 1);
        const float length = glm::mix(0.10F, 1.0F, t * t) * glm::mix(0.65F, 1.0F, unit(random));
        kernel[i] = glm::vec4{glm::vec3{std::cos(phi) * xy, std::sin(phi) * xy, z} * length, 0.0F};
    }
    std::array<glm::vec2, 16> rotations;
    for (auto& pair : rotations) {
        const float angle = unit(random) * tau;
        pair = {std::cos(angle), std::sin(angle)};
    }
    glTextureParameteri(m_noise.Id(), GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(m_noise.Id(), GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTextureSubImage2D(m_noise.Id(), 0, 0, 0, 4, 4, GL_RG, GL_FLOAT, rotations.data());
    m_ssao.Use();
    m_ssao.SetVec4Array("uKernel", kernel.data(), static_cast<int>(kernel.size()));
    glUseProgram(0);
}

void ScreenEffects::Resize(glm::ivec2 extent) {
    if (extent.x <= 0 || extent.y <= 0 || extent == m_extent) {
        return;
    }
    for (auto& mip : m_bloom) {
        mip.reset();
    }
    m_ao.reset();
    m_extent = extent;
}

void ScreenEffects::DrawBloom(GLuint fullscreenVao, GLuint hdrColor, const BloomSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0) {
        return;
    }
    if (!m_bloom.front()) {
        auto size = m_extent;
        for (auto& mip : m_bloom) {
            size = HalfSize(size);
            mip = std::make_unique<Target>(size, GL_R11F_G11F_B10F, GL_LINEAR);
        }
    }

    BeginFullscreen(fullscreenVao);
    m_downsample.Use();
    m_downsample.SetFloat("uThreshold", settings.threshold);
    m_downsample.SetFloat("uKnee", settings.knee);
    GLuint source = hdrColor;
    for (const auto& mip : m_bloom) {
        mip->Bind();
        glBindTextureUnit(0, source);
        m_downsample.SetInt("uFirst", source == hdrColor);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        source = mip->color.Id();
    }

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
    m_upsample.Use();
    m_upsample.SetFloat("uRadius", settings.radius);
    for (std::size_t i = m_bloom.size() - 1; i > 0; --i) {
        m_bloom[i - 1]->Bind();
        glBindTextureUnit(0, m_bloom[i]->color.Id());
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_BLEND);
    glBindTextureUnit(0, 0);
    glBindVertexArray(0);
}

void ScreenEffects::DrawSsao(GLuint fullscreenVao, const GBuffer& geometry, const glm::mat4& view,
                             const glm::mat4& projection, const SsaoSettings& settings) {
    if (m_extent.x <= 0 || m_extent.y <= 0) {
        return;
    }
    if (!m_ao) {
        m_ao = std::make_unique<SsaoTargets>(HalfSize(m_extent));
    }
    const auto size = m_ao->raw.size;
    const glm::vec3 depthAndRadius{projection[2][2], projection[3][2], settings.radius};
    BeginFullscreen(fullscreenVao);
    m_ao->raw.Bind();
    glBindTextureUnit(13, geometry.NormalTexture());
    glBindTextureUnit(15, geometry.DepthTexture());
    glBindTextureUnit(0, m_noise.Id());
    m_ssao.Use();
    m_ssao.SetMat4("uProjection", projection);
    m_ssao.SetMat4("uInvProj", glm::inverse(projection));
    m_ssao.SetMat3("uViewRotation", glm::mat3(view));
    m_ssao.SetVec3("uDepthAndRadius", depthAndRadius);
    m_ssao.SetVec3("uSizeAndBias", {static_cast<float>(size.x), static_cast<float>(size.y), settings.bias});
    glDrawArrays(GL_TRIANGLES, 0, 3);

    m_bilateral.Use();
    m_bilateral.SetVec3("uDepthAndRadius", depthAndRadius);
    m_ao->horizontal.Bind();
    m_bilateral.SetInt("uVertical", 0);
    glBindTextureUnit(0, m_ao->raw.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    m_ao->filtered.Bind();
    m_bilateral.SetInt("uVertical", 1);
    glBindTextureUnit(0, m_ao->horizontal.color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindTextureUnit(0, 0);
    glBindTextureUnit(13, 0);
    glBindTextureUnit(15, 0);
    glBindVertexArray(0);
    glViewport(0, 0, m_extent.x, m_extent.y);
}

GLuint ScreenEffects::SsaoTexture(bool raw) const {
    return m_ao ? (raw ? m_ao->raw.color.Id() : m_ao->filtered.color.Id()) : 0;
}
