#include "Vxgi.h"

#include "DynamicLights.h"
#include "Game.h"
#include "ShadowMap.h"

#include <algorithm>

namespace {
constexpr glm::ivec3 kSize{128, 32, 64};
constexpr int kMips = 6;
constexpr GLbitfield kImageBarrier = GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT;

void ConfigureVolume(GLuint texture, glm::ivec3 size, int levels) {
    glTextureStorage3D(texture, levels, GL_RGBA16F, size.x, size.y, size.z);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAX_LEVEL, levels - 1);
    for (const GLenum axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) {
        glTextureParameteri(texture, axis, GL_CLAMP_TO_EDGE);
    }
}

constexpr double VolumeMiB(int firstMip) {
    int bytes = 0;
    for (int mip = firstMip; mip < kMips; ++mip) {
        bytes += 8 * (kSize.x >> mip) * (kSize.y >> mip) * (kSize.z >> mip);
    }
    return bytes / (1024.0 * 1024.0);
}
}

Vxgi::TraceTarget::TraceTarget(glm::ivec2 extent)
    : size(extent), color(size.x, size.y, GL_RGBA16F, GL_NEAREST), fbo(color) {}

Vxgi::Vxgi(const std::filesystem::path& shaders)
    : m_inject(shaders / "vxgi_inject.comp"), m_mipmap(shaders / "vxgi_mipmap.comp"),
      m_anisoMipmap(shaders / "vxgi_aniso_mipmap.comp"),
      m_trace(shaders / "fullscreen.vert", shaders / "vxgi_trace.frag"),
      m_upsample(shaders / "fullscreen.vert", shaders / "vxgi_upsample.frag"),
      m_preview(shaders / "vxgi_preview.comp") {
    glCreateTextures(GL_TEXTURE_3D, 1, &m_radiance);
    ConfigureVolume(m_radiance, kSize, kMips);
}

Vxgi::~Vxgi() {
    glDeleteTextures(1, &m_radiance);
    glDeleteTextures(static_cast<GLsizei>(m_vxgiAniso.size()), m_vxgiAniso.data());
}

void Vxgi::AddProxy(glm::vec3 min, glm::vec3 max, glm::vec3 color, glm::vec3 emission, bool cylinder) {
    m_proxies.push_back({{min, cylinder ? 1.0F : 0.0F}, {max, 0}, {color, 0}, {emission, 0}});
}

void Vxgi::OnLevelRebuilt(const Game& game) {
    const MapGrid& grid = game.Grid();
    m_mapCells = {grid.CellsX(), grid.CellsZ()};
    m_tileSize = grid.TileSize();
    const auto min = grid.Min();
    const auto max = grid.Max();
    float bottom = -1.0F;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const auto& tile = grid.At({x, z});
            if (tile.kind != TileKind::Void) bottom = std::min(bottom, tile.height - 0.1F);
        }
    }
    const float top = std::max(bottom + 4.4F, max.y + 2.2F);
    m_origin = {min.x, bottom, min.z};
    m_extent = {max.x - min.x, top - bottom, max.z - min.z};
    OnResetHistory();
    m_columns.clear();
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    constexpr float empty[4]{};
    for (int mip = 0; mip < kMips; ++mip) {
        glClearTexImage(m_radiance, mip, GL_RGBA, GL_FLOAT, empty);
    }
    for (const GLuint texture : m_vxgiAniso) {
        if (texture == 0) continue;
        for (int mip = 0; mip < kMips - 1; ++mip) {
            glClearTexImage(texture, mip, GL_RGBA, GL_FLOAT, empty);
        }
    }
}

