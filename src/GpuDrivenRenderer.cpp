#include "GpuDrivenRenderer.h"
#include "ImageDecode.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <map>
#include <utility>

namespace {

std::vector<unsigned char> NormalizeToArraySize(const DecodedImage<unsigned char>& img, int targetSize) {
    if (img.width == targetSize && img.height == targetSize) {
        return img.rgba;
    }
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
    ReleaseAssetResources();
}

void GpuDrivenRenderer::ReleaseAssetResources() {
    for (int i = 0; i < kStatsRingSize; ++i) {
        if (m_statsFences[i] != nullptr) {
            glDeleteSync(m_statsFences[i]);
            m_statsFences[i] = nullptr;
        }
        if (m_statsReadback[i] != 0) {
            if (m_statsMapped[i] != nullptr) {
                glUnmapNamedBuffer(m_statsReadback[i]);
                m_statsMapped[i] = nullptr;
            }
            glDeleteBuffers(1, &m_statsReadback[i]);
            m_statsReadback[i] = 0;
        }
    }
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
    delBuf(m_drawCmdBuffer);
    delBuf(m_visibleIndexBuffer);
    delBuf(m_pass2CmdBuffer);
    delBuf(m_pass2VisibleIndexBuffer);
    delBuf(m_retestIndexBuffer);
    delBuf(m_retestDispatchBuffer);
    delBuf(m_statsBuffer);
    delTex(m_baseColorArray);
    delTex(m_normalArray);
    delTex(m_mrArray);
    delTex(m_emissiveArray);
    if (m_vao != 0) {
        glDeleteVertexArrays(1, &m_vao);
        m_vao = 0;
    }
    m_instanceCapacity = 0U;
}

void GpuDrivenRenderer::ResetAssets() {
    ReleaseAssetResources();
    m_stagingVertices.clear();
    m_stagingIndices.clear();
    m_stagingBaseColor.clear();
    m_stagingNormal.clear();
    m_stagingMr.clear();
    m_stagingEmissive.clear();
    m_submeshes.clear();
    m_materials.clear();
    m_assets.fill(AssetRange{});
    m_dynamicAssets.clear();
    m_frameInstances.clear();
    m_submeshCounts.clear();
    m_submeshShadowCounts.clear();
    m_shadowCursor.clear();
    m_cpuCmds.clear();
    m_cpuShadowCmds.clear();
    m_cpuShadowIndices.clear();
    m_frameShadowInstanceCount = 0U;
    m_hasFrozenPlanes = false;
    m_hasFrozenCull = false;
    m_frozenInstanceCount = 0U;
    m_pass2Dispatched = false;
    m_needsRetest = false;
    m_statsDirty = false;
    m_ready = false;
    m_frameObjectCount = 0;
    m_stats = {};
    m_statsFrames = {};
    m_statsWriteSlot = 0;
    m_lastStatsSerial = m_frameSerial;
}

GpuDrivenRenderer::AssetRange GpuDrivenRenderer::RegisterAssetInternal(
    const StaticModel& model, const std::filesystem::path& imageDirectory) {
    if (m_ready || model.Vertices().empty() || model.Indices().empty() || model.Parts().empty()) {
        return {};
    }
    const auto baseVertex = static_cast<std::int32_t>(m_stagingVertices.size());
    const auto baseIndex = static_cast<std::uint32_t>(m_stagingIndices.size());

    m_stagingVertices.insert(m_stagingVertices.end(), model.Vertices().begin(), model.Vertices().end());
    m_stagingIndices.insert(m_stagingIndices.end(), model.Indices().begin(), model.Indices().end());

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
        glm::vec3 min = model.BoundsMax();
        glm::vec3 max = model.BoundsMin();
        for (std::size_t i = part.firstIndex; i < part.firstIndex + part.indexCount; ++i) {
            const auto& p = model.Vertices()[model.Indices()[i]].position;
            min = glm::min(min, p);
            max = glm::max(max, p);
        }
        sm.localCenter = (min + max) * 0.5F;
        sm.localHalfExtent = (max - min) * 0.5F;
        m_submeshes.push_back(sm);
    }
    return AssetRange{firstSubmesh, static_cast<std::uint32_t>(m_submeshes.size()) - firstSubmesh};
}

