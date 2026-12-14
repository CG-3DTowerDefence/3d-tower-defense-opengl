#include "SkyAtmosphere.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kBottomRadiusKm = 6360.0F;
constexpr float kTopRadiusKm = 6460.0F;
constexpr float kRayleighH = 8.0F;
constexpr float kMieH = 1.2F;
constexpr glm::vec3 kBaseRayleigh{5.802e-3F, 13.558e-3F, 33.1e-3F};
constexpr float kBaseMieExt = 4.40e-3F;
constexpr glm::vec3 kBaseOzone{0.650e-3F, 1.881e-3F, 0.085e-3F};

float RaySphereHit(const glm::vec3& ro, const glm::vec3& rd, float rad) {
    const float b = glm::dot(ro, rd);
    const float c = glm::dot(ro, ro) - rad * rad;
    const float disc = b * b - c;
    if (disc < 0.0F) {
        return -1.0F;
    }
    const float s = std::sqrt(disc);
    const float t0 = -b - s;
    const float t1 = -b + s;
    if (t0 >= 0.0F) {
        return t0;
    }
    return t1 >= 0.0F ? t1 : -1.0F;
}

bool Differs(float a, float b, float eps = 1e-4F) {
    return std::abs(a - b) > eps;
}

bool Differs(const glm::vec3& a, const glm::vec3& b, float eps = 1e-4F) {
    return glm::length(a - b) > eps;
}

} // namespace

