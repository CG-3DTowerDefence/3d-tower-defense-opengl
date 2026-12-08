#include "Vxgi.h"

#include "DynamicLights.h"
#include "ShadowMap.h"

#include <algorithm>

namespace {
constexpr glm::ivec3 kSize{128, 32, 64};
constexpr int kMips = 6;
constexpr int kColumns = 16 * 8;
constexpr GLbitfield kImageBarrier = GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT;

void ConfigureVolume(GLuint texture, glm::ivec3 size, int levels) {
    glTextureStorage3D(texture, levels, GL_RGBA16F, size.x, size.y, size.z);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAX_LEVEL, levels - 1);
    for (const GLenum axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) {
        glTextureParameteri(texture, axis, GL_CLAMP_TO_BORDER);
    }
    constexpr float border[4]{};
    glTextureParameterfv(texture, GL_TEXTURE_BORDER_COLOR, border);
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
    glCreateBuffers(1, &m_proxyBuffer);
    glCreateBuffers(1, &m_columnBuffer);
}

Vxgi::~Vxgi() {
    glDeleteBuffers(1, &m_columnBuffer);
    glDeleteBuffers(1, &m_proxyBuffer);
    glDeleteTextures(1, &m_radiance);
    glDeleteTextures(static_cast<GLsizei>(m_vxgiAniso.size()), m_vxgiAniso.data());
}

void Vxgi::AddProxy(glm::vec3 min, glm::vec3 max, glm::vec3 color, glm::vec3 emission, bool cylinder) {
    m_proxies.push_back({{min, cylinder ? 1.0F : 0.0F}, {max, 0}, {color, 0}, {emission, 0}});
}

void Vxgi::Inject(glm::vec3 origin, GLuint height, GLuint effects, GLuint terrainLayers, GLuint terrainColor,
                  const glm::vec3& sun, const ShadowMap& shadows, const ShadowSettings& shadowSettings,
                  const DynamicLights& lights, const VxgiSettings& settings, bool preview) {
    m_origin = origin;
    // One range per world XZ tile keeps the compute shader from scanning every proxy in empty columns.
    m_columns.assign(kColumns * 2, 0);
    for (int z = 0; z < 8; ++z) {
        for (int x = 0; x < 16; ++x) {
            const auto offset = static_cast<std::size_t>((z * 16 + x) * 2);
            m_columns[offset] = static_cast<GLuint>(m_columns.size());
            const auto lo = origin + glm::vec3{static_cast<float>(x), 0, static_cast<float>(z)};
            for (const auto& proxy : m_proxies) {
                if (proxy.max.x >= lo.x && proxy.minAndShape.x <= lo.x + 1.0F &&
                    proxy.max.z >= lo.z && proxy.minAndShape.z <= lo.z + 1.0F) {
                    m_columns.push_back(static_cast<GLuint>(&proxy - m_proxies.data()));
                }
            }
            m_columns[offset + 1] = static_cast<GLuint>(m_columns.size()) - m_columns[offset];
        }
    }
    glNamedBufferData(m_proxyBuffer, static_cast<GLsizeiptr>(sizeof(Proxy) * std::max<std::size_t>(1, m_proxies.size())),
                      m_proxies.empty() ? nullptr : m_proxies.data(), GL_STREAM_DRAW);
    glNamedBufferData(m_columnBuffer, static_cast<GLsizeiptr>(sizeof(GLuint) * m_columns.size()), m_columns.data(), GL_STREAM_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, m_proxyBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, m_columnBuffer);
    m_inject.Use();
    m_inject.SetVec3("uVolumeMin", origin);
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
                 const glm::mat4& viewProjection, glm::vec3 eye, const VxgiSettings& settings) {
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
    m_trace.SetVec3("uEye", eye);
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
