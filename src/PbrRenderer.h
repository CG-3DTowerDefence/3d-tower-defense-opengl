#pragma once

#include "Environment.h"
#include "IblEnvironment.h"
#include "Mesh.h"
#include "PbrMaterial.h"
#include "PbrSettings.h"
#include "SkyAtmosphere.h"

class RenderPipeline;
class LtcAreaLights;
struct LtcSettings;

class PbrRenderer {
public:
    PbrRenderer(const std::filesystem::path& shaderDir, const std::filesystem::path& hdrPath);
    void Update(EnvironmentState state, float deltaSeconds, bool paused,
                AtmospherePreset preset = AtmospherePreset::Legacy);
    void UpdateAtmosphere(EnvironmentState state, float deltaSeconds, bool paused,
                          const glm::vec3& sunDirection, const AtmosphereSettings& settings,
                          AtmospherePreset preset = AtmospherePreset::Legacy);
    void Configure(const Shader& shader, const PbrSettings& settings) const;
    void DrawSky(const glm::mat4& viewProjection, const glm::vec3& eye,
                 const AtmosphereSettings& atmosphere, float animationTime) const;
    void DrawCalibration(const PbrSettings& settings, glm::vec3 light, bool aces, float exposure,
                         glm::ivec2 windowPixels, bool deferred, const RenderPipeline& pipeline,
                         LtcAreaLights& ltcLights, const LtcSettings& ltcSettings);
    const MaterialLibrary& Materials() const { return m_materials; }
    const IblEnvironment& Ibl() const { return m_ibl; }
    void RebuildIbl() { m_ibl.BakeStatic(); m_dynamicIblInitialized = false; }
    SkyAtmosphere& Atmosphere() { return m_atmosphere; }
    const SkyAtmosphere& Atmosphere() const { return m_atmosphere; }
    glm::vec3 UnattenuatedSun(const PbrSettings& settings) const { return m_profile.sun * settings.sunIntensity; }
    bool UsesDynamicIbl() const { return m_useDynamicIbl; }
    glm::vec3 SunRadiance(const PbrSettings& settings) const {
        return m_profile.sun * m_sunTransmittance * settings.sunIntensity;
    }
    glm::vec3 EnvironmentRadiance(const PbrSettings& settings) const {
        return m_profile.ambient * settings.iblIntensity;
    }
    GLuint CalibrationTexture() const { return m_calibration ? m_calibration->display.Id() : 0; }

private:
    struct Profile {
        glm::vec3 sun;
        glm::vec3 ambient;
        glm::vec3 sky;
    };
    static Profile ProfileFor(EnvironmentState state, AtmospherePreset preset = AtmospherePreset::Legacy);

    struct CalibrationTarget {
        static constexpr int size = 512;
        Texture2D hdr{size, size, GL_RGBA16F, GL_LINEAR};
        Texture2D depth{size, size, GL_DEPTH_COMPONENT24, GL_NEAREST};
        Framebuffer scene{hdr, &depth};
        std::unique_ptr<GBuffer> geometry;
        std::unique_ptr<Framebuffer> colorOnly;
        Texture2D display{size, size, GL_RGBA8, GL_LINEAR};
        Framebuffer output{display};
    };
    MaterialLibrary m_materials;
    IblEnvironment m_ibl;
    SkyAtmosphere m_atmosphere;
    Shader m_sky;
    Shader m_sphereShader;
    Shader m_calibrationOutput;
    Mesh m_sphere;
    std::unique_ptr<CalibrationTarget> m_calibration;
    EnvironmentState m_state = EnvironmentState::Normal;
    AtmospherePreset m_preset = AtmospherePreset::Legacy;
    Profile m_profile = ProfileFor(EnvironmentState::Normal, AtmospherePreset::Legacy);
    glm::vec3 m_sunTransmittance{1.0F};
    glm::vec3 m_lastSunDir{0.0F, 1.0F, 0.0F};
    bool m_useDynamicIbl = false;
    bool m_dynamicIblInitialized = false;
};
