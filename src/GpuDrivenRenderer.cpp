#include "GpuDrivenRenderer.h"
#include "ImageDecode.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <map>
#include <utility>

namespace {

glm::vec4 ComputeBoundingSphere(const StaticModel& model) {
    const glm::vec3 center = 0.5F * (model.BoundsMin() + model.BoundsMax());
    float maxDist2 = 0.0F;
    for (const auto& v : model.Vertices()) {
        const glm::vec3 d = v.position - center;
        maxDist2 = std::max(maxDist2, glm::dot(d, d));
    }
    return {center, std::max(std::sqrt(maxDist2), 0.1F)};
}

std::vector<unsigned char> NormalizeToArraySize(const DecodedImage<unsigned char>& img, int targetSize) {
    if (img.width == targetSize && img.height == targetSize) {
        return img.rgba;
    }
    // Defensive bilinear resample if any external texture is not 256x256.
    std::vector<unsigned char> out(static_cast<std::size_t>(targetSize) * targetSize * 4U);
    for (int y = 0; y < targetSize; ++y) {
        const float fy = (static_cast<float>(y) + 0.5F) * static_cast<float>(img.height) / static_cast<float>(targetSize) - 0.5F;
        const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, img.height - 1);
        const int y1 = std::min(y0 + 1, img.height - 1);
        const float wy = std::clamp(fy - static_cast<float>(y0), 0.0F, 1.0F);
        for (int x = 0; x < targetSize; ++x) {
            const float fx = (static_cast<float>(x) + 0.5F) * static_cast<float>(img.width) / static_cast<float>(targetSize) - 0.5F;
            const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, img.width - 1);
            const int x1 = std::min(x0 + 1, img.width - 1);
            const float wx = std::clamp(fx - static_cast<float>(x0), 0.0F, 1.0F);
            const std::size_t dst = (static_cast<std::size_t>(y) * targetSize + x) * 4U;
            const std::size_t i00 = (static_cast<std::size_t>(y0) * img.width + x0) * 4U;
            const std::size_t i10 = (static_cast<std::size_t>(y0) * img.width + x1) * 4U;
            const std::size_t i01 = (static_cast<std::size_t>(y1) * img.width + x0) * 4U;
            const std::size_t i11 = (static_cast<std::size_t>(y1) * img.width + x1) * 4U;
            for (int c = 0; c < 4; ++c) {
                const float top = static_cast<float>(img.rgba[i00 + c]) * (1.0F - wx) + static_cast<float>(img.rgba[i10 + c]) * wx;
                const float bot = static_cast<float>(img.rgba[i01 + c]) * (1.0F - wx) + static_cast<float>(img.rgba[i11 + c]) * wx;
                out[dst + c] = static_cast<unsigned char>(std::clamp(std::lround(top * (1.0F - wy) + bot * wy), 0L, 255L));
            }
        }
    }
    return out;
}

} // namespace

GpuDrivenRenderer::GpuDrivenRenderer(const std::filesystem::path& shaderDir)
    : m_cullShader(shaderDir / "gpu_cull.comp"),
      m_meshShader(shaderDir / "mdi_mesh.vert", shaderDir / "mdi_mesh.frag"),
      m_shadowShader(shaderDir / "mdi_shadow.vert", shaderDir / "shadow_depth.frag") {}

GpuDrivenRenderer::~GpuDrivenRenderer() {
    auto delBuf = [](GLuint& id) {
        if (id != 0) {
            glDeleteBuffers(1, &id);
            id = 0;
        }
    };
    auto delTex = [](GLuint& id) {
        if (id != 0) {
            glDeleteTextures(1, &id);
            id = 0;
        }
    };
    delBuf(m_vbo);
    delBuf(m_ebo);
    delBuf(m_materialBuffer);
    delBuf(m_instanceBuffer);
    delBuf(m_drawCmdBuffer);
    delBuf(m_visibleIndexBuffer);
    delBuf(m_shadowCmdBuffer);
    delBuf(m_shadowIndexBuffer);
    delBuf(m_statsBuffer);
    delTex(m_baseColorArray);
    delTex(m_normalArray);
    delTex(m_mrArray);
    delTex(m_emissiveArray);
    if (m_vao != 0) {
        glDeleteVertexArrays(1, &m_vao);
        m_vao = 0;
    }
}