void GpuDrivenRenderer::RegisterAsset(StaticAssetId id, const StaticModel& model,
                                      const std::filesystem::path& imageDirectory) {
    const AssetRange range = RegisterAssetInternal(model, imageDirectory);
    if (range.submeshCount > 0U) {
        m_assets[static_cast<std::size_t>(id)] = range;
    }
}

std::uint32_t GpuDrivenRenderer::RegisterDynamicAsset(const StaticModel& model,
                                                      const std::filesystem::path& imageDirectory) {
    const AssetRange range = RegisterAssetInternal(model, imageDirectory);
    if (range.submeshCount == 0U) {
        return kInvalidDynamicAsset;
    }
    const auto handle = static_cast<std::uint32_t>(m_dynamicAssets.size());
    m_dynamicAssets.push_back(range);
    return handle;
}

GLuint GpuDrivenRenderer::UploadTextureArray(const std::vector<std::vector<unsigned char>>& layers,
                                             GLenum internalFormat, std::array<unsigned char, 4> fallbackPixel) {
    const GLsizei layerCount = std::max<GLsizei>(1, static_cast<GLsizei>(layers.size()));
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex);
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

    m_baseColorArray = UploadTextureArray(m_stagingBaseColor, GL_SRGB8_ALPHA8, {255, 255, 255, 255});
    m_normalArray = UploadTextureArray(m_stagingNormal, GL_RGBA8, {128, 128, 255, 255});
    m_mrArray = UploadTextureArray(m_stagingMr, GL_RGBA8, {255, 255, 255, 255});
    m_emissiveArray = UploadTextureArray(m_stagingEmissive, GL_SRGB8_ALPHA8, {0, 0, 0, 255});

    const auto cmdBytes = static_cast<GLsizeiptr>(m_submeshes.size() * sizeof(DrawElementsIndirectCommand));
    glCreateBuffers(1, &m_drawCmdBuffer);
    glNamedBufferStorage(m_drawCmdBuffer, cmdBytes, nullptr, 0);

    glCreateBuffers(1, &m_pass2CmdBuffer);
    glNamedBufferStorage(m_pass2CmdBuffer, cmdBytes, nullptr, 0);

    const CullStatsGpu zeroStats{};
    glCreateBuffers(1, &m_statsBuffer);
    glNamedBufferStorage(m_statsBuffer, sizeof(CullStatsGpu), &zeroStats, GL_DYNAMIC_STORAGE_BIT);
    constexpr std::array<GLuint, 3> emptyDispatch{0, 1, 1};
    glCreateBuffers(1, &m_retestDispatchBuffer);
    glNamedBufferStorage(m_retestDispatchBuffer, sizeof(emptyDispatch), emptyDispatch.data(), 0);

    // Step 13B: 3-frame persistently-mapped coherent ring buffer for zero-stall async stats readback.
    constexpr GLbitfield kReadFlags = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    for (int i = 0; i < kStatsRingSize; ++i) {
        glCreateBuffers(1, &m_statsReadback[i]);
        glNamedBufferStorage(m_statsReadback[i], sizeof(CullStatsGpu), &zeroStats, kReadFlags);
        m_statsMapped[i] = static_cast<const CullStatsGpu*>(
            glMapNamedBufferRange(m_statsReadback[i], 0, sizeof(CullStatsGpu), kReadFlags));
        m_statsFences[i] = nullptr;
    }

    m_submeshCounts.resize(m_submeshes.size(), 0U);
    m_submeshShadowCounts.resize(m_submeshes.size(), 0U);
    m_shadowCursor.resize(m_submeshes.size(), 0U);
    m_cpuCmds.resize(m_submeshes.size());
    m_cpuShadowCmds.resize(m_submeshes.size());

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

void GpuDrivenRenderer::ReserveInstances(std::size_t submeshInstanceCount) {
    m_frameInstances.reserve(submeshInstanceCount);
    m_cpuShadowIndices.reserve(submeshInstanceCount);
    if (m_ready && submeshInstanceCount > 0U) {
        EnsureCapacity(submeshInstanceCount);
    }
}

bool GpuDrivenRenderer::HasAsset(StaticAssetId id) const {
    return m_ready && m_assets[static_cast<std::size_t>(id)].submeshCount > 0;
}

bool GpuDrivenRenderer::HasDynamicAsset(std::uint32_t handle) const {
    return m_ready && handle < m_dynamicAssets.size() && m_dynamicAssets[handle].submeshCount > 0U;
}