SkyAtmosphere::SkyAtmosphere(const std::filesystem::path& shaderDir)
    : m_transmittanceShader(shaderDir / "atmosphere_transmittance.comp"),
      m_multiScatShader(shaderDir / "atmosphere_multiscat.comp"),
      m_skyViewShader(shaderDir / "atmosphere_skyview.comp") {
    // Azimuth wraps seamlessly around 360 deg; elevation clamps at poles.
    glTextureParameteri(m_skyView.Id(), GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(m_skyView.Id(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

SkyAtmosphere::EnvProfile SkyAtmosphere::ProfileFor(EnvironmentState state, AtmospherePreset preset) {
    if (preset == AtmospherePreset::DuskRuins) {
        // Yan Shanshu ink-wash negative space: cool Xuan-paper silver-white sky & mist with restrained gilded twilight.
        return {1.12F, 1.35F, 1.75F, 13.8F,
                {0.80F, 0.90F, 1.04F}, {0.80F, 0.89F, 1.02F}, {0.030F, 0.042F, 0.060F}};
    }
    switch (state) {
        case EnvironmentState::Tide:
            return {1.05F, 1.85F, 1.25F, 9.5F,
                    {0.62F, 0.76F, 0.90F}, {0.58F, 0.72F, 0.86F}, {0.008F, 0.020F, 0.036F}};
        case EnvironmentState::Darkness:
            return {1.10F, 1.20F, 2.40F, 4.2F,
                    {0.55F, 0.65F, 0.95F}, {0.22F, 0.30F, 0.56F}, {0.014F, 0.026F, 0.068F}};
        case EnvironmentState::Freeze:
            return {1.20F, 0.72F, 1.35F, 17.5F,
                    {0.86F, 0.95F, 1.12F}, {0.86F, 0.98F, 1.12F}, {0.022F, 0.038F, 0.065F}};
        case EnvironmentState::OriginiumStorm:
            return {0.85F, 4.20F, 1.50F, 13.5F,
                    {1.35F, 0.72F, 0.92F}, {0.92F, 0.56F, 0.78F}, {0.075F, 0.032F, 0.078F}};
        case EnvironmentState::Normal:
            return {1.00F, 1.00F, 1.00F, 18.0F,
                    {1.00F, 0.98F, 0.95F}, {1.00F, 1.00F, 1.00F}, {0.015F, 0.025F, 0.045F}};
    }
    return ProfileFor(EnvironmentState::Normal);
}

bool SkyAtmosphere::Update(EnvironmentState state, float deltaSeconds, bool paused,
                           const glm::vec3& sunDirection, const AtmosphereSettings& settings,
                           AtmospherePreset preset) {
    const EnvProfile target = ProfileFor(state, preset);
    if (paused) {
        if (state != m_state || preset != m_preset) {
            m_profile = target;
        }
        m_state = state;
        m_preset = preset;
    } else {
        m_state = state;
        m_preset = preset;
        const float t = 1.0F - std::exp(-3.5F * std::max(deltaSeconds, 0.0F));
        m_profile.rayleighMult = glm::mix(m_profile.rayleighMult, target.rayleighMult, t);
        m_profile.mieMult = glm::mix(m_profile.mieMult, target.mieMult, t);
        m_profile.ozoneMult = glm::mix(m_profile.ozoneMult, target.ozoneMult, t);
        m_profile.sunIlluminance = glm::mix(m_profile.sunIlluminance, target.sunIlluminance, t);
        m_profile.mieTint = glm::mix(m_profile.mieTint, target.mieTint, t);
        m_profile.skyTint = glm::mix(m_profile.skyTint, target.skyTint, t);
        m_profile.nightFloor = glm::mix(m_profile.nightFloor, target.nightFloor, t);
    }

    if (settings.mode != SkyMode::Hillaire2020) {
        return false;
    }

    const float effRayleigh = std::clamp(settings.rayleighScale * m_profile.rayleighMult, 0.05F, 5.0F);
    const float effMie = std::clamp(settings.mieTurbidity * m_profile.mieMult, 0.05F, 12.0F);
    const float effOzone = std::clamp(settings.ozoneScale * m_profile.ozoneMult, 0.0F, 6.0F);
    const glm::vec3 normSun = glm::normalize(sunDirection);

    const bool mediumDirty = !m_lutsInitialized ||
                             Differs(effRayleigh, m_lastRayleigh) ||
                             Differs(effMie, m_lastMie) ||
                             Differs(effOzone, m_lastOzone) ||
                             Differs(m_profile.mieTint, m_lastMieTint);

    const bool skyDirty = mediumDirty || !m_skyViewInitialized ||
                          Differs(normSun, m_lastSunDir, 5e-4F) ||
                          Differs(settings.mieAnisotropy, m_lastMieG) ||
                          Differs(m_profile.skyTint, m_lastSkyTint) ||
                          Differs(m_profile.nightFloor, m_lastNightFloor) ||
                          Differs(m_profile.sunIlluminance, m_lastSunIllum, 1e-3F);

    if (!skyDirty) {
        return false;
    }

    if (mediumDirty) {
        // 1) Transmittance LUT (256 x 64)
        m_transmittanceShader.Use();
        m_transmittanceShader.SetFloat("uRayleighScale", effRayleigh);
        m_transmittanceShader.SetFloat("uMieTurbidity", effMie);
        m_transmittanceShader.SetFloat("uOzoneScale", effOzone);
        m_transmittanceShader.SetVec3("uMieTint", m_profile.mieTint);
        glBindImageTexture(0, m_transmittance.Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute((kTransW + 7) / 8, (kTransH + 7) / 8, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

        // 2) Multi-Scattering LUT (32 x 32)
        m_multiScatShader.Use();
        m_multiScatShader.SetFloat("uRayleighScale", effRayleigh);
        m_multiScatShader.SetFloat("uMieTurbidity", effMie);
        m_multiScatShader.SetFloat("uOzoneScale", effOzone);
        m_multiScatShader.SetVec3("uMieTint", m_profile.mieTint);
        glBindTextureUnit(0, m_transmittance.Id());
        glBindImageTexture(1, m_multiScat.Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute((kMultiSize + 7) / 8, (kMultiSize + 7) / 8, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

        m_lutsInitialized = true;
        m_lastRayleigh = effRayleigh;
        m_lastMie = effMie;
        m_lastOzone = effOzone;
        m_lastMieTint = m_profile.mieTint;
    }

    // 3) Sky-View LUT (192 x 108)
    m_skyViewShader.Use();
    m_skyViewShader.SetVec3("uSunDirection", normSun);
    m_skyViewShader.SetFloat("uSunIlluminance", m_profile.sunIlluminance);
    m_skyViewShader.SetFloat("uRayleighScale", effRayleigh);
    m_skyViewShader.SetFloat("uMieTurbidity", effMie);
    m_skyViewShader.SetFloat("uOzoneScale", effOzone);
    m_skyViewShader.SetFloat("uMieAnisotropy", settings.mieAnisotropy);
    m_skyViewShader.SetVec3("uMieTint", m_profile.mieTint);
    m_skyViewShader.SetVec3("uSkyTint", m_profile.skyTint);
    m_skyViewShader.SetVec3("uNightFloor", m_profile.nightFloor);
    glBindTextureUnit(0, m_transmittance.Id());
    glBindTextureUnit(1, m_multiScat.Id());
    glBindImageTexture(2, m_skyView.Id(), 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute((kSkyW + 7) / 8, (kSkyH + 7) / 8, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);

    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    glUseProgram(0);

    m_skyViewInitialized = true;
    m_lastSunDir = normSun;
    m_lastMieG = settings.mieAnisotropy;
    m_lastSkyTint = m_profile.skyTint;
    m_lastNightFloor = m_profile.nightFloor;
    m_lastSunIllum = m_profile.sunIlluminance;
    return true;
}

glm::vec3 SkyAtmosphere::SunTransmittance(const glm::vec3& sunDirection,
                                          const AtmosphereSettings& settings,
                                          AtmospherePreset preset) const {
    const glm::vec3 dir = glm::normalize(sunDirection);
    const float horizonFade = glm::smoothstep(-0.04F, 0.04F, dir.y);
    if (horizonFade <= 1e-4F) {
        return glm::vec3{0.05F, 0.04F, 0.06F};
    }

    const float effRayleigh = std::clamp(settings.rayleighScale * m_profile.rayleighMult, 0.05F, 5.0F);
    const float effMie = std::clamp(settings.mieTurbidity * m_profile.mieMult, 0.05F, 12.0F);
    const float effOzone = std::clamp(settings.ozoneScale * m_profile.ozoneMult, 0.0F, 6.0F);

    const glm::vec3 ro{0.0F, kBottomRadiusKm + 0.20F, 0.0F};
    const float mu = std::max(dir.y, 0.015F);
    const glm::vec3 rd{std::sqrt(std::max(1.0F - mu * mu, 0.0F)), mu, 0.0F};
    const float tMax = RaySphereHit(ro, rd, kTopRadiusKm);
    if (tMax <= 0.0F) {
        return glm::vec3{1.0F};
    }

    constexpr int kSteps = 16;
    const float dt = tMax / static_cast<float>(kSteps);
    glm::vec3 opticalDepth{0.0F};
    for (int i = 0; i < kSteps; ++i) {
        const float t = (static_cast<float>(i) + 0.5F) * dt;
        const float alt = std::max(glm::length(ro + rd * t) - kBottomRadiusKm, 0.0F);
        const float dR = std::exp(-alt / kRayleighH);
        const float dM = std::exp(-alt / kMieH);
        const float dO = std::max(0.0F, 1.0F - std::abs(alt - 25.0F) / 15.0F);
        const glm::vec3 ext = kBaseRayleigh * (effRayleigh * dR) +
                              glm::vec3{kBaseMieExt * effMie * dM} +
                              kBaseOzone * (effOzone * dO);
        opticalDepth += ext * dt;
    }
    const glm::vec3 trans = glm::exp(-opticalDepth);
    // Normalize gently relative to zenith so noon stays near 1.0 while sunset shifts vividly to warm gold-orange.
    glm::vec3 normalized = glm::clamp(trans * 1.18F, glm::vec3{0.05F}, glm::vec3{1.25F});
    if (preset == AtmospherePreset::DuskRuins) {
        // Refine grazing 7.5 deg sunset from scorched desert orange into pale matte-gilded ink-scroll rim light.
        const float sunLuma = std::max(glm::dot(normalized, glm::vec3{0.2126F, 0.7152F, 0.0722F}), 0.42F);
        const glm::vec3 paleGilded = glm::vec3{1.06F, 0.92F, 0.68F} * std::clamp(sunLuma * 1.18F, 0.55F, 1.08F);
        normalized = glm::mix(normalized, paleGilded, 0.62F);
    }
    return normalized * horizonFade;
}