void GpuDrivenRenderer::RegisterAsset(StaticAssetId id, const StaticModel& model,
                                      const std::filesystem::path& imageDirectory) {
    if (m_ready || model.Vertices().empty() || model.Indices().empty() || model.Parts().empty()) {
        return;
    }
    const auto baseVertex = static_cast<std::int32_t>(m_stagingVertices.size());
    const auto baseIndex = static_cast<std::uint32_t>(m_stagingIndices.size());
    const glm::vec4 localSphere = ComputeBoundingSphere(model);

    m_stagingVertices.insert(m_stagingVertices.end(), model.Vertices().begin(), model.Vertices().end());
    m_stagingIndices.insert(m_stagingIndices.end(), model.Indices().begin(), model.Indices().end());

    // Cache decoded layer index per (channel, imageIndex) within this asset to avoid duplicate layers.
    std::map<std::pair<MaterialChannel, int>, std::int32_t> localLayerCache;
    auto pushLayer = [&](MaterialChannel channel, int imageIdx,
                         std::vector<std::vector<unsigned char>>& staging) -> std::int32_t {
        if (imageIdx < 0 || static_cast<std::size_t>(imageIdx) >= model.Images().size()) {
            return -1;
        }
        const auto key = std::make_pair(channel, imageIdx);
        if (const auto it = localLayerCache.find(key); it != localLayerCache.end()) {
            return it->second;
        }
        auto decoded = DecodeMaterialImage(model.Images()[static_cast<std::size_t>(imageIdx)], imageDirectory);
        if (!decoded) {
            std::cerr << "GpuDrivenRenderer: failed to decode image " << imageIdx << '\n';
            localLayerCache[key] = -1;
            return -1;
        }
        const auto layerIndex = static_cast<std::int32_t>(staging.size());
        staging.push_back(NormalizeToArraySize(decoded, kTexSize));
        localLayerCache[key] = layerIndex;
        return layerIndex;
    };

    const auto firstSubmesh = static_cast<std::uint32_t>(m_submeshes.size());
    for (const auto& part : model.Parts()) {
        const auto matId = static_cast<std::uint32_t>(m_materials.size());
        GpuMaterial mat;
        mat.baseColorFactor = part.factors.baseColor;
        mat.emissiveAndStrength = glm::vec4{part.factors.emissiveColor, part.factors.emissiveStrength};
        mat.pbrParams = {part.factors.metallic, part.factors.roughness,
                         part.factors.normalScale, part.factors.occlusionStrength};
        mat.texLayers = {
            pushLayer(BaseColor, part.textures[BaseColor].image, m_stagingBaseColor),
            pushLayer(NormalMap, part.textures[NormalMap].image, m_stagingNormal),
            pushLayer(MetallicRoughness, part.textures[MetallicRoughness].image, m_stagingMr),
            pushLayer(Emissive, part.textures[Emissive].image, m_stagingEmissive),
        };
        m_materials.push_back(mat);

        SubmeshInfo sm;
        sm.indexCount = static_cast<std::uint32_t>(part.indexCount);
        sm.firstIndex = baseIndex + static_cast<std::uint32_t>(part.firstIndex);
        sm.baseVertex = baseVertex;
        sm.materialId = matId;
        sm.localSphere = localSphere;
        m_submeshes.push_back(sm);
    }
    m_assets[static_cast<std::size_t>(id)] = AssetRange{
        firstSubmesh, static_cast<std::uint32_t>(m_submeshes.size()) - firstSubmesh
    };
}