void GpuDrivenRenderer::EnsureCapacity(std::size_t instanceCount) {
    const std::size_t needed = std::max<std::size_t>(instanceCount, 256U);
    if (needed <= m_instanceCapacity) {
        return;
    }
    std::size_t newCap = std::max<std::size_t>(m_instanceCapacity * 2U, 512U);
    while (newCap < needed) {
        newCap *= 2U;
    }
    auto del = [](GLuint& b) {
        if (b != 0) {
            glDeleteBuffers(1, &b);
            b = 0;
        }
    };
    del(m_visibleIndexBuffer);
    del(m_pass2VisibleIndexBuffer);
    del(m_retestIndexBuffer);

    const auto idxBytes = static_cast<GLsizeiptr>(newCap * sizeof(std::uint32_t));
    glCreateBuffers(1, &m_visibleIndexBuffer);
    glNamedBufferStorage(m_visibleIndexBuffer, idxBytes, nullptr, 0);

    glCreateBuffers(1, &m_pass2VisibleIndexBuffer);
    glNamedBufferStorage(m_pass2VisibleIndexBuffer, idxBytes, nullptr, 0);

    glCreateBuffers(1, &m_retestIndexBuffer);
    glNamedBufferStorage(m_retestIndexBuffer, idxBytes, nullptr, 0);

    m_instanceCapacity = newCap;
    m_hasFrozenCull = false;
}

void GpuDrivenRenderer::OnResetHistory() {
    BeginFrame();
    m_hasFrozenPlanes = false;
    m_hasFrozenCull = false;
    m_needsRetest = false;
    m_lastStatsSerial = m_frameSerial;
    m_stats = {};
}

void GpuDrivenRenderer::BeginFrame() {
    ++m_frameSerial;
    m_frameInstances.clear();
    std::fill(m_submeshCounts.begin(), m_submeshCounts.end(), 0U);
    std::fill(m_submeshShadowCounts.begin(), m_submeshShadowCounts.end(), 0U);
    m_frameShadowInstanceCount = 0U;
    m_frameObjectCount = 0;
    m_pass2Dispatched = false;
    m_needsRetest = false;
    m_statsDirty = false;
}

void GpuDrivenRenderer::SubmitRange(const AssetRange& range, const glm::mat4& model, const glm::mat4& prevModel,
                                    const glm::vec3& colorTint, float hitFlash,
                                    const glm::vec3& emissiveOverride, std::uint32_t flags) {
    const glm::vec3 axisX = glm::abs(glm::vec3(model[0]));
    const glm::vec3 axisY = glm::abs(glm::vec3(model[1]));
    const glm::vec3 axisZ = glm::abs(glm::vec3(model[2]));
    const bool castsShadow = (flags & kFlagNoShadow) == 0U;
    float emissiveMode = 0.0F;
    if ((flags & kFlagEmissiveScale) != 0U) {
        emissiveMode = 2.0F;
    } else if ((flags & kFlagEmissiveReplace) != 0U) {
        emissiveMode = 1.0F;
    }

    ++m_frameObjectCount;
    for (std::uint32_t i = 0; i < range.submeshCount; ++i) {
        const std::uint32_t smId = range.firstSubmesh + i;
        const auto& sm = m_submeshes[smId];
        const glm::vec3 worldCenter = glm::vec3(model * glm::vec4(sm.localCenter, 1.0F));
        const glm::vec3 half = axisX * sm.localHalfExtent.x + axisY * sm.localHalfExtent.y +
                               axisZ * sm.localHalfExtent.z + glm::vec3{0.0001F};

        GpuInstanceInput inst;
        inst.model = model;
        inst.prevModel = prevModel;
        inst.worldSphere = {worldCenter, glm::length(half)};
        inst.worldHalfExtent = {half, 0.0F};
        inst.colorTint = {colorTint, hitFlash};
        inst.emissiveOverride = {emissiveOverride, emissiveMode};
        inst.submeshId = smId;
        inst.materialId = sm.materialId;
        inst.flags = flags;
        m_frameInstances.push_back(inst);
        ++m_submeshCounts[smId];
        if (castsShadow) {
            ++m_submeshShadowCounts[smId];
        }
    }
}

