#include "SceneBackdrop.h"

#include "Game.h"
#include "PbrMaterial.h"
#include "StaticModel.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_inverse.hpp>

#include <algorithm>
#include <iostream>

SceneBackdrop::SceneBackdrop(const std::filesystem::path& shaderDir)
    : m_assetRoot(shaderDir.parent_path()),
      m_mdi(shaderDir),
      m_oceanShader(shaderDir / "backdrop_ocean.vert", shaderDir / "backdrop_ocean.frag") {}

void SceneBackdrop::OnResetHistory() {
    m_mdi.OnResetHistory();
    m_prevAnimTime = 0.0F;
    m_hasPrevAnimTime = false;
}

void SceneBackdrop::ClearAll() {
    m_mdi.ResetAssets();
    m_loadedPreset.reset();
    m_manifest = BackdropManifest{};
    m_assets.clear();
    m_instances.clear();
    m_oceanInstances.clear();
    m_areaLights.clear();
    m_spotLights.clear();
    m_pointLights.clear();
    m_prevAnimTime = 0.0F;
    m_hasPrevAnimTime = false;
}

void SceneBackdrop::OnLevelRebuilt(const Game& game) {
    const AtmospherePreset preset = game.Level().defaultAtmosphere.preset;
    const std::filesystem::path manifestPath = BackdropManifestPath(m_assetRoot, preset);

    if (m_loadedPreset.has_value() && *m_loadedPreset == preset && !m_manifest.Empty()) {
        // Same preset already loaded on GPU; only recompute board-anchored world transforms.
        ResolveForGrid(game.Grid());
        OnResetHistory();
        return;
    }

    ClearAll();

    BackdropManifest manifest;
    bool found = false;
    std::string error;
    if (!LoadBackdropManifestFile(manifestPath, manifest, &found, &error)) {
        std::cerr << "SceneBackdrop: failed to load " << manifestPath.u8string() << ": " << error << '\n';
        return;
    }
    if (!found || manifest.Empty()) {
        return;
    }

    m_manifest = std::move(manifest);
    std::vector<bool> assetNeedsMdi(m_manifest.assets.size(), false);
    for (const auto& inst : m_manifest.instances) {
        if (!inst.waterSurface && inst.assetIndex >= 0 &&
            static_cast<std::size_t>(inst.assetIndex) < assetNeedsMdi.size()) {
            assetNeedsMdi[static_cast<std::size_t>(inst.assetIndex)] = true;
        }
    }

    m_assets.reserve(m_manifest.assets.size());
    for (std::size_t assetIdx = 0; assetIdx < m_manifest.assets.size(); ++assetIdx) {
        const auto& entry = m_manifest.assets[assetIdx];
        LoadedAsset loaded;
        loaded.id = entry.id;
        const std::filesystem::path glbPath = m_assetRoot / std::filesystem::u8path(entry.path);
        StaticModel model;
        std::string loadErr;
        if (model.Load(glbPath, loadErr)) {
            if (assetNeedsMdi[assetIdx]) {
                loaded.mdiHandle = m_mdi.RegisterDynamicAsset(model, glbPath.parent_path());
            }
            loaded.mesh = std::make_unique<StaticMesh>(model, glbPath.parent_path());
            loaded.partCount = loaded.mesh->PartCount();
            loaded.localCenter = (model.BoundsMin() + model.BoundsMax()) * 0.5F;
            loaded.localHalfExtent = (model.BoundsMax() - model.BoundsMin()) * 0.5F;

            glm::vec3 albedoSum{0.0F};
            float albedoWeight = 0.0F;
            glm::vec3 emSum{0.0F};
            float emWeight = 0.0F;
            for (const auto& part : model.Parts()) {
                const float w = static_cast<float>(std::max<std::size_t>(1U, part.indexCount));
                const auto& f = part.factors;
                const float emMax = std::max({f.emissiveColor.r, f.emissiveColor.g, f.emissiveColor.b});
                if (emMax > 0.01F) {
                    emSum += (f.emissiveColor / emMax) * w;
                    emWeight += w;
                } else {
                    albedoSum += glm::vec3{f.baseColor} * w;
                    albedoWeight += w;
                }
            }
            if (albedoWeight > 0.0F) {
                loaded.proxyAlbedo = glm::clamp(albedoSum / albedoWeight, glm::vec3{0.05F}, glm::vec3{0.85F});
            }
            if (emWeight > 0.0F) {
                loaded.proxyEmissiveColor = glm::clamp(emSum / emWeight, glm::vec3{0.05F}, glm::vec3{1.0F});
            }
        } else {
            std::cerr << "SceneBackdrop: asset '" << entry.id << "' (" << glbPath.u8string()
                      << ") disabled: " << loadErr << '\n';
        }
        m_assets.push_back(std::move(loaded));
    }

    m_mdi.Finalize();
    ResolveForGrid(game.Grid());
    m_loadedPreset = preset;
}

