#include "TileLights.h"

#include <cstdint>
#include <stdexcept>

namespace {
constexpr GLuint kTileBufferBinding = 1;
constexpr GLuint kDepthTextureUnit = 15;
constexpr GLuint kHistogramBinding = 3;
}

TileLights::TileLights(const std::filesystem::path& shaderDir) : m_shader(shaderDir / "light_cull.comp") {
    glCreateBuffers(1, &m_buffer);
    if (m_buffer == 0) {
        throw std::runtime_error("Could not create the tile light list.");
    }
}

TileLights::~TileLights() {
    glDeleteBuffers(1, &m_buffer);
    glDeleteBuffers(1, &m_histogram);
}

glm::ivec2 TileLights::GridFor(glm::ivec2 pixels) {
    if (pixels.x <= 0 || pixels.y <= 0) {
        return {};
    }
    return (pixels + kTileSize - 1) / kTileSize;
}

void TileLights::Cull(GLuint depth, glm::ivec2 pixels, const glm::mat4& view,
                      const glm::mat4& projection, int lightCount, bool collectHistogram) {
    const auto grid = GridFor(pixels);
    if (grid.x == 0 || grid.y == 0) {
        return;
    }
    if (grid != m_grid) {
        const auto slots = static_cast<GLsizeiptr>(grid.x) * grid.y * (kMaxLightsPerTile + 1);
        glNamedBufferData(m_buffer, slots * sizeof(std::uint32_t), nullptr, GL_DYNAMIC_COPY);
        m_grid = grid;
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kTileBufferBinding, m_buffer);
    glBindTextureUnit(kDepthTextureUnit, depth);
    m_shader.Use();
    m_shader.SetMat4("uView", view);
    m_shader.SetMat4("uInvProj", glm::inverse(projection));
    m_shader.SetInt("uLightCount", lightCount);
    m_shader.SetInt("uCollectHistogram", collectHistogram);
    if (collectHistogram) {
        if (m_histogram == 0) {
            glCreateBuffers(1, &m_histogram);
            const Histogram zero{};
            glNamedBufferStorage(m_histogram, sizeof(zero), zero.data(), 0);
        }
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kHistogramBinding, m_histogram);
    }
    glDispatchCompute(grid.x, grid.y, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    glBindTextureUnit(kDepthTextureUnit, 0);
    if (collectHistogram) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kHistogramBinding, 0);
}

TileLights::Histogram TileLights::ReadHistogram() const {
    Histogram bins{};
    if (m_histogram) {
        // Benchmark-only readout, after the last diagnostic frame has drained.
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        glGetNamedBufferSubData(m_histogram, 0, sizeof(bins), bins.data());
    }
    return bins;
}
