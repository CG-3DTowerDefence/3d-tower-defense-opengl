#include "SceneBackdrop.h"

#include "Game.h"
#include "PbrMaterial.h"
#include "StaticModel.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <iostream>

SceneBackdrop::SceneBackdrop(const std::filesystem::path& shaderDir)
    : m_assetRoot(shaderDir.parent_path()),
      m_mdi(shaderDir),
      m_oceanShader(shaderDir / "backdrop_ocean.vert", shaderDir / "backdrop_ocean.frag"),
      m_foliageShader(shaderDir / "backdrop_foliage.vert", shaderDir / "backdrop_foliage.frag"),
      m_foliageShadowShader(shaderDir / "backdrop_foliage_shadow.vert", shaderDir / "backdrop_foliage_shadow.frag"),
      m_inkPeakShader(shaderDir / "backdrop_ink_peak.vert", shaderDir / "backdrop_ink_peak.frag"),
      m_cloudVeilShader(shaderDir / "backdrop_cloud_veil.vert", shaderDir / "backdrop_cloud_veil.frag"),
      m_stargateShader(shaderDir / "backdrop_stargate.vert", shaderDir / "backdrop_stargate.frag"),
      m_hologramShader(shaderDir / "backdrop_hologram.vert", shaderDir / "backdrop_hologram.frag") {}

void SceneBackdrop::OnResetHistory() {
    m_mdi.OnResetHistory();
    m_prevAnimTime = 0.0F;
    m_hasPrevAnimTime = false;
    m_prevFoliageAnimTime = 0.0F;
    m_hasPrevFoliageAnimTime = false;
}