GLuint GpuDrivenRenderer::UploadTextureArray(const std::vector<std::vector<unsigned char>>& layers,
                                             GLenum internalFormat, std::array<unsigned char, 4> fallbackPixel) {
    const GLsizei layerCount = std::max<GLsizei>(1, static_cast<GLsizei>(layers.size()));
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex);
    // Pure OpenGL 4.5 Core: 256x256xN immutable 2D texture array with 9 full mipmap levels.
    glTextureStorage3D(tex, kTexMipLevels, internalFormat, kTexSize, kTexSize, layerCount);
    if (layers.empty()) {
        std::vector<unsigned char> fill(static_cast<std::size_t>(kTexSize) * kTexSize * 4U);
        for (std::size_t i = 0; i < fill.size(); i += 4U) {
            fill[i + 0] = fallbackPixel[0];
            fill[i + 1] = fallbackPixel[1];
            fill[i + 2] = fallbackPixel[2];
            fill[i + 3] = fallbackPixel[3];
        }
        glTextureSubImage3D(tex, 0, 0, 0, 0, kTexSize, kTexSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, fill.data());
    } else {
        for (GLsizei z = 0; z < layerCount; ++z) {
            glTextureSubImage3D(tex, 0, 0, 0, z, kTexSize, kTexSize, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                                layers[static_cast<std::size_t>(z)].data());
        }
    }
    glGenerateTextureMipmap(tex);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return tex;
}

void GpuDrivenRenderer::Finalize() {
    if (m_ready || m_submeshes.empty()) {
        return;
    }

    glCreateVertexArrays(1, &m_vao);
    glCreateBuffers(1, &m_vbo);
    glCreateBuffers(1, &m_ebo);
    glNamedBufferStorage(m_vbo,
                         static_cast<GLsizeiptr>(m_stagingVertices.size() * sizeof(StaticVertex)),
                         m_stagingVertices.data(), 0);
    glNamedBufferStorage(m_ebo,
                         static_cast<GLsizeiptr>(m_stagingIndices.size() * sizeof(std::uint32_t)),
                         m_stagingIndices.data(), 0);

    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, sizeof(StaticVertex));
    glVertexArrayElementBuffer(m_vao, m_ebo);

    // Per-vertex attributes (binding 0)
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, position));
    glVertexArrayAttribFormat(m_vao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, color));
    glVertexArrayAttribFormat(m_vao, 2, 3, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, normal));
    glVertexArrayAttribFormat(m_vao, 5, 2, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, uv));
    glVertexArrayAttribFormat(m_vao, 8, 4, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, tangent));
    for (const GLuint attr : {0U, 1U, 2U, 5U, 8U}) {
        glVertexArrayAttribBinding(m_vao, attr, 0);
        glEnableVertexArrayAttrib(m_vao, attr);
    }

    // Per-instance visible index attribute (binding 1, divisor = 1) -> pure OpenGL 4.5 Core baseInstance indexing!
    glVertexArrayAttribIFormat(m_vao, 9, 1, GL_UNSIGNED_INT, 0);
    glVertexArrayAttribBinding(m_vao, 9, 1);
    glVertexArrayBindingDivisor(m_vao, 1, 1);
    glEnableVertexArrayAttrib(m_vao, 9);

    glCreateBuffers(1, &m_materialBuffer);
    glNamedBufferStorage(m_materialBuffer,
                         static_cast<GLsizeiptr>(m_materials.size() * sizeof(GpuMaterial)),
                         m_materials.data(), 0);

    // Upload the 4 pure OpenGL 4.5 Core GL_TEXTURE_2D_ARRAYs (256x256, 9 mip levels).
    m_baseColorArray = UploadTextureArray(m_stagingBaseColor, GL_SRGB8_ALPHA8, {255, 255, 255, 255});
    m_normalArray = UploadTextureArray(m_stagingNormal, GL_RGBA8, {128, 128, 255, 255});
    m_mrArray = UploadTextureArray(m_stagingMr, GL_RGBA8, {255, 255, 255, 255});
    m_emissiveArray = UploadTextureArray(m_stagingEmissive, GL_SRGB8_ALPHA8, {0, 0, 0, 255});

    const auto cmdBytes = static_cast<GLsizeiptr>(m_submeshes.size() * sizeof(DrawElementsIndirectCommand));
    glCreateBuffers(1, &m_drawCmdBuffer);
    glNamedBufferStorage(m_drawCmdBuffer, cmdBytes, nullptr, GL_DYNAMIC_STORAGE_BIT);

    glCreateBuffers(1, &m_shadowCmdBuffer);
    glNamedBufferStorage(m_shadowCmdBuffer, cmdBytes, nullptr, GL_DYNAMIC_STORAGE_BIT);

    const std::uint32_t zero = 0U;
    glCreateBuffers(1, &m_statsBuffer);
    glNamedBufferStorage(m_statsBuffer, sizeof(std::uint32_t), &zero, GL_DYNAMIC_STORAGE_BIT);

    m_submeshCounts.resize(m_submeshes.size(), 0U);
    m_cpuCmds.resize(m_submeshes.size());
    m_cpuShadowCmds.resize(m_submeshes.size());

    // Free CPU staging memory now that Mega-Buffer & Texture2DArrays live on GPU.
    m_stagingVertices.clear();
    m_stagingVertices.shrink_to_fit();
    m_stagingIndices.clear();
    m_stagingIndices.shrink_to_fit();
    m_stagingBaseColor.clear();
    m_stagingBaseColor.shrink_to_fit();
    m_stagingNormal.clear();
    m_stagingNormal.shrink_to_fit();
    m_stagingMr.clear();
    m_stagingMr.shrink_to_fit();
    m_stagingEmissive.clear();
    m_stagingEmissive.shrink_to_fit();

    EnsureCapacity(512);
    m_ready = true;
}

