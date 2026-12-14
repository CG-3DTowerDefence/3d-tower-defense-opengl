#pragma once

#include "IRenderModule.h"

#include "Environment.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <glm/glm.hpp>
#include <filesystem>

enum class SkyMode { LegacyHdri, Hillaire2020 };

struct AtmosphereSettings {
    SkyMode mode = SkyMode::LegacyHdri;
    bool dynamicIbl = true;
    bool sunTransmittance = true;
    float rayleighScale = 1.0F;
    float mieTurbidity = 1.0F;
    float ozoneScale = 1.0F;
    float mieAnisotropy = 0.80F;
    float sunDiskIntensity = 22.0F;
};

class SkyAtmosphere : public IRenderModule {
public:
    const char* Name() const override { return "SkyAtmosphere"; }
    void OnResetHistory() override { m_lutsInitialized = false; m_skyViewInitialized = false; }

    explicit SkyAtmosphere(const std::filesystem::path& shaderDir);

    // Updates environment-blended physical parameters and dispatches LUT compute passes only when dirty.
    // Returns true if Sky-View LUT was updated this frame (so Dynamic IBL can rebake on demand).
    bool Update(EnvironmentState state, float deltaSeconds, bool paused,
                const glm::vec3& sunDirection, const AtmosphereSettings& settings,
                AtmospherePreset preset = AtmospherePreset::Legacy);

    // Computes physical atmospheric transmittance along sunDirection at viewer altitude (for sun disk & sun light tint).
    glm::vec3 SunTransmittance(const glm::vec3& sunDirection, const AtmosphereSettings& settings,
                               AtmospherePreset preset = AtmospherePreset::Legacy) const;

    GLuint TransmittanceTexture() const { return m_transmittance.Id(); }
    GLuint MultiScatTexture() const { return m_multiScat.Id(); }
    GLuint SkyViewTexture() const { return m_skyView.Id(); }

private:
    struct EnvProfile {
        float rayleighMult;
        float mieMult;
        float ozoneMult;
        float sunIlluminance;
        glm::vec3 mieTint;
        glm::vec3 skyTint;
        glm::vec3 nightFloor;
    };
    static EnvProfile ProfileFor(EnvironmentState state, AtmospherePreset preset = AtmospherePreset::Legacy);

    static constexpr int kTransW = 256;
    static constexpr int kTransH = 64;
    static constexpr int kMultiSize = 32;
    static constexpr int kSkyW = 192;
    static constexpr int kSkyH = 108;

    Shader m_transmittanceShader;
    Shader m_multiScatShader;
    Shader m_skyViewShader;
    Texture2D m_transmittance{kTransW, kTransH, GL_RGBA16F, GL_LINEAR};
    Texture2D m_multiScat{kMultiSize, kMultiSize, GL_RGBA16F, GL_LINEAR};
    Texture2D m_skyView{kSkyW, kSkyH, GL_RGBA16F, GL_LINEAR};

    EnvironmentState m_state = EnvironmentState::Normal;
    AtmospherePreset m_preset = AtmospherePreset::Legacy;
    EnvProfile m_profile = ProfileFor(EnvironmentState::Normal, AtmospherePreset::Legacy);

    bool m_lutsInitialized = false;
    bool m_skyViewInitialized = false;
    float m_lastRayleigh = -1.0F;
    float m_lastMie = -1.0F;
    float m_lastOzone = -1.0F;
    glm::vec3 m_lastMieTint{-1.0F};
    glm::vec3 m_lastSkyTint{-1.0F};
    glm::vec3 m_lastNightFloor{-1.0F};
    float m_lastSunIllum = -1.0F;
    float m_lastMieG = -1.0F;
    glm::vec3 m_lastSunDir{0.0F};
};