void GpuDrivenRenderer::SubmitInstance(StaticAssetId id, const glm::mat4& model, const glm::mat4& prevModel,
                                       const glm::vec3& colorTint, float hitFlash,
                                       const glm::vec3& emissiveOverride, std::uint32_t flags) {
    if (!HasAsset(id)) {
        return;
    }
    SubmitRange(m_assets[static_cast<std::size_t>(id)], model, prevModel, colorTint, hitFlash,
                emissiveOverride, flags);
}

void GpuDrivenRenderer::SubmitDynamicInstance(std::uint32_t handle, const glm::mat4& model, const glm::mat4& prevModel,
                                              const glm::vec3& colorTint, float hitFlash,
                                              const glm::vec3& emissiveOverride, std::uint32_t flags) {
    if (!HasDynamicAsset(handle)) {
        return;
    }
    SubmitRange(m_dynamicAssets[handle], model, prevModel, colorTint, hitFlash, emissiveOverride, flags);
}

std::array<glm::vec4, 6> GpuDrivenRenderer::ExtractFrustumPlanes(const glm::mat4& vp) {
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

void GpuDrivenRenderer::PollAsyncStats() {
    // Non-blocking poll (0 ns timeout) across the 3-slot persistent ring buffer: ZERO CPU-GPU stall!
    for (int offset = 0; offset < kStatsRingSize; ++offset) {
        const int slot = (m_statsWriteSlot + offset) % kStatsRingSize;
        const auto& frame = m_statsFrames[slot];
        if (m_statsFences[slot] == nullptr || m_frameSerial - frame.frame < 2) {
            continue;
        }
        const GLenum status = glClientWaitSync(m_statsFences[slot], 0, 0);
        if (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED) {
            if (m_statsMapped[slot] != nullptr && frame.frame > m_lastStatsSerial) {
                const auto& counts = *m_statsMapped[slot];
                const int visible = static_cast<int>(counts.visiblePass1 + counts.visiblePass2);
                m_stats.totalObjectInstances = frame.objects;
                m_stats.totalSubmeshInstances = frame.submeshes;
                m_stats.staticDrawCalls = frame.drawCalls;
                m_stats.frustumCulledInstances = static_cast<int>(counts.frustumCulled);
                m_stats.occlusionCulledInstances = static_cast<int>(counts.occludedPass1 - counts.visiblePass2);
                m_stats.visibleSubmeshInstances = visible;
                m_stats.pass2VisibleInstances = static_cast<int>(counts.visiblePass2);
                m_stats.cullRatioPercent = 100.0F * static_cast<float>(frame.submeshes - visible) /
                                          static_cast<float>(frame.submeshes);
                m_lastStatsSerial = frame.frame;
            }
            glDeleteSync(m_statsFences[slot]);
            m_statsFences[slot] = nullptr;
        }
    }
}

void GpuDrivenRenderer::UploadAndCullPass1(const glm::mat4& unjitteredViewProj,
                                           const glm::mat4& prevUnjitteredViewProj,
                                           const HiZPyramid& prevHiZ,
                                           const GpuDrivenSettings& settings) {
    if (!m_ready) {
        return;
    }

    PollAsyncStats();

    const std::size_t totalSubInst = m_frameInstances.size();
    if (totalSubInst == 0) {
        m_stats = {};
        return;
    }

    EnsureCapacity(totalSubInst);

    // Always upload instance transforms and unculled shadow buckets so shadows & moving animations stay live.
    // Instances flagged with kFlagNoShadow are skipped from the shadow command/index buffers.
    std::uint32_t runningBase = 0U;
    std::uint32_t runningShadowBase = 0U;
    for (std::size_t s = 0; s < m_submeshes.size(); ++s) {
        const auto& sm = m_submeshes[s];
        m_cpuCmds[s] = DrawElementsIndirectCommand{
            sm.indexCount, 0U, sm.firstIndex, sm.baseVertex, runningBase
        };
        m_cpuShadowCmds[s] = DrawElementsIndirectCommand{
            sm.indexCount, m_submeshShadowCounts[s], sm.firstIndex, sm.baseVertex, runningShadowBase
        };
        m_shadowCursor[s] = runningShadowBase;
        runningBase += m_submeshCounts[s];
        runningShadowBase += m_submeshShadowCounts[s];
    }
    m_frameShadowInstanceCount = runningShadowBase;
    m_cpuShadowIndices.resize(runningShadowBase);
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(totalSubInst); ++i) {
        if ((m_frameInstances[i].flags & kFlagNoShadow) != 0U) {
            continue;
        }
        const std::uint32_t smId = m_frameInstances[i].submeshId;
        m_cpuShadowIndices[m_shadowCursor[smId]++] = i;
    }

    m_instanceBuffer.Upload(m_frameInstances.data(), totalSubInst * sizeof(GpuInstanceInput));
    if (runningShadowBase > 0U) {
        m_shadowCmdBuffer.Upload(m_cpuShadowCmds.data(), m_cpuShadowCmds.size() * sizeof(DrawElementsIndirectCommand));
        m_shadowIndexBuffer.Upload(m_cpuShadowIndices.data(), runningShadowBase * sizeof(std::uint32_t));
    }

    // When Freeze Cull Frustum is checked, keep the exact frozen Pass 1 culled set (frustum + Hi-Z occlusion)
    // so the user can fly around and visually inspect culled pockets behind high-ground walls/pillars!
    if (settings.freezeCullFrustum && m_hasFrozenCull && m_frozenInstanceCount == totalSubInst) {
        m_stats.staticDrawCalls = 1;
        return;
    }

    const auto commandBytes = m_cpuCmds.size() * sizeof(DrawElementsIndirectCommand);
    m_cullCommandTemplate.Upload(m_cpuCmds.data(), commandBytes);
    // These two buffers are GPU outputs; seed them with ordered GPU copies.
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    glCopyNamedBufferSubData(m_cullCommandTemplate.Id(), m_drawCmdBuffer, 0, 0, static_cast<GLsizeiptr>(commandBytes));
    glCopyNamedBufferSubData(m_cullCommandTemplate.Id(), m_pass2CmdBuffer, 0, 0, static_cast<GLsizeiptr>(commandBytes));

    const std::uint32_t zero = 0U;
    glClearNamedBufferData(m_statsBuffer, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);

    if (!settings.freezeCullFrustum || !m_hasFrozenPlanes) {
        m_frozenPlanes = ExtractFrustumPlanes(unjitteredViewProj);
        m_hasFrozenPlanes = true;
    }

    const bool useOcclusion = settings.occlusionCulling && prevHiZ.IsValid();
    m_needsRetest = useOcclusion && !settings.freezeCullFrustum;
    if (useOcclusion) {
        glClearNamedBufferSubData(m_retestDispatchBuffer, GL_R32UI, 0, sizeof(zero), GL_RED_INTEGER, GL_UNSIGNED_INT, &zero);
    }
    m_cullShader.Use();
    m_cullShader.SetInt("uPass", 1);
    m_cullShader.SetVec4Array("uFrustumPlanes", m_frozenPlanes.data(), 6);
    m_cullShader.SetMat4("uOcclusionViewProj", prevUnjitteredViewProj);
    glUniform1ui(glGetUniformLocation(m_cullShader.Id(), "uInstanceCount"),
                 static_cast<GLuint>(totalSubInst));
    m_cullShader.SetInt("uEnableFrustum", settings.frustumCulling ? 1 : 0);
    m_cullShader.SetInt("uEnableOcclusion", useOcclusion ? 1 : 0);
    m_cullShader.SetInt("uHiZMaxMip", useOcclusion ? (prevHiZ.MipCount() - 1) : -1);

    if (useOcclusion) {
        glBindTextureUnit(0, prevHiZ.Texture());
    }
    m_instanceBuffer.Bind(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_drawCmdBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_visibleIndexBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_statsBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, m_retestIndexBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, m_retestDispatchBuffer);

    const GLuint groups = static_cast<GLuint>((totalSubInst + 63U) / 64U);
    glDispatchCompute(groups, 1U, 1U);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);

    if (useOcclusion) {
        glBindTextureUnit(0, 0);
    }
    for (GLuint b = 0; b <= 5; ++b) {
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, b, 0);
    }
    glUseProgram(0);

    m_hasFrozenCull = true;
    m_frozenInstanceCount = totalSubInst;
    m_statsDirty = true;
    m_currentDrawCalls = m_needsRetest ? 2 : 1;
}