bool GpuDrivenRenderer::HasAsset(StaticAssetId id) const {
    return m_ready && m_assets[static_cast<std::size_t>(id)].submeshCount > 0;
}

void GpuDrivenRenderer::EnsureCapacity(std::size_t instanceCount) {
    const std::size_t needed = std::max<std::size_t>(instanceCount, 256U);
    if (needed <= m_instanceCapacity && m_instanceBuffer != 0) {
        return;
    }
    std::size_t newCap = std::max<std::size_t>(m_instanceCapacity * 2U, 512U);
    while (newCap < needed) {
        newCap *= 2U;
    }
    if (m_instanceBuffer != 0) {
        glDeleteBuffers(1, &m_instanceBuffer);
    }
    if (m_visibleIndexBuffer != 0) {
        glDeleteBuffers(1, &m_visibleIndexBuffer);
    }
    if (m_shadowIndexBuffer != 0) {
        glDeleteBuffers(1, &m_shadowIndexBuffer);
    }

    glCreateBuffers(1, &m_instanceBuffer);
    glNamedBufferStorage(m_instanceBuffer,
                         static_cast<GLsizeiptr>(newCap * sizeof(GpuInstanceInput)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);

    glCreateBuffers(1, &m_visibleIndexBuffer);
    glNamedBufferStorage(m_visibleIndexBuffer,
                         static_cast<GLsizeiptr>(newCap * sizeof(std::uint32_t)),
                         nullptr, 0);

    glCreateBuffers(1, &m_shadowIndexBuffer);
    glNamedBufferStorage(m_shadowIndexBuffer,
                         static_cast<GLsizeiptr>(newCap * sizeof(std::uint32_t)),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);

    m_instanceCapacity = newCap;
}

void GpuDrivenRenderer::BeginFrame() {
    m_frameInstances.clear();
    std::fill(m_submeshCounts.begin(), m_submeshCounts.end(), 0U);
    m_frameObjectCount = 0;
}

void GpuDrivenRenderer::SubmitInstance(StaticAssetId id, const glm::mat4& model, const glm::mat4& prevModel,
                                       const glm::vec3& colorTint, float hitFlash,
                                       const glm::vec3& emissiveOverride, std::uint32_t flags) {
    if (!HasAsset(id)) {
        return;
    }
    const auto& range = m_assets[static_cast<std::size_t>(id)];
    const float sx = glm::length(glm::vec3(model[0]));
    const float sy = glm::length(glm::vec3(model[1]));
    const float sz = glm::length(glm::vec3(model[2]));
    const float maxScale = std::max({sx, sy, sz, 1e-4F});

    ++m_frameObjectCount;
    for (std::uint32_t i = 0; i < range.submeshCount; ++i) {
        const std::uint32_t smId = range.firstSubmesh + i;
        const auto& sm = m_submeshes[smId];
        const glm::vec3 worldCenter = glm::vec3(model * glm::vec4(glm::vec3(sm.localSphere), 1.0F));
        const float worldRadius = sm.localSphere.w * maxScale;

        GpuInstanceInput inst;
        inst.model = model;
        inst.prevModel = prevModel;
        inst.worldSphere = {worldCenter, worldRadius};
        inst.colorTint = {colorTint, hitFlash};
        inst.emissiveOverride = {emissiveOverride, 0.0F};
        inst.submeshId = smId;
        inst.materialId = sm.materialId;
        inst.flags = flags;
        m_frameInstances.push_back(inst);
        ++m_submeshCounts[smId];
    }
}

std::array<glm::vec4, 6> GpuDrivenRenderer::ExtractFrustumPlanes(const glm::mat4& vp) {
    // Gribb-Hartmann extraction from column-major GLM matrix (rows are r0..r3).
    const glm::vec4 r0{vp[0][0], vp[1][0], vp[2][0], vp[3][0]};
    const glm::vec4 r1{vp[0][1], vp[1][1], vp[2][1], vp[3][1]};
    const glm::vec4 r2{vp[0][2], vp[1][2], vp[2][2], vp[3][2]};
    const glm::vec4 r3{vp[0][3], vp[1][3], vp[2][3], vp[3][3]};

    std::array<glm::vec4, 6> planes{{
        r3 + r0, // Left
        r3 - r0, // Right
        r3 + r1, // Bottom
        r3 - r1, // Top
        r3 + r2, // Near
        r3 - r2  // Far
    }};
    for (auto& p : planes) {
        const float len = glm::length(glm::vec3(p));
        if (len > 1e-6F) {
            p /= len;
        }
    }
    return planes;
}

void GpuDrivenRenderer::UploadAndCull(const glm::mat4& unjitteredViewProj, const GpuDrivenSettings& settings) {
    if (!m_ready) {
        return;
    }

    // Zero-stall readback of previous frame's GPU visible count before clearing for this frame.
    std::uint32_t prevVisible = 0U;
    glGetNamedBufferSubData(m_statsBuffer, 0, sizeof(std::uint32_t), &prevVisible);

    const std::size_t totalSubInst = m_frameInstances.size();
    m_stats.totalObjectInstances = m_frameObjectCount;
    m_stats.totalSubmeshInstances = static_cast<int>(totalSubInst);
    m_stats.staticDrawCalls = totalSubInst > 0 ? 1 : 0;
    m_stats.visibleSubmeshInstances = std::min(static_cast<int>(prevVisible), static_cast<int>(totalSubInst));
    m_stats.cullRatioPercent = totalSubInst > 0
        ? (100.0F * static_cast<float>(m_stats.totalSubmeshInstances - m_stats.visibleSubmeshInstances) /
           static_cast<float>(m_stats.totalSubmeshInstances))
        : 0.0F;

    if (totalSubInst == 0) {
        return;
    }

    EnsureCapacity(totalSubInst);

    // Build prefix-summed command buckets for both GPU-culled main pass and unculled shadow pass.
    std::uint32_t runningBase = 0U;
    std::vector<std::uint32_t> shadowCursor(m_submeshes.size(), 0U);
    for (std::size_t s = 0; s < m_submeshes.size(); ++s) {
        const auto& sm = m_submeshes[s];
        m_cpuCmds[s] = DrawElementsIndirectCommand{
            sm.indexCount, 0U, sm.firstIndex, sm.baseVertex, runningBase
        };
        m_cpuShadowCmds[s] = DrawElementsIndirectCommand{
            sm.indexCount, m_submeshCounts[s], sm.firstIndex, sm.baseVertex, runningBase
        };
        shadowCursor[s] = runningBase;
        runningBase += m_submeshCounts[s];
    }
    m_cpuShadowIndices.resize(totalSubInst);
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(totalSubInst); ++i) {
        const std::uint32_t smId = m_frameInstances[i].submeshId;
        m_cpuShadowIndices[shadowCursor[smId]++] = i;
    }

    glNamedBufferSubData(m_instanceBuffer, 0,
                         static_cast<GLsizeiptr>(totalSubInst * sizeof(GpuInstanceInput)),
                         m_frameInstances.data());
    glNamedBufferSubData(m_drawCmdBuffer, 0,
                         static_cast<GLsizeiptr>(m_cpuCmds.size() * sizeof(DrawElementsIndirectCommand)),
                         m_cpuCmds.data());
    glNamedBufferSubData(m_shadowCmdBuffer, 0,
                         static_cast<GLsizeiptr>(m_cpuShadowCmds.size() * sizeof(DrawElementsIndirectCommand)),
                         m_cpuShadowCmds.data());
    glNamedBufferSubData(m_shadowIndexBuffer, 0,
                         static_cast<GLsizeiptr>(totalSubInst * sizeof(std::uint32_t)),
                         m_cpuShadowIndices.data());

    const std::uint32_t zero = 0U;
    glClearNamedBufferData(m_statsBuffer, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);

    if (!settings.freezeCullFrustum || !m_hasFrozenPlanes) {
        m_frozenPlanes = ExtractFrustumPlanes(unjitteredViewProj);
        m_hasFrozenPlanes = true;
    }

    m_cullShader.Use();
    m_cullShader.SetVec4Array("uFrustumPlanes", m_frozenPlanes.data(), 6);
    glUniform1ui(glGetUniformLocation(m_cullShader.Id(), "uInstanceCount"),
                 static_cast<GLuint>(totalSubInst));
    m_cullShader.SetInt("uEnableCulling", settings.frustumCulling ? 1 : 0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_instanceBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_drawCmdBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_visibleIndexBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_statsBuffer);

    const GLuint groups = static_cast<GLuint>((totalSubInst + 63U) / 64U);
    glDispatchCompute(groups, 1U, 1U);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glUseProgram(0);
}

