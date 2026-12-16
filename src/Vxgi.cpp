#include "Vxgi.h"

#include "DynamicLights.h"
#include "Game.h"
#include "ShadowMap.h"

#include <algorithm>
#include <cmath>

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
    m_terrainOrigin = {min.x, min.z};
    float bottom = -1.0F;
    for (int z = 0; z < grid.CellsZ(); ++z) {
        for (int x = 0; x < grid.CellsX(); ++x) {
            const auto& tile = grid.At({x, z});
            if (tile.kind != TileKind::Void) bottom = std::min(bottom, tile.height - 0.1F);
        }
    }
    float top = std::max(bottom + 4.4F, max.y + 2.2F);
    float padWest = 0.0F;
    float padEast = 0.0F;
    float padNorth = 0.0F;
    float padSouth = 0.0F;
    if (game.Level().defaultAtmosphere.preset == AtmospherePreset::NeonRainNight) {
        // Expand voxel domain around the rooftop board so near-ring neon towers, skybridge arch,
        // and tenement facades inject colored bounce light without diluting board voxel density.
        padWest = 3.5F * m_tileSize;
        padEast = 3.5F * m_tileSize;
        padNorth = 4.5F * m_tileSize;
        padSouth = 0.5F * m_tileSize;
        top = std::max(top, 6.2F);
    } else if (game.Level().defaultAtmosphere.preset == AtmospherePreset::TidalDam) {
        // Expand voxel domain over Iberia coastal seawalls, sluice gates, bioluminescent reefs,
        // viaduct arches, and the lighthouse foundation for warm-gold vs. cyan indirect bounce.
        padWest = 4.5F * m_tileSize;
        padEast = 4.5F * m_tileSize;
        padNorth = 9.5F * m_tileSize;
        padSouth = 1.0F * m_tileSize;
        top = std::max(top, 7.5F);
    } else if (game.Level().defaultAtmosphere.preset == AtmospherePreset::DuskRuins) {
        // Expand voxel domain over Yan Shanshu plank railings, bronze censers, inner terrace stone dikes,
        // arch bridge, flying-eave pavilions, and north "Shi" ritual screen / armillary archway for warm cinnabar-gold bounce.
        padWest = 5.5F * m_tileSize;
        padEast = 5.5F * m_tileSize;
        padNorth = 13.0F * m_tileSize;
        padSouth = 1.0F * m_tileSize;
        top = std::max(top, 11.5F);
    } else if (game.Level().defaultAtmosphere.preset == AtmospherePreset::FrozenTundra) {
        // Expand voxel domain over Sami shaman hearth braziers, near silver firs, standing echo monoliths,
        // and the northern Cresson resonance ring landmark for warm amber vs. cyan-violet indirect bounce.
        padWest = 6.5F * m_tileSize;
        padEast = 6.5F * m_tileSize;
        padNorth = 13.5F * m_tileSize;
        padSouth = 1.5F * m_tileSize;
        top = std::max(top, 13.5F);
    } else if (game.Level().defaultAtmosphere.preset == AtmospherePreset::ClearDaylight) {
        // Expand voxel domain over Rhine Lab orbital deck, stepped-back research domes, glass skybridges,
        // and space elevator launch base for warm amber/crimson/azure indirect bounce on retro ceramic hulls.
        padWest = 10.0F * m_tileSize;
        padEast = 10.0F * m_tileSize;
        padNorth = 18.0F * m_tileSize;
        padSouth = 2.0F * m_tileSize;
        top = std::max(top, 15.0F);
    }
    m_origin = {min.x - padWest, bottom, min.z - padNorth};
    m_extent = {(max.x - min.x) + padWest + padEast, top - bottom, (max.z - min.z) + padNorth + padSouth};
    m_columnCells = {
        std::max(1, static_cast<int>(std::ceil(m_extent.x / std::max(m_tileSize, 0.25F)))),
        std::max(1, static_cast<int>(std::ceil(m_extent.z / std::max(m_tileSize, 0.25F)))),
    };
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
    // One range per XZ column keeps the compute shader from scanning every proxy in empty columns.
    const int mapCols = std::max(1, m_mapCells.x);
    const int mapRows = std::max(1, m_mapCells.y);
    const int colCols = std::max(1, m_columnCells.x);
    const int colRows = std::max(1, m_columnCells.y);
    const glm::vec2 colStep{m_extent.x / static_cast<float>(colCols),
                            m_extent.z / static_cast<float>(colRows)};
    const glm::vec3 halfVoxel = 0.5F * m_extent / glm::vec3(kSize);
    const float volMinY = m_origin.y - halfVoxel.y;
    const float volMaxY = m_origin.y + m_extent.y + halfVoxel.y;
    m_columns.assign(static_cast<std::size_t>(colCols * colRows) * 2U, 0);
    for (int z = 0; z < colRows; ++z) {
        for (int x = 0; x < colCols; ++x) {
            const auto offset = static_cast<std::size_t>((z * colCols + x) * 2);
            m_columns[offset] = static_cast<GLuint>(m_columns.size());
            const float loX = m_origin.x + static_cast<float>(x) * colStep.x;
            const float loZ = m_origin.z + static_cast<float>(z) * colStep.y;
            for (const auto& proxy : m_proxies) {
                if (proxy.max.y >= volMinY && proxy.minAndShape.y <= volMaxY &&
                    proxy.max.x + halfVoxel.x >= loX && proxy.minAndShape.x - halfVoxel.x <= loX + colStep.x &&
                    proxy.max.z + halfVoxel.z >= loZ && proxy.minAndShape.z - halfVoxel.z <= loZ + colStep.y) {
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
    glUniform2f(glGetUniformLocation(m_inject.Id(), "uTerrainMin"), m_terrainOrigin.x, m_terrainOrigin.y);
    m_inject.SetFloat("uTerrainCellSize", m_tileSize);
    glUniform2i(glGetUniformLocation(m_inject.Id(), "uMapCells"), mapCols, mapRows);
    glUniform2i(glGetUniformLocation(m_inject.Id(), "uColumnCells"), colCols, colRows);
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