void GpuDrivenRenderer::CullPass2(const glm::mat4& viewProj, const HiZPyramid& currHiZ) {
    if (!m_needsRetest || !currHiZ.IsValid()) {
        return;
    }

    m_cullShader.Use();
    m_cullShader.SetInt("uPass", 2);
    m_cullShader.SetMat4("uOcclusionViewProj", viewProj);
    m_cullShader.SetInt("uEnableOcclusion", 1);
    m_cullShader.SetInt("uHiZMaxMip", currHiZ.MipCount() - 1);

    glBindTextureUnit(0, currHiZ.Texture());
    m_instanceBuffer.Bind(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, m_pass2CmdBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_pass2VisibleIndexBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, m_statsBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, m_retestIndexBuffer);

    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, m_retestDispatchBuffer);
    glDispatchComputeIndirect(0);
    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, 0);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);

    glBindTextureUnit(0, 0);
    for (GLuint b = 0; b <= 4; ++b) {
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, b, 0);
    }
    glUseProgram(0);
    m_pass2Dispatched = true;
}

void GpuDrivenRenderer::CommitStatsReadback() {
    if (!m_ready || !m_statsDirty) {
        return;
    }
    // PollAsyncStats retires the slot once its result is at least two frames old.
    if (m_statsFences[m_statsWriteSlot] != nullptr) {
        return;
    }
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);
    glCopyNamedBufferSubData(m_statsBuffer, m_statsReadback[m_statsWriteSlot], 0, 0, sizeof(CullStatsGpu));
    m_statsFences[m_statsWriteSlot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    m_statsFrames[m_statsWriteSlot] = {m_frameSerial, m_frameObjectCount,
                                     static_cast<int>(m_frameInstances.size()), m_currentDrawCalls};
    m_statsWriteSlot = (m_statsWriteSlot + 1) % kStatsRingSize;
    m_statsDirty = false;
}