void SceneBackdrop::ClearAll() {
    m_mdi.ResetAssets();
    m_loadedPreset.reset();
    m_manifest = BackdropManifest{};
    m_assets.clear();
    m_iris.reset();
    m_instances.clear();
    m_oceanInstances.clear();
    m_foliageInstances.clear();
    m_inkPeakInstances.clear();
    m_cloudVeilInstances.clear();
    m_stargateInstances.clear();
    m_hologramInstances.clear();
    m_areaLights.clear();
    m_spotLights.clear();
    m_pointLights.clear();
    m_prevAnimTime = 0.0F;
    m_hasPrevAnimTime = false;
    m_prevFoliageAnimTime = 0.0F;
    m_hasPrevFoliageAnimTime = false;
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
        const bool specialChannel = inst.waterSurface || inst.foliageSurface ||
                                    inst.inkPeakSurface || inst.cloudVeilSurface ||
                                    inst.stargateSurface || inst.hologramSurface;
        if (!specialChannel && inst.assetIndex >= 0 &&
            static_cast<std::size_t>(inst.assetIndex) < assetNeedsMdi.size()) {
            assetNeedsMdi[static_cast<std::size_t>(inst.assetIndex)] = true;
        }
    }

    m_assets.reserve(m_manifest.assets.size());
    for (std::size_t assetIdx = 0; assetIdx < m_manifest.assets.size(); ++assetIdx) {
        const auto& entry = m_manifest.assets[assetIdx];
        LoadedAsset loaded;
        loaded.id = entry.id;
        loaded.isHoloScreen = (entry.id.find("screen") != std::string::npos);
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
    m_iris.reset();
    m_boardBoundsMinMax = glm::vec4{gridMin.x, gridMin.z, gridMax.x, gridMax.z};

    m_instances.clear();
    m_oceanInstances.clear();
    m_foliageInstances.clear();
    m_inkPeakInstances.clear();
    m_cloudVeilInstances.clear();
    m_stargateInstances.clear();
    m_hologramInstances.clear();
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
        inst.foliageSurface = spec.foliageSurface;
        inst.inkPeakSurface = spec.inkPeakSurface;
        inst.cloudVeilSurface = spec.cloudVeilSurface;
        inst.stargateSurface = spec.stargateSurface;
        inst.stargateStyle = spec.stargateStyle;
        inst.veilStyle = spec.veilStyle;
        inst.hologramSurface = spec.hologramSurface;
        inst.holoStyle = spec.holoStyle;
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
        } else if (inst.foliageSurface) {
            m_foliageInstances.push_back(inst);
        } else if (inst.cloudVeilSurface) {
            m_cloudVeilInstances.push_back(inst);
        } else if (inst.stargateSurface) {
            m_stargateInstances.push_back(inst);
        } else if (inst.hologramSurface) {
            m_hologramInstances.push_back(inst);
        } else if (inst.inkPeakSurface) {
            m_inkPeakInstances.push_back(inst);
        } else {
            totalSubmeshInstances += static_cast<std::size_t>(std::max(1, asset.partCount));
            if (spec.asset == "dawn_iris") {
                m_iris = m_instances.size();
                m_irisBase = m_irisPrevious = inst.model;
            }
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

// A centred rotor: rotation leaves the circular bounds and shadow footprint intact.
void SceneBackdrop::UpdateIris(float time, float previousTime) {
    if (!m_iris) return;
    auto& iris = m_instances[*m_iris];
    const glm::vec3 axis{0.0F, 1.0F, 0.0F};
    iris.model = glm::rotate(m_irisBase, glm::radians(time), axis);
    m_irisPrevious = glm::rotate(m_irisBase, glm::radians(previousTime), axis);
    iris.normalMatrix = glm::inverseTranspose(glm::mat3(iris.model));
}

void SceneBackdrop::PrepareMdiFrame(float animationTime, const glm::mat4& unjitteredViewProj,
                                    const glm::mat4& prevUnjitteredViewProj, const HiZPyramid& prevHiZ,
                                    const GpuDrivenSettings& settings) {
    if (!MdiReady()) {
        return;
    }
    m_mdi.BeginFrame();
    const float pulseTime = (m_loadedPreset.has_value() && *m_loadedPreset == AtmospherePreset::FrozenTundra)
                                ? (animationTime * 0.45F)
                                : animationTime;
    for (const auto& inst : m_instances) {
        if (inst.mdiHandle == GpuDrivenRenderer::kInvalidDynamicAsset) {
            continue;
        }
        const float pulse = EvaluateBackdropPulse(inst.pulseMode, pulseTime, inst.pulsePhase);
        std::uint32_t flags = inst.castShadow ? 0U : GpuDrivenRenderer::kFlagNoShadow;
        glm::vec3 emissive{0.0F};
        if (inst.hasEmissiveOverride) {
            flags |= GpuDrivenRenderer::kFlagEmissiveReplace;
            emissive = inst.emissiveOverride * pulse;
        } else if (inst.pulseMode != BackdropPulseMode::None) {
            flags |= GpuDrivenRenderer::kFlagEmissiveScale;
            emissive = glm::vec3{pulse};
        }
        const auto& previous = m_iris && &inst == &m_instances[*m_iris] ? m_irisPrevious : inst.model;
        m_mdi.SubmitDynamicInstance(inst.mdiHandle, inst.model, previous,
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
    const float pulseTime = (m_loadedPreset.has_value() && *m_loadedPreset == AtmospherePreset::FrozenTundra)
                                ? (animationTime * 0.45F)
                                : animationTime;
    for (const auto& inst : m_instances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        const float pulse = EvaluateBackdropPulse(inst.pulseMode, pulseTime, inst.pulsePhase);
        shader.SetMat4("uModel", inst.model);
        shader.SetMat4("uPrevModel", m_iris && &inst == &m_instances[*m_iris] ? m_irisPrevious : inst.model);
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
    const bool polarWater = m_loadedPreset.has_value() && *m_loadedPreset == AtmospherePreset::FrozenTundra;
    m_oceanShader.SetInt("uPolarWater", polarWater ? 1 : 0);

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

void SceneBackdrop::DrawFoliage(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                                const glm::vec3& lightDirection, float animationTime,
                                float normalStrength, const MaterialLibrary& materials,
                                bool writeGBuffer, bool advanceHistory,
                                int* outObjects, int* outSubmeshes, int* outDrawCalls) {
    if (m_foliageInstances.empty()) {
        return;
    }

    const float prevAnimTime = (m_hasPrevFoliageAnimTime && animationTime >= m_prevFoliageAnimTime)
                                   ? m_prevFoliageAnimTime
                                   : animationTime;

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLint prevCullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &prevCullMode);

    m_foliageShader.Use();
    m_foliageShader.SetMat4("uViewProjection", viewProjection);
    m_foliageShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_foliageShader.SetMat4("uPrevViewProj", prevViewProj);
    m_foliageShader.SetVec3("uEye", eyePos);
    m_foliageShader.SetVec3("uLightDirection", lightDirection);
    m_foliageShader.SetFloat("uAnimationTime", animationTime);
    m_foliageShader.SetFloat("uPrevAnimationTime", prevAnimTime);
    m_foliageShader.SetFloat("uNormalStrength", normalStrength);
    m_foliageShader.SetInt("uWriteGBuffer", writeGBuffer ? 1 : 0);
    const bool polarFoliage = m_loadedPreset.has_value() && *m_loadedPreset == AtmospherePreset::FrozenTundra;

    for (const auto& inst : m_foliageInstances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        int foliageStyle = 0;
        if (polarFoliage) {
            foliageStyle = (asset.id.rfind("polar_flower", 0) == 0) ? 2 : 1;
        }
        m_foliageShader.SetInt("uFoliageStyle", foliageStyle);
        m_foliageShader.SetMat4("uModel", inst.model);
        m_foliageShader.SetMat3("uNormalMatrix", inst.normalMatrix);
        m_foliageShader.SetVec4("uTint", glm::vec4{inst.colorTint, 1.0F});

        for (int p = 0; p < asset.partCount; ++p) {
            const auto& partMat = asset.mesh->PartMaterial(p);
            const bool isLeafPart = partMat.factors.alphaCutoff > 0.0F;
            if (isLeafPart) {
                glDisable(GL_CULL_FACE);
            } else {
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
            }
            m_foliageShader.SetInt("uIsLeafPart", isLeafPart ? 1 : 0);
            materials.Bind(m_foliageShader, partMat);
            asset.mesh->DrawSubPartGeometry(p);
        }

        if (outObjects != nullptr) {
            ++(*outObjects);
        }
        if (outSubmeshes != nullptr) {
            *outSubmeshes += asset.partCount;
        }
        if (outDrawCalls != nullptr) {
            *outDrawCalls += asset.partCount;
        }
    }

    if (advanceHistory) {
        m_prevFoliageAnimTime = animationTime;
        m_hasPrevFoliageAnimTime = true;
    }

    glCullFace(static_cast<GLenum>(prevCullMode));
    if (prevCullFace == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}

void SceneBackdrop::DrawFoliageShadow(const glm::mat4& lightViewProj, float animationTime,
                                      const MaterialLibrary& materials) const {
    if (m_foliageInstances.empty()) {
        return;
    }

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLint prevCullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &prevCullMode);

    m_foliageShadowShader.Use();
    m_foliageShadowShader.SetMat4("uViewProjection", lightViewProj);
    m_foliageShadowShader.SetFloat("uAnimationTime", animationTime);

    for (const auto& inst : m_foliageInstances) {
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
        m_foliageShadowShader.SetMat4("uModel", inst.model);

        for (int p = 0; p < asset.partCount; ++p) {
            const auto& partMat = asset.mesh->PartMaterial(p);
            const bool isLeafPart = partMat.factors.alphaCutoff > 0.0F;
            if (isLeafPart) {
                glDisable(GL_CULL_FACE);
                m_foliageShadowShader.SetInt("uIsLeafPart", 1);
                materials.Bind(m_foliageShadowShader, partMat);
            } else {
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                m_foliageShadowShader.SetInt("uIsLeafPart", 0);
                m_foliageShadowShader.SetFloat("uAlphaCutoff", -1.0F);
                m_foliageShadowShader.SetVec4("uBaseColorFactor", partMat.factors.baseColor);
            }
            asset.mesh->DrawSubPartGeometry(p);
        }
    }

    glCullFace(static_cast<GLenum>(prevCullMode));
    if (prevCullFace == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}

void SceneBackdrop::DrawInkPeaks(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                 const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                                 const glm::vec3& lightDirection, const MaterialLibrary& materials,
                                 bool writeGBuffer, int* outObjects, int* outSubmeshes,
                                 int* outDrawCalls) const {
    if (m_inkPeakInstances.empty()) {
        return;
    }

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLint prevCullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &prevCullMode);

    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    m_inkPeakShader.Use();
    m_inkPeakShader.SetMat4("uViewProjection", viewProjection);
    m_inkPeakShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_inkPeakShader.SetMat4("uPrevViewProj", prevViewProj);
    m_inkPeakShader.SetVec3("uEye", eyePos);
    m_inkPeakShader.SetVec3("uLightDirection", lightDirection);
    m_inkPeakShader.SetVec4("uBoardBoundsMinMax", m_boardBoundsMinMax);
    m_inkPeakShader.SetInt("uWriteGBuffer", writeGBuffer ? 1 : 0);

    for (const auto& inst : m_inkPeakInstances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        m_inkPeakShader.SetMat4("uModel", inst.model);
        m_inkPeakShader.SetMat3("uNormalMatrix", inst.normalMatrix);
        m_inkPeakShader.SetVec4("uTint", glm::vec4{inst.colorTint, 1.0F});
        m_inkPeakShader.SetFloat("uPeakBaseY", inst.worldCenter.y - inst.worldHalfExtent.y);
        m_inkPeakShader.SetFloat("uPeakTopY", inst.worldCenter.y + inst.worldHalfExtent.y);

        for (int p = 0; p < asset.partCount; ++p) {
            const auto& partMat = asset.mesh->PartMaterial(p);
            m_inkPeakShader.SetInt("uPartIndex", p);
            materials.Bind(m_inkPeakShader, partMat);
            asset.mesh->DrawSubPartGeometry(p);
        }

        if (outObjects != nullptr) {
            ++(*outObjects);
        }
        if (outSubmeshes != nullptr) {
            *outSubmeshes += asset.partCount;
        }
        if (outDrawCalls != nullptr) {
            *outDrawCalls += asset.partCount;
        }
    }

    glCullFace(static_cast<GLenum>(prevCullMode));
    if (prevCullFace == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}

void SceneBackdrop::DrawCloudVeils(const glm::mat4& viewProjection, const glm::mat4& projection,
                                   const glm::vec3& eyePos, const glm::vec3& lightDirection,
                                   float animationTime, GLuint sceneDepthCopy) const {
    if (m_cloudVeilInstances.empty() || sceneDepthCopy == 0) {
        return;
    }

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevDepthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthMask);
    const GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLint prevSrcRgb = GL_SRC_ALPHA;
    GLint prevDstRgb = GL_ONE_MINUS_SRC_ALPHA;
    GLint prevSrcAlpha = GL_ONE;
    GLint prevDstAlpha = GL_ONE_MINUS_SRC_ALPHA;
    glGetIntegerv(GL_BLEND_SRC_RGB, &prevSrcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prevDstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prevSrcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prevDstAlpha);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glBindTextureUnit(5, sceneDepthCopy);

    m_cloudVeilShader.Use();
    m_cloudVeilShader.SetMat4("uViewProjection", viewProjection);
    m_cloudVeilShader.SetVec3("uEye", eyePos);
    m_cloudVeilShader.SetVec3("uLightDirection", lightDirection);
    m_cloudVeilShader.SetFloat("uAnimationTime", animationTime);
    m_cloudVeilShader.SetVec4("uBoardBoundsMinMax", m_boardBoundsMinMax);
    const bool polarMode = m_loadedPreset.has_value() && *m_loadedPreset == AtmospherePreset::FrozenTundra;
    const bool stratosphereMode = m_loadedPreset.has_value() && *m_loadedPreset == AtmospherePreset::ClearDaylight;
    m_cloudVeilShader.SetInt("uPolarMode", polarMode ? 1 : 0);
    m_cloudVeilShader.SetInt("uStratosphereMode", stratosphereMode ? 1 : 0);
    m_cloudVeilShader.SetFloat("uSoftDepthFade", stratosphereMode ? 3.8F : (polarMode ? 1.85F : 3.2F));
    glUniform2f(glGetUniformLocation(m_cloudVeilShader.Id(), "uProjZ"), projection[2][2], projection[3][2]);

    for (const auto& inst : m_cloudVeilInstances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        if (inst.veilStyle == BackdropVeilStyle::Aurora) {
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        } else {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        m_cloudVeilShader.SetMat4("uModel", inst.model);
        m_cloudVeilShader.SetVec4("uTint", glm::vec4{inst.colorTint, 1.0F});
        m_cloudVeilShader.SetInt("uVeilStyle", static_cast<int>(inst.veilStyle));

        for (int p = 0; p < asset.partCount; ++p) {
            m_cloudVeilShader.SetInt("uLayerIndex", p);
            asset.mesh->DrawSubPartGeometry(p);
        }
    }

    glBindTextureUnit(5, 0);
    glBlendFuncSeparate(static_cast<GLenum>(prevSrcRgb), static_cast<GLenum>(prevDstRgb),
                        static_cast<GLenum>(prevSrcAlpha), static_cast<GLenum>(prevDstAlpha));
    if (prevBlend == GL_TRUE) {
        glEnable(GL_BLEND);
    } else {
        glDisable(GL_BLEND);
    }
    if (prevCullFace == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glDepthMask(prevDepthMask);
    if (prevDepthTest == GL_TRUE) {
        glEnable(GL_DEPTH_TEST);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}

void SceneBackdrop::DrawStargates(const glm::mat4& viewProjection, const glm::mat4& unjitteredViewProj,
                                  const glm::mat4& prevViewProj, const glm::vec3& eyePos,
                                  const glm::vec3& lightDirection, float animationTime,
                                  bool writeGBuffer, int* outObjects, int* outSubmeshes,
                                  int* outDrawCalls) const {
    if (m_stargateInstances.empty()) {
        return;
    }

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLint prevCullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &prevCullMode);

    glDisable(GL_CULL_FACE);

    m_stargateShader.Use();
    m_stargateShader.SetMat4("uViewProjection", viewProjection);
    m_stargateShader.SetMat4("uUnjitteredViewProj", unjitteredViewProj);
    m_stargateShader.SetMat4("uPrevViewProj", prevViewProj);
    m_stargateShader.SetVec3("uEye", eyePos);
    m_stargateShader.SetVec3("uLightDirection", lightDirection);
    m_stargateShader.SetFloat("uAnimationTime", animationTime);
    m_stargateShader.SetInt("uWriteGBuffer", writeGBuffer ? 1 : 0);

    for (const auto& inst : m_stargateInstances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        m_stargateShader.SetMat4("uModel", inst.model);
        m_stargateShader.SetMat3("uNormalMatrix", inst.normalMatrix);
        m_stargateShader.SetVec4("uColorTint", glm::vec4{inst.colorTint, 1.0F});
        m_stargateShader.SetInt("uStargateStyle", static_cast<int>(inst.stargateStyle));

        if (asset.partCount > 0) {
            for (int p = 0; p < asset.partCount; ++p) {
                asset.mesh->DrawSubPartGeometry(p);
            }
        } else {
            asset.mesh->Draw();
        }

        if (outObjects != nullptr) {
            ++(*outObjects);
        }
        if (outSubmeshes != nullptr) {
            *outSubmeshes += std::max(1, asset.partCount);
        }
        if (outDrawCalls != nullptr) {
            *outDrawCalls += std::max(1, asset.partCount);
        }
    }

    glCullFace(static_cast<GLenum>(prevCullMode));
    if (prevCullFace == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}

void SceneBackdrop::DrawHolograms(const glm::mat4& viewProjection, const glm::vec3& eyePos,
                                  const glm::vec3& lightDirection, const glm::vec3& sunRadiance,
                                  float animationTime, const MaterialLibrary& materials,
                                  bool oit) const {
    if (m_hologramInstances.empty()) {
        return;
    }

    GLint prevProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    const GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
    GLint prevCullMode = GL_BACK;
    glGetIntegerv(GL_CULL_FACE_MODE, &prevCullMode);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevDepthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthMask);
    GLint prevActiveTexture = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTexture);
    std::array<GLint, MaterialChannels> prevMaterialTextures{};
    for (std::size_t i = 0; i < MaterialChannels; ++i) {
        glActiveTexture(static_cast<GLenum>(GL_TEXTURE7 + static_cast<GLuint>(i)));
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevMaterialTextures[i]);
    }
    glActiveTexture(static_cast<GLenum>(prevActiveTexture));

    // Preserve active WBOIT / transparent blend funcs set by caller; read-only depth & two-sided geometry.
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    m_hologramShader.Use();
    m_hologramShader.SetMat4("uViewProjection", viewProjection);
    m_hologramShader.SetVec3("uEye", eyePos);
    m_hologramShader.SetVec3("uLightDirection", lightDirection);
    m_hologramShader.SetVec3("uSunColor", sunRadiance);
    m_hologramShader.SetFloat("uAnimationTime", animationTime);
    m_hologramShader.SetInt("uOit", oit ? 1 : 0);

    for (const auto& inst : m_hologramInstances) {
        if (inst.assetIndex < 0 || static_cast<std::size_t>(inst.assetIndex) >= m_assets.size()) {
            continue;
        }
        const auto& asset = m_assets[static_cast<std::size_t>(inst.assetIndex)];
        if (!asset.mesh) {
            continue;
        }
        const float pulse = EvaluateBackdropPulse(inst.pulseMode, animationTime, inst.pulsePhase);
        m_hologramShader.SetMat4("uModel", inst.model);
        m_hologramShader.SetMat3("uNormalMatrix", inst.normalMatrix);
        m_hologramShader.SetVec4("uTint", glm::vec4{inst.colorTint, 1.0F});
        m_hologramShader.SetInt("uHasEmissiveOverride", inst.hasEmissiveOverride ? 1 : 0);
        m_hologramShader.SetVec3("uEmissiveOverride", inst.emissiveOverride);
        m_hologramShader.SetInt("uHoloStyle", static_cast<int>(inst.holoStyle));
        m_hologramShader.SetInt("uHoloSubKind", asset.isHoloScreen ? 1 : 0);
        m_hologramShader.SetFloat("uPulse", pulse);
        m_hologramShader.SetFloat("uPulsePhase", inst.pulsePhase);

        for (int p = 0; p < asset.partCount; ++p) {
            const auto& partMat = asset.mesh->PartMaterial(p);
            m_hologramShader.SetInt("uPartIndex", p);
            materials.Bind(m_hologramShader, partMat);
            asset.mesh->DrawSubPartGeometry(p);
        }
    }

    for (std::size_t i = 0; i < MaterialChannels; ++i) {
        glBindTextureUnit(static_cast<GLuint>(7U + i), static_cast<GLuint>(prevMaterialTextures[i]));
    }
    glActiveTexture(static_cast<GLenum>(prevActiveTexture));
    glDepthMask(prevDepthMask);
    if (prevDepthTest == GL_TRUE) {
        glEnable(GL_DEPTH_TEST);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    glCullFace(static_cast<GLenum>(prevCullMode));
    if (prevCullFace == GL_TRUE) {
        glEnable(GL_CULL_FACE);
    } else {
        glDisable(GL_CULL_FACE);
    }
    glUseProgram(static_cast<GLuint>(prevProgram));
}