void Vxgi::Inject(GLuint height, GLuint effects, GLuint terrainLayers, GLuint terrainColor,
                  const glm::vec3& sun, const ShadowMap& shadows, const ShadowSettings& shadowSettings,
                  const DynamicLights& lights, const VxgiSettings& settings, bool preview) {
    // One range per world XZ tile keeps the compute shader from scanning every proxy in empty columns.
    const int cols = std::max(1, m_mapCells.x);
    const int rows = std::max(1, m_mapCells.y);
    const glm::vec3 halfVoxel = 0.5F * m_extent / glm::vec3(kSize);
    m_columns.assign(static_cast<std::size_t>(cols * rows) * 2U, 0);
    for (int z = 0; z < rows; ++z) {
        for (int x = 0; x < cols; ++x) {
            const auto offset = static_cast<std::size_t>((z * cols + x) * 2);
            m_columns[offset] = static_cast<GLuint>(m_columns.size());
            const auto lo = m_origin + glm::vec3{static_cast<float>(x) * m_tileSize, 0.0F,
                                               static_cast<float>(z) * m_tileSize};
            for (const auto& proxy : m_proxies) {
                if (proxy.max.x + halfVoxel.x >= lo.x && proxy.minAndShape.x - halfVoxel.x <= lo.x + m_tileSize &&
                    proxy.max.z + halfVoxel.z >= lo.z && proxy.minAndShape.z - halfVoxel.z <= lo.z + m_tileSize) {
                    m_columns.push_back(static_cast<GLuint>(&proxy - m_proxies.data()));
                }
            }
            m_columns[offset + 1] = static_cast<GLuint>(m_columns.size()) - m_columns[offset];
        }
    }
    m_proxyBuffer.Upload(m_proxies.data(), sizeof(Proxy) * m_proxies.size());
    m_columnBuffer.Upload(m_columns.data(), sizeof(GLuint) * m_columns.size());
    m_proxyBuffer.Bind(6);
    m_columnBuffer.Bind(7);
    m_inject.Use();
    m_inject.SetVec3("uVolumeMin", m_origin);
    m_inject.SetVec3("uVolumeExtent", m_extent);
    glUniform2i(glGetUniformLocation(m_inject.Id(), "uMapCells"), cols, rows);
    m_inject.SetVec3("uSun", sun);
    shadows.ConfigureLighting(m_inject, shadowSettings);
    lights.Configure(m_inject);
    glBindTextureUnit(0, height);
    glBindTextureUnit(1, effects);
    glBindTextureUnit(4, terrainLayers);
    glBindTextureUnit(5, terrainColor);
    glBindImageTexture(0, m_radiance, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(kSize.x / 8, kSize.y / 4, kSize.z / 8);
    glMemoryBarrier(kImageBarrier);

    m_mipmap.Use();
    glBindTextureUnit(0, m_radiance);
    for (int mip = 1; mip < kMips; ++mip) {
        const glm::ivec3 extent = kSize >> mip;
        m_mipmap.SetInt("uSourceMip", mip - 1);
        glBindImageTexture(0, m_radiance, mip, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute((extent.x + 7) / 8, (extent.y + 3) / 4, (extent.z + 7) / 8);
        glMemoryBarrier(kImageBarrier);
    }
    m_directionalReady = settings.filter == VxgiFilter::Directional ||
                         (preview && settings.sliceSource >= VxgiSlice::PositiveX);
    if (m_directionalReady) {
        BuildDirectionalMips();
    } else if (m_vxgiAniso.front() != 0) {
        glDeleteTextures(static_cast<GLsizei>(m_vxgiAniso.size()), m_vxgiAniso.data());
        m_vxgiAniso.fill(0);
    }
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glBindTextures(0, 6, nullptr);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, 0);
    m_ready = true;
}

void Vxgi::BuildDirectionalMips() {
    if (m_vxgiAniso.front() == 0) {
        glCreateTextures(GL_TEXTURE_3D, static_cast<GLsizei>(m_vxgiAniso.size()), m_vxgiAniso.data());
        for (const GLuint texture : m_vxgiAniso) ConfigureVolume(texture, kSize >> 1, kMips - 1);
    }
    m_anisoMipmap.Use();
    for (int level = 0; level < kMips - 1; ++level) {
        const glm::ivec3 extent = kSize >> (level + 1);
        m_anisoMipmap.SetInt("uSourceMip", std::max(0, level - 1));
        for (std::size_t face = 0; face < m_vxgiAniso.size(); ++face) {
            const GLuint texture = m_vxgiAniso[face];
            m_anisoMipmap.SetInt("uFace", static_cast<int>(face));
            glBindTextureUnit(0, level == 0 ? m_radiance : texture);
            glBindImageTexture(0, texture, level, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
            glDispatchCompute((extent.x + 7) / 8, (extent.y + 3) / 4, (extent.z + 3) / 4);
        }
        glMemoryBarrier(kImageBarrier);
    }
}

double Vxgi::TextureMiB() const {
    return VolumeMiB(0) + (m_vxgiAniso.front() ? static_cast<double>(m_vxgiAniso.size()) * VolumeMiB(1) : 0.0);
}

void Vxgi::Trace(GLuint vao, GLuint colorFbo, const GBuffer& geometry, glm::ivec2 size,
                 const glm::mat4& viewProjection, glm::vec3 eye, const VxgiSettings& settings, int samplePhase) {
    if (!m_ready) return;
    const glm::ivec2 extent = glm::max(size / 2, glm::ivec2{1});
    if (!m_traceTarget || m_traceTarget->size != extent) {
        m_traceTarget = std::make_unique<TraceTarget>(extent);
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glBindVertexArray(vao);
    geometry.BindSamples();
    glBindFramebuffer(GL_FRAMEBUFFER, m_traceTarget->fbo.Id());
    glViewport(0, 0, extent.x, extent.y);
    m_trace.Use();
    m_trace.SetMat4("uInvViewProjection", glm::inverse(viewProjection));
    m_trace.SetVec3("uVolumeMin", m_origin);
    m_trace.SetVec3("uVolumeExtent", m_extent);
    m_trace.SetVec3("uEye", eye);
    m_trace.SetInt("uSamplePhase", samplePhase);
    m_trace.SetVec4("uTrace", {settings.diffuse, settings.specular, settings.distance, settings.normalOffset});
    const bool aniso = settings.filter == VxgiFilter::Directional && m_directionalReady;
    m_trace.SetInt("uVxgiDirectional", aniso);
    glBindTextureUnit(0, m_radiance);
    if (aniso) glBindTextures(1, static_cast<GLsizei>(m_vxgiAniso.size()), m_vxgiAniso.data());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_FRAMEBUFFER, colorFbo);
    glViewport(0, 0, size.x, size.y);
    if (!settings.viewOnly) {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE);
    }
    m_upsample.Use();
    m_upsample.SetInt("uViewOnly", settings.viewOnly);
    glBindTextureUnit(0, m_traceTarget->color.Id());
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
    glBindTextureUnit(0, 0);
    if (aniso) glBindTextures(1, static_cast<GLsizei>(m_vxgiAniso.size()), nullptr);
    geometry.UnbindSamples();
    glBindVertexArray(0);
}

void Vxgi::Preview(const VxgiSettings& settings) const {
    if (!m_ready || (settings.sliceSource >= VxgiSlice::PositiveX && !m_directionalReady)) return;
    m_preview.Use();
    m_preview.SetInt("uLayer", settings.slice);
    const int face = static_cast<int>(settings.sliceSource) - static_cast<int>(VxgiSlice::PositiveX);
    const int firstMip = face >= 0 ? 1 : 0;
    const int lastMip = settings.sliceSource == VxgiSlice::SharedBase ? 0 : kMips - 1;
    const int mip = std::clamp(settings.mip, firstMip, lastMip);
    m_preview.SetInt("uMip", mip - firstMip);
    m_preview.SetInt("uWorldMip", mip);
    glBindTextureUnit(0, face >= 0 ? m_vxgiAniso[static_cast<std::size_t>(face)] : m_radiance);
    glBindImageTexture(0, m_slice.Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glDispatchCompute(32, 16, 1);
    glMemoryBarrier(kImageBarrier);
    glBindTextureUnit(0, 0);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
}