void GpuDrivenRenderer::DrawGeometry(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                     const glm::mat4& prevViewProj, float normalStrength) const {
    if (!m_ready || m_frameInstances.empty()) {
        return;
    }
    m_meshShader.Use();
    m_meshShader.SetMat4("uViewProjection", viewProjection);
    m_meshShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_meshShader.SetMat4("uPrevViewProj", prevViewProj);
    m_meshShader.SetFloat("uNormalStrength", normalStrength);

    glBindTextureUnit(7, m_baseColorArray);
    glBindTextureUnit(8, m_normalArray);
    glBindTextureUnit(9, m_mrArray);
    glBindTextureUnit(10, m_emissiveArray);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_instanceBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_materialBuffer);

    glVertexArrayVertexBuffer(m_vao, 1, m_visibleIndexBuffer, 0, sizeof(std::uint32_t));
    glBindVertexArray(m_vao);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_drawCmdBuffer);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr,
                                static_cast<GLsizei>(m_submeshes.size()), 0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindTextureUnit(7, 0);
    glBindTextureUnit(8, 0);
    glBindTextureUnit(9, 0);
    glBindTextureUnit(10, 0);
}

void GpuDrivenRenderer::DrawShadow(const glm::mat4& lightViewProj) const {
    if (!m_ready || m_frameInstances.empty()) {
        return;
    }
    m_shadowShader.Use();
    m_shadowShader.SetMat4("uViewProjection", lightViewProj);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, m_instanceBuffer);
    glVertexArrayVertexBuffer(m_vao, 1, m_shadowIndexBuffer, 0, sizeof(std::uint32_t));
    glBindVertexArray(m_vao);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_shadowCmdBuffer);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr,
                                static_cast<GLsizei>(m_submeshes.size()), 0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
}