void SceneBackdrop::ResolveForGrid(const MapGrid& grid) {
    const glm::vec3 gridMin = grid.Min();
    const glm::vec3 gridMax = grid.Max();
    m_boardBoundsMinMax = glm::vec4{gridMin.x, gridMin.z, gridMax.x, gridMax.z};

    m_instances.clear();
    m_oceanInstances.clear();
    m_instances.reserve(m_manifest.instances.size());
    std::size_t totalSubmeshInstances = 0U;

    for (const auto& spec : m_manifest.instances) {
        if (spec.assetIndex < 0 || static_cast<std::size_t>(spec.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(spec.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        ResolvedInstance inst;
        inst.assetIndex = spec.assetIndex;
        inst.mdiHandle = asset.mdiHandle;
        inst.model = BuildBackdropModelMatrix(grid, spec);
        inst.normalMatrix = glm::inverseTranspose(glm::mat3(inst.model));

        const glm::vec3 axisX = glm::abs(glm::vec3(inst.model[0]));
        const glm::vec3 axisY = glm::abs(glm::vec3(inst.model[1]));
        const glm::vec3 axisZ = glm::abs(glm::vec3(inst.model[2]));
        inst.worldCenter = glm::vec3(inst.model * glm::vec4(asset.localCenter, 1.0F));
        inst.worldHalfExtent = axisX * asset.localHalfExtent.x +
                               axisY * asset.localHalfExtent.y +
                               axisZ * asset.localHalfExtent.z;

        inst.colorTint = spec.colorTint;
        inst.hasEmissiveOverride = spec.hasEmissiveOverride;
        inst.emissiveOverride = spec.emissiveOverride;
        inst.pulseMode = spec.pulseMode;
        inst.pulsePhase = spec.pulsePhase;
        inst.castShadow = spec.castShadow;
        inst.vxgiProxy = spec.vxgiProxy;
        inst.vxgiEmissive = spec.vxgiEmissive;
        inst.waterSurface = spec.waterSurface;
        inst.waterStyle = spec.waterStyle;
        inst.vxgiAlbedo = asset.proxyAlbedo * inst.colorTint;
        if (inst.vxgiEmissive > 0.0F) {
            const glm::vec3 emColor = inst.hasEmissiveOverride ? inst.emissiveOverride : asset.proxyEmissiveColor;
            inst.vxgiEmissionBase = emColor * inst.vxgiEmissive;
            if (inst.hasEmissiveOverride) {
                inst.vxgiAlbedo = glm::mix(inst.vxgiAlbedo, emColor * 0.35F, 0.55F);
            }
        }

        if (inst.waterSurface) {
            m_oceanInstances.push_back(inst);
        } else {
            totalSubmeshInstances += static_cast<std::size_t>(std::max(1, asset.partCount));
            m_instances.push_back(inst);
        }
    }

    m_areaLights.clear();
    m_areaLights.reserve(m_manifest.areaLights.size());
    for (const auto& src : m_manifest.areaLights) {
        ResolvedAreaLight dst;
        dst.id = src.id;
        dst.center = ResolveBackdropPosition(grid, src.anchor, src.center);
        dst.halfWidth = src.halfWidth;
        dst.halfHeight = src.halfHeight;
        dst.color = src.color;
        dst.intensity = src.intensity;
        dst.range = src.range;
        dst.priority = src.priority;
        dst.twoSided = src.twoSided;
        dst.pulseMode = src.pulseMode;
        dst.pulsePhase = src.pulsePhase;
        m_areaLights.push_back(std::move(dst));
    }

    m_spotLights.clear();
    m_spotLights.reserve(m_manifest.spotLights.size());
    for (const auto& src : m_manifest.spotLights) {
        ResolvedSpotLight dst;
        dst.id = src.id;
        dst.position = ResolveBackdropPosition(grid, src.anchor, src.position);
        dst.direction = src.direction;
        dst.color = src.color;
        dst.intensity = src.intensity;
        dst.range = src.range;
        dst.innerConeDegrees = src.innerConeDegrees;
        dst.outerConeDegrees = src.outerConeDegrees;
        dst.castShadow = src.castShadow;
        dst.priority = src.priority;
        dst.sweepMode = src.sweepMode;
        dst.sweepSpeed = src.sweepSpeed;
        dst.sweepPhase = src.sweepPhase;
        dst.emitterOffset = src.emitterOffset;
        m_spotLights.push_back(std::move(dst));
    }

    m_pointLights.clear();
    m_pointLights.reserve(m_manifest.pointLights.size());
    for (const auto& src : m_manifest.pointLights) {
        ResolvedPointLight dst;
        dst.id = src.id;
        dst.position = ResolveBackdropPosition(grid, src.anchor, src.position);
        dst.color = src.color;
        dst.intensity = src.intensity;
        dst.range = src.range;
        dst.priority = src.priority;
        dst.pulseMode = src.pulseMode;
        dst.pulsePhase = src.pulsePhase;
        m_pointLights.push_back(std::move(dst));
    }

    // Pre-sort lights by descending priority once on rebuild so the hot render loop allocates zero memory.
    std::stable_sort(m_areaLights.begin(), m_areaLights.end(),
                     [](const ResolvedAreaLight& a, const ResolvedAreaLight& b) { return a.priority > b.priority; });
    std::stable_sort(m_spotLights.begin(), m_spotLights.end(),
                     [](const ResolvedSpotLight& a, const ResolvedSpotLight& b) { return a.priority > b.priority; });
    std::stable_sort(m_pointLights.begin(), m_pointLights.end(),
                     [](const ResolvedPointLight& a, const ResolvedPointLight& b) { return a.priority > b.priority; });

    // Pre-allocate MDI buffers during level rebuild so the per-frame render loop allocates zero heap memory.
    m_mdi.ReserveInstances(totalSubmeshInstances);
}

void SceneBackdrop::PrepareMdiFrame(float animationTime, const glm::mat4& unjitteredViewProj,
                                    const glm::mat4& prevUnjitteredViewProj, const HiZPyramid& prevHiZ,
                                    const GpuDrivenSettings& settings) {
    if (!MdiReady()) {
        return;
    }
    m_mdi.BeginFrame();
    for (const auto& inst : m_instances) {
        if (inst.mdiHandle == GpuDrivenRenderer::kInvalidDynamicAsset) {
            continue;
        }
        const float pulse = EvaluateBackdropPulse(inst.pulseMode, animationTime, inst.pulsePhase);
        std::uint32_t flags = inst.castShadow ? 0U : GpuDrivenRenderer::kFlagNoShadow;
        glm::vec3 emissive{0.0F};
        if (inst.hasEmissiveOverride) {
            flags |= GpuDrivenRenderer::kFlagEmissiveReplace;
            emissive = inst.emissiveOverride * pulse;
        } else if (inst.pulseMode != BackdropPulseMode::None) {
            flags |= GpuDrivenRenderer::kFlagEmissiveScale;
            emissive = glm::vec3{pulse};
        }
        m_mdi.SubmitDynamicInstance(inst.mdiHandle, inst.model, inst.model,
                                    inst.colorTint, 0.0F, emissive, flags);
    }
    m_mdi.UploadAndCullPass1(unjitteredViewProj, prevUnjitteredViewProj, prevHiZ, settings);
}

void SceneBackdrop::DrawMdiGeometryPass1(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                         const glm::mat4& prevViewProj, float normalStrength,
                                         float rainWetness, float animationTime) const {
    if (!MdiReady()) {
        return;
    }
    m_mdi.DrawGeometryPass1(viewProjection, unjitteredViewProj, prevViewProj, normalStrength,
                            rainWetness, animationTime);
}

void SceneBackdrop::CullMdiPass2(const glm::mat4& viewProj, const HiZPyramid& currHiZ) {
    if (!NeedsMdiRetest()) {
        return;
    }
    m_mdi.CullPass2(viewProj, currHiZ);
}

void SceneBackdrop::DrawMdiGeometryPass2(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                         const glm::mat4& prevViewProj, float normalStrength,
                                         float rainWetness, float animationTime) const {
    if (!MdiReady()) {
        return;
    }
    m_mdi.DrawGeometryPass2(viewProjection, unjitteredViewProj, prevViewProj, normalStrength,
                            rainWetness, animationTime);
}

void SceneBackdrop::CommitMdiStatsReadback() {
    if (!MdiReady()) {
        return;
    }
    m_mdi.CommitStatsReadback();
}

void SceneBackdrop::DrawMdiShadow(const glm::mat4& lightViewProj) const {
    if (!MdiReady()) {
        return;
    }
    m_mdi.DrawShadow(lightViewProj);
}

void SceneBackdrop::DrawLegacyOpaque(const Shader& shader, const MaterialLibrary& materials, bool pbr,
                                     float animationTime, int& outObjects, int& outSubmeshes, int& outDrawCalls,
                                     float rainWetness) const {
    if (m_instances.empty()) {
        return;
    }
    shader.SetFloat("uRainWetness", rainWetness);
    shader.SetFloat("uAnimationTime", animationTime);
    for (const auto& inst : m_instances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        const float pulse = EvaluateBackdropPulse(inst.pulseMode, animationTime, inst.pulsePhase);
        shader.SetMat4("uModel", inst.model);
        shader.SetMat4("uPrevModel", inst.model);
        shader.SetMat3("uNormalMatrix", inst.normalMatrix);
        shader.SetVec4("uTint", glm::vec4{inst.colorTint, 1.0F});
        asset.mesh->DrawMaterials(shader, materials, pbr,
                                  inst.hasEmissiveOverride ? &inst.emissiveOverride : nullptr,
                                  pulse);
        ++outObjects;
        outSubmeshes += asset.partCount;
        outDrawCalls += asset.partCount;
    }
    // Restore shader and material texture bindings cleanly for subsequent passes.
    shader.SetFloat("uRainWetness", 0.0F);
    shader.SetMat4("uModel", glm::mat4{1.0F});
    shader.SetMat4("uPrevModel", glm::mat4{1.0F});
    shader.SetMat3("uNormalMatrix", glm::mat3{1.0F});
    shader.SetVec4("uTint", glm::vec4{1.0F});
    if (pbr) {
        materials.Bind(shader, Surface::Stone);
    }
}

void SceneBackdrop::DrawLegacyShadow(const Shader& depthShader) const {
    if (m_instances.empty()) {
        return;
    }
    for (const auto& inst : m_instances) {
        if (!inst.castShadow) {
            continue;
        }
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        depthShader.SetMat4("uModel", inst.model);
        asset.mesh->Draw();
    }
    depthShader.SetMat4("uModel", glm::mat4{1.0F});
}

void SceneBackdrop::DrawOcean(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                              const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                              const glm::vec3& lightDirection, float animationTime,
                              float normalStrength, bool writeGBuffer, bool advanceHistory,
                              int* outObjects, int* outSubmeshes, int* outDrawCalls) {
    if (m_oceanInstances.empty()) {
        return;
    }

    const float prevAnimTime = (m_hasPrevAnimTime && animationTime >= m_prevAnimTime)
                                   ? m_prevAnimTime
                                   : animationTime;

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLint prevCullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &prevCullMode);

    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    m_oceanShader.Use();
    m_oceanShader.SetMat4("uViewProjection", viewProjection);
    m_oceanShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_oceanShader.SetMat4("uPrevViewProj", prevViewProj);
    m_oceanShader.SetVec3("uEye", eyePos);
    m_oceanShader.SetVec3("uLightDirection", lightDirection);
    m_oceanShader.SetFloat("uAnimationTime", animationTime);
    m_oceanShader.SetFloat("uPrevAnimationTime", prevAnimTime);
    m_oceanShader.SetVec4("uBoardBoundsMinMax", m_boardBoundsMinMax);
    m_oceanShader.SetFloat("uNormalStrength", normalStrength);
    m_oceanShader.SetInt("uWriteGBuffer", writeGBuffer ? 1 : 0);

    for (const auto& inst : m_oceanInstances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        m_oceanShader.SetMat4("uModel", inst.model);
        m_oceanShader.SetVec4("uColorTint", glm::vec4{inst.colorTint, 1.0F});
        m_oceanShader.SetInt("uWaterStyle", static_cast<int>(inst.waterStyle));
        if (asset.partCount > 0) {
            asset.mesh->DrawSubPartGeometry(0);
        } else {
            asset.mesh->Draw();
        }
        if (outObjects != nullptr) {
            ++(*outObjects);
        }
        if (outSubmeshes != nullptr) {
            ++(*outSubmeshes);
        }
        if (outDrawCalls != nullptr) {
            ++(*outDrawCalls);
        }
    }

    if (advanceHistory) {
        m_prevAnimTime = animationTime;
        m_hasPrevAnimTime = true;
    }

    glCullFace(static_cast<GLenum>(prevCullMode));
    if (prevCullFace == GL_FALSE) {
        glDisable(GL_CULL_FACE);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}
