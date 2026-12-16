#include "PbrRenderer.h"

#include "Primitives.h"
#include "RenderPipeline.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

PbrRenderer::PbrRenderer(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath)
    : m_ibl(shaderDir, hdrPath),
      m_atmosphere(shaderDir),
      m_sky(shaderDir / "skybox.vert", shaderDir / "skybox.frag"),
      m_sphereShader(shaderDir / "mesh.vert", shaderDir / "mesh.frag"),
      m_calibrationOutput(shaderDir / "fullscreen.vert", shaderDir / "calibration.frag"),
      m_sphere(CreateCalibrationSphere()) {}

PbrRenderer::Profile PbrRenderer::ProfileFor(EnvironmentState state, AtmospherePreset preset) {
    if (preset == AtmospherePreset::ClearDaylight) {
        // Rhine Lab Lonetrail outer-space orbital lighting: crisp high-contrast warm-ivory stellar key light
        // paired with restrained deep-space fill so retro warm-ceramic hulls look like cinema spacecraft models.
        return {{1.34F, 1.22F, 1.13F}, {0.49F, 0.59F, 0.79F}, {0.025F, 0.032F, 0.060F}};
    }
    if (preset == AtmospherePreset::DuskRuins) {
        // Clean luminous Xuan-paper cool-silver sky fill + crisp pale warm-ivory grazing sun.
        return {{0.98F, 0.91F, 0.78F}, {0.78F, 0.84F, 0.93F}, {0.90F, 0.94F, 1.00F}};
    }
    if (preset == AtmospherePreset::FrozenTundra) {
        // Sami sub-arctic polar twilight: crisp glacial-blue snow relief without midday whiteout,
        // letting northern aurora curtains, Cresson cyan-violet rings, and warm amber hearths shine cleanly.
        return {{0.46F, 0.62F, 0.86F}, {0.40F, 0.56F, 0.80F}, {0.28F, 0.46F, 0.86F}};
    }
    switch (state) {
        case EnvironmentState::Tide:
            return {{0.48F, 0.56F, 0.66F}, {0.32F, 0.44F, 0.56F}, {0.28F, 0.40F, 0.52F}};
        case EnvironmentState::Darkness:
            return {{0.13F, 0.20F, 0.40F}, {0.14F, 0.22F, 0.43F}, {0.045F, 0.09F, 0.20F}};
        case EnvironmentState::Freeze:
            return {{0.77F, 0.92F, 1.17F}, {0.83F, 1.03F, 1.18F}, {0.77F, 0.98F, 1.23F}};
        case EnvironmentState::OriginiumStorm:
            return {{0.78F, 0.47F, 0.46F}, {0.71F, 0.40F, 0.65F}, {0.61F, 0.30F, 0.53F}};
        case EnvironmentState::Normal:
            return {{1.0F, 0.90F, 0.76F}, {1.0F, 1.0F, 1.0F}, {1.0F, 1.0F, 1.0F}};
    }
    return ProfileFor(EnvironmentState::Normal);
}

void PbrRenderer::Update(EnvironmentState state, float deltaSeconds, bool paused, AtmospherePreset preset) {
    const auto target = ProfileFor(state, preset);
    if (paused) {
        if (state != m_state || preset != m_preset) {
            m_profile = target;
        }
        m_state = state;
        m_preset = preset;
        return;
    }
    m_state = state;
    m_preset = preset;
    const float t = 1.0F - std::exp(-3.5F * deltaSeconds);
    m_profile.sun = glm::mix(m_profile.sun, target.sun, t);
    m_profile.ambient = glm::mix(m_profile.ambient, target.ambient, t);
    m_profile.sky = glm::mix(m_profile.sky, target.sky, t);
}

void PbrRenderer::UpdateAtmosphere(EnvironmentState state, float deltaSeconds, bool paused,
                                   const glm::vec3& sunDirection, const AtmosphereSettings& settings,
                                   AtmospherePreset preset) {
    m_lastSunDir = glm::normalize(sunDirection);
    const bool skyUpdated = m_atmosphere.Update(state, deltaSeconds, paused, m_lastSunDir, settings, preset);
    const bool physical = settings.mode == SkyMode::Hillaire2020;
    m_sunTransmittance = (physical && settings.sunTransmittance)
        ? m_atmosphere.SunTransmittance(m_lastSunDir, settings, preset)
        : glm::vec3{1.0F};
    m_useDynamicIbl = physical && settings.dynamicIbl;
    if (m_useDynamicIbl && (skyUpdated || !m_dynamicIblInitialized)) {
        m_ibl.RebakeFromSkyView(m_atmosphere.SkyViewTexture());
        m_dynamicIblInitialized = true;
    }
}

void PbrRenderer::Configure(const Shader& shader, const PbrSettings& settings) const {
    shader.SetInt("uPbr", settings.enabled);
    if (!settings.enabled) {
        return;
    }
    m_ibl.BindLighting(m_useDynamicIbl);
    shader.SetInt("uPbrDebugView", settings.debugView);
    shader.SetInt("uIblDiffuse", settings.diffuse);
    shader.SetInt("uIblSpecular", settings.specular);
    shader.SetVec3("uSunRadiance", m_profile.sun * m_sunTransmittance * settings.sunIntensity);
    shader.SetVec3("uEnvironmentRadiance", m_profile.ambient * settings.iblIntensity);
    shader.SetFloat("uNormalStrength", settings.normalStrength);
}

