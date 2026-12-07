#include "HiZPyramid.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kPreviewW = 256;
constexpr int kPreviewH = 144;

} // namespace

HiZPyramid::HiZPyramid(const std::filesystem::path& shaderDir)
    : m_buildShader(shaderDir / "hiz_build.comp"),
      m_previewShader(shaderDir / "hiz_preview.comp") {
    glCreateTextures(GL_TEXTURE_2D, 1, &m_previewTex);
    glTextureStorage2D(m_previewTex, 1, GL_RGBA8, kPreviewW, kPreviewH);
    glTextureParameteri(m_previewTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_previewTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_previewTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_previewTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

HiZPyramid::~HiZPyramid() {
    Release();
    if (m_previewTex != 0) {
        glDeleteTextures(1, &m_previewTex);
        m_previewTex = 0;
    }
}

void HiZPyramid::Release() {
    if (m_pyramid != 0) {
        glDeleteTextures(1, &m_pyramid);
        m_pyramid = 0;
    }
    m_width = 0;
    m_height = 0;
    m_mipCount = 0;
    m_valid = false;
}

void HiZPyramid::EnsureSize(int width, int height) {
    if (width <= 0 || height <= 0) {
        m_valid = false;
        return;
    }
    if (m_pyramid != 0 && m_width == width && m_height == height) {
        return;
    }
    Release();
    m_width = width;
    m_height = height;
    const int maxDim = std::max(width, height);
    m_mipCount = 1 + static_cast<int>(std::floor(std::log2(static_cast<double>(maxDim))));

    glCreateTextures(GL_TEXTURE_2D, 1, &m_pyramid);
    glTextureStorage2D(m_pyramid, m_mipCount, GL_RG32F, m_width, m_height);
    glTextureParameteri(m_pyramid, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTextureParameteri(m_pyramid, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(m_pyramid, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_pyramid, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_pyramid, GL_TEXTURE_BASE_LEVEL, 0);
    glTextureParameteri(m_pyramid, GL_TEXTURE_MAX_LEVEL, m_mipCount - 1);
    m_valid = false;
}

void HiZPyramid::Build(GLuint depthTexture, int width, int height, GLuint retestStats) {
    if (depthTexture == 0 || width <= 0 || height <= 0) {
        m_valid = false;
        return;
    }
    EnsureSize(width, height);
    if (m_pyramid == 0) {
        return;
    }

    m_buildShader.Use();
    m_buildShader.SetInt("uOnlyAfterRescue", retestStats != 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, retestStats);

    // Pass 0: Copy full-resolution hardware depth -> Mip 0 as vec2(d, d)
    glBindTextureUnit(0, depthTexture);
    glBindImageTexture(0, m_pyramid, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RG32F);
    m_buildShader.SetInt("uPass", 0);
    m_buildShader.SetInt("uSrcMip", 0);
    glUniform2i(glGetUniformLocation(m_buildShader.Id(), "uSrcSize"), m_width, m_height);
    glUniform2i(glGetUniformLocation(m_buildShader.Id(), "uDstSize"), m_width, m_height);
    glDispatchCompute(static_cast<GLuint>((m_width + 7) / 8),
                      static_cast<GLuint>((m_height + 7) / 8), 1U);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    // Passes 1..m_mipCount-1: Conservative Min (R) & Max (G) reduction (handles odd dimensions via 3x3 border taps).
    glBindTextureUnit(1, m_pyramid);
    m_buildShader.SetInt("uPass", 1);
    int prevW = m_width;
    int prevH = m_height;
    for (int level = 1; level < m_mipCount; ++level) {
        const int dstW = std::max(1, prevW / 2);
        const int dstH = std::max(1, prevH / 2);
        glBindImageTexture(0, m_pyramid, level, GL_FALSE, 0, GL_WRITE_ONLY, GL_RG32F);
        m_buildShader.SetInt("uSrcMip", level - 1);
        glUniform2i(glGetUniformLocation(m_buildShader.Id(), "uSrcSize"), prevW, prevH);
        glUniform2i(glGetUniformLocation(m_buildShader.Id(), "uDstSize"), dstW, dstH);
        glDispatchCompute(static_cast<GLuint>((dstW + 7) / 8),
                          static_cast<GLuint>((dstH + 7) / 8), 1U);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        prevW = dstW;
        prevH = dstH;
    }

    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RG32F);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glUseProgram(0);
    m_valid = true;
}

void HiZPyramid::UpdatePreview(int mipLevel) {
    if (!IsValid() || m_previewTex == 0) {
        return;
    }
    const int clampedMip = std::clamp(mipLevel, 0, std::max(0, m_mipCount - 1));
    m_previewShader.Use();
    glBindTextureUnit(0, m_pyramid);
    glBindImageTexture(0, m_previewTex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    m_previewShader.SetInt("uMipLevel", clampedMip);
    glDispatchCompute(static_cast<GLuint>((kPreviewW + 7) / 8),
                      static_cast<GLuint>((kPreviewH + 7) / 8), 1U);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    glBindTextureUnit(0, 0);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glUseProgram(0);
}
