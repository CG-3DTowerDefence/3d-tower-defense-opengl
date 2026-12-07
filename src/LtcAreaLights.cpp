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
    glCreateBuffers(1, &m_scene);
    glCreateBuffers(1, &m_calibration);
    glNamedBufferData(m_scene, sizeof(Rectangle) * kMaxLights, nullptr, GL_STREAM_DRAW);
    glNamedBufferStorage(m_calibration, sizeof(Rectangle), nullptr, GL_DYNAMIC_STORAGE_BIT);
}

LtcAreaLights::~LtcAreaLights() {
    glDeleteBuffers(1, &m_calibration);
    glDeleteBuffers(1, &m_scene);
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

void LtcAreaLights::Upload() const {
    if (m_count > 0) {
        glNamedBufferData(m_scene, static_cast<GLsizeiptr>(sizeof(Rectangle) * m_count), m_lights.data(), GL_STREAM_DRAW);
    }
}

void LtcAreaLights::Bind(const Shader& shader, const LtcSettings& settings, GLuint buffer, int count) const {
    glBindTextureUnit(17, m_matrix.Id());
    glBindTextureUnit(18, m_amplitude.Id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 8, buffer);
    shader.SetInt("uLtcCount", count);
    shader.SetInt("uViewLtcOnly", settings.enabled && settings.viewOnly);
    shader.SetFloat("uLtcIntensity", settings.intensity);
}

void LtcAreaLights::Configure(const Shader& shader, const LtcSettings& settings) const {
    Bind(shader, settings, m_scene, settings.enabled ? m_count : 0);
}

void LtcAreaLights::ConfigureCalibration(const Shader& shader, const LtcSettings& settings) const {
    const bool active = settings.enabled && settings.demo;
    if (active) {
        const auto panel = MakeRectangle({-0.9F, 1.5F, 5.4F}, {-2.6F * settings.panelSize, 0, 0},
                                         {0, 0.85F * settings.panelSize, 0}, kDemoColor,
                                         settings.panelPower, 20.0F, settings.twoSided);
        glNamedBufferSubData(m_calibration, 0, sizeof(panel), &panel);
    }
    Bind(shader, settings, m_calibration, active ? 1 : 0);
}