void PbrRenderer::DrawSky(const glm::mat4& viewProjection, const glm::vec3& eye,
                          const AtmosphereSettings& atmosphere, float animationTime) const {
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    m_sky.Use();
    m_sky.SetMat4("uInverseViewProjection", glm::inverse(viewProjection));
    m_sky.SetVec3("uEye", eye);
    m_sky.SetFloat("uOrbitTime", animationTime);
    m_sky.SetVec3("uSkyTint", m_profile.sky);
    const bool useAtmo = atmosphere.mode == SkyMode::Hillaire2020;
    m_sky.SetInt("uUseAtmosphere", useAtmo ? 1 : 0);
    m_sky.SetInt("uSpaceSky", m_preset == AtmospherePreset::ClearDaylight ? 1 : 0);
    if (useAtmo) {
        m_sky.SetVec3("uSunDirection", m_lastSunDir);
        m_sky.SetVec3("uSunDiskColor", m_atmosphere.SunTransmittance(m_lastSunDir, atmosphere, m_preset));
        m_sky.SetFloat("uSunDiskIntensity", atmosphere.sunDiskIntensity);
        glBindTextureUnit(5, m_atmosphere.SkyViewTexture());
    }
    m_ibl.BindSky();
    m_ibl.DrawTriangle();
    if (useAtmo) {
        glBindTextureUnit(5, 0);
    }
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void PbrRenderer::DrawCalibration(const PbrSettings& settings, glm::vec3 light, bool aces, float exposure,
                                  glm::ivec2 windowPixels, bool deferred, const RenderPipeline& pipeline,
                                  LtcAreaLights& ltcLights, const LtcSettings& ltcSettings) {
    if (!m_calibration) {
        m_calibration = std::make_unique<CalibrationTarget>();
    }
    auto& target = *m_calibration;
    ltcLights.UploadCalibration(ltcSettings);
    glClearColor(0.045F, 0.066F, 0.095F, 1.0F);
    if (deferred) {
        if (!target.geometry) {
            target.geometry = std::make_unique<GBuffer>(target.size, target.size);
            target.colorOnly = std::make_unique<Framebuffer>(target.hdr);
        }
        target.geometry->Begin(false);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, target.scene.Id());
        glViewport(0, 0, target.size, target.size);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    constexpr glm::vec3 eye{0, 0, 16};
    const auto view = glm::lookAt(eye, glm::vec3{0}, glm::vec3{0, 1, 0});
    const auto projection = glm::ortho(-6.0F, 6.0F, -6.0F, 6.0F, 0.1F, 40.0F);
    auto calibrationSettings = settings;
    calibrationSettings.enabled = true;
    m_sphereShader.Use();
    Configure(m_sphereShader, calibrationSettings);
    ltcLights.ConfigureCalibration(m_sphereShader, ltcSettings);
    m_sphereShader.SetInt("uWriteGBuffer", deferred);
    m_sphereShader.SetInt("uLit", 1);
    m_sphereShader.SetVec3("uLightDirection", light);
    m_sphereShader.SetVec3("uEye", eye);
    m_sphereShader.SetVec4("uTint", glm::vec4{1.0F});
    m_sphereShader.SetMat4("uViewProjection", projection * view);
    m_sphereShader.SetMat3("uNormalMatrix", glm::mat3{1.0F});
    PbrMaterial material;
    material.factors.baseColor = {0.78F, 0.52F, 0.25F, 1.0F};
    for (int y = 0; y < 5; ++y) {
        material.factors.metallic = y / 4.0F;
        for (int x = 0; x < 5; ++x) {
            material.factors.roughness = glm::mix(0.05F, 1.0F, x / 4.0F);
            m_materials.Bind(m_sphereShader, material);
            const glm::vec3 position{(x - 2) * 2.30F, (y - 2) * 2.30F, 0.0F};
            m_sphereShader.SetMat4("uModel", glm::translate(glm::mat4{1.0F}, position));
            m_sphere.Draw();
        }
    }

    if (deferred) {
        const auto& shader = pipeline.DeferredShader();
        shader.Use();
        Configure(shader, calibrationSettings);
        ltcLights.ConfigureCalibration(shader, ltcSettings);
        shader.SetVec3("uLightDirection", light);
        shader.SetVec3("uEye", eye);
        shader.SetInt("uShadows", 0);
        shader.SetInt("uUseCascades", 0);
        shader.SetInt("uVisualizeCascades", 0);
        shader.SetInt("uStormAtmosphere", 0);
        shader.SetInt("uLightCount", 0);
        pipeline.Resolve(*target.geometry, *target.colorOnly, target.scene, view, projection * view, projection, {});
    }

    glBindFramebuffer(GL_FRAMEBUFFER, target.output.Id());
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    m_calibrationOutput.Use();
    m_calibrationOutput.SetInt("uAces", settings.debugView == 0 && aces);
    m_calibrationOutput.SetFloat("uExposure", settings.debugView == 0 ? exposure : 1.0F);
    glBindTextureUnit(0, target.hdr.Id());
    m_ibl.DrawTriangle();
    glBindTextureUnit(0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, windowPixels.x, windowPixels.y);
}
