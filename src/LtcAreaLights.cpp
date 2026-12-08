#include "LtcAreaLights.h"

#include <cstdint>
#include <iterator>

namespace {
#include "LtcTables.inc"
static_assert(std::size(kLtcMatrix) == 64 * 64 * 4 && std::size(kLtcAmplitude) == 64 * 64 * 4);
}

LtcAreaLights::LtcAreaLights() {
    glTextureSubImage2D(m_matrix.Id(), 0, 0, 0, 64, 64, GL_RGBA, GL_HALF_FLOAT, kLtcMatrix);
    glTextureSubImage2D(m_amplitude.Id(), 0, 0, 0, 64, 64, GL_RGBA, GL_HALF_FLOAT, kLtcAmplitude);
}

LtcAreaLights::Rectangle LtcAreaLights::MakeRectangle(glm::vec3 center, glm::vec3 halfX, glm::vec3 halfY,
                                                     glm::vec3 color, float radiance, float radius, bool twoSided) {
    return {{glm::vec4{center - halfX - halfY, twoSided ? 1.0F : 0.0F},
             glm::vec4{center + halfX - halfY, 0.0F}, glm::vec4{center + halfX + halfY, 0.0F},
             glm::vec4{center - halfX + halfY, 0.0F}}, {color, radiance}, {center, radius}};
}

void LtcAreaLights::Add(glm::vec3 center, glm::vec3 halfX, glm::vec3 halfY, glm::vec3 color,
                        float radiance, float radius, bool twoSided) {
    if (m_count < kMaxLights) {
        m_lights[m_count++] = MakeRectangle(center, halfX, halfY, color, radiance, radius, twoSided);
    }
}

void LtcAreaLights::Upload() {
    m_scene.Upload(m_lights.data(), sizeof(Rectangle) * static_cast<std::size_t>(m_count));
}

void LtcAreaLights::Bind(const Shader& shader, const LtcSettings& settings, int count) const {
    glBindTextureUnit(17, m_matrix.Id());
    glBindTextureUnit(18, m_amplitude.Id());
    shader.SetInt("uLtcCount", count);
    shader.SetInt("uViewLtcOnly", settings.enabled && settings.viewOnly);
    shader.SetFloat("uLtcIntensity", settings.intensity);
}

void LtcAreaLights::Configure(const Shader& shader, const LtcSettings& settings) const {
    m_scene.Bind(8);
    Bind(shader, settings, settings.enabled ? m_count : 0);
}

void LtcAreaLights::UploadCalibration(const LtcSettings& settings) {
    if (settings.enabled && settings.demo) {
        const auto panel = MakeRectangle({-0.9F, 1.5F, 5.4F}, {-2.6F * settings.panelSize, 0, 0},
                                         {0, 0.85F * settings.panelSize, 0}, kDemoColor,
                                         settings.panelPower, 20.0F, settings.twoSided);
        m_calibration.Upload(&panel, sizeof(panel));
    }
}

void LtcAreaLights::ConfigureCalibration(const Shader& shader, const LtcSettings& settings) const {
    const bool active = settings.enabled && settings.demo;
    if (active) m_calibration.Bind(8);
    else glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 8, 0);
    Bind(shader, settings, active ? 1 : 0);
}