void GpuDrivenRenderer::DrawGeometryInternal(GLuint cmdBuffer, GLuint indexBuffer,
                                             const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                             const glm::mat4& prevViewProj, float normalStrength,
                                             float rainWetness, float animationTime) const {
    if (!m_ready || m_frameInstances.empty()) {
        return;
    }
    m_meshShader.Use();
    m_meshShader.SetMat4("uViewProjection", viewProjection);
    m_meshShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_meshShader.SetMat4("uPrevViewProj", prevViewProj);
    m_meshShader.SetFloat("uNormalStrength", normalStrength);
    m_meshShader.SetFloat("uRainWetness", rainWetness);
    m_meshShader.SetFloat("uAnimationTime", animationTime);

    glBindTextureUnit(7, m_baseColorArray);
    glBindTextureUnit(8, m_normalArray);
    glBindTextureUnit(9, m_mrArray);
    glBindTextureUnit(10, m_emissiveArray);

    m_instanceBuffer.Bind(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_materialBuffer);

    glVertexArrayVertexBuffer(m_vao, 1, indexBuffer, 0, sizeof(std::uint32_t));
    glBindVertexArray(m_vao);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, cmdBuffer);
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

void GpuDrivenRenderer::DrawGeometryPass1(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                          const glm::mat4& prevViewProj, float normalStrength,
                                          float rainWetness, float animationTime) const {
    DrawGeometryInternal(m_drawCmdBuffer, m_visibleIndexBuffer, viewProjection, unjitteredViewProj,
                         prevViewProj, normalStrength, rainWetness, animationTime);
}

void GpuDrivenRenderer::DrawGeometryPass2(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                          const glm::mat4& prevViewProj, float normalStrength,
                                          float rainWetness, float animationTime) const {
    if (!m_pass2Dispatched) {
        return;
    }
    DrawGeometryInternal(m_pass2CmdBuffer, m_pass2VisibleIndexBuffer, viewProjection, unjitteredViewProj,
                         prevViewProj, normalStrength, rainWetness, animationTime);
}

void GpuDrivenRenderer::DrawShadow(const glm::mat4& lightViewProj) const {
    if (!m_ready || m_frameShadowInstanceCount == 0U) {
        return;
    }
    m_shadowShader.Use();
    m_shadowShader.SetMat4("uViewProjection", lightViewProj);

    m_instanceBuffer.Bind(0);
    glVertexArrayVertexBuffer(m_vao, 1, m_shadowIndexBuffer.Id(), 0, sizeof(std::uint32_t));
    glBindVertexArray(m_vao);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, m_shadowCmdBuffer.Id());
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr,
                                static_cast<GLsizei>(m_submeshes.size()), 0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
}
