#include "WeatherParticles.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {

constexpr int kSnowCount = 720;
constexpr int kStormCount = 1000;

float Wrap(float value, float low, float high) {
    const float extent = high - low;
    return low + (value - low) - extent * std::floor((value - low) / extent);
}

} // namespace

WeatherParticles::WeatherParticles(const std::filesystem::path& shaderDir)
    : m_shader(shaderDir / "weather.vert", shaderDir / "weather.frag") {
    m_particles.reserve(kStormCount);
    glCreateVertexArrays(1, &m_vertexArray);
    glCreateBuffers(1, &m_buffer);
    glNamedBufferStorage(m_buffer, kStormCount * sizeof(Particle), nullptr, GL_DYNAMIC_STORAGE_BIT);
    glVertexArrayVertexBuffer(m_vertexArray, 0, m_buffer, 0, sizeof(Particle));
    glVertexArrayAttribFormat(m_vertexArray, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Particle, position));
    glVertexArrayAttribFormat(m_vertexArray, 1, 1, GL_FLOAT, GL_FALSE, offsetof(Particle, seed));
    glVertexArrayAttribFormat(m_vertexArray, 2, 3, GL_FLOAT, GL_FALSE, offsetof(Particle, velocity));
    for (GLuint attribute = 0; attribute < 3; ++attribute) {
        glEnableVertexArrayAttrib(m_vertexArray, attribute);
        glVertexArrayAttribBinding(m_vertexArray, attribute, 0);
    }
}

WeatherParticles::~WeatherParticles() {
    glDeleteBuffers(1, &m_buffer);
    glDeleteVertexArrays(1, &m_vertexArray);
}

void WeatherParticles::Draw(const Environment& environment, const MapGrid& grid,
                            const glm::mat4& viewProjection, int framebufferHeight) {
    const EnvironmentState state = environment.State();
    const bool storm = state == EnvironmentState::OriginiumStorm;
    const float now = environment.AnimationTime();
    const float delta = std::clamp(now - m_previousTime, 0.0F, 0.05F);
    const bool changed = state != m_previousState || now < m_previousTime;
    m_previousTime = now;
    m_previousState = state;
    if (state != EnvironmentState::Freeze && !storm) {
        m_particles.clear();
        return;
    }

    glm::vec3 low = grid.Min() - glm::vec3{1.2F, 0.4F, 1.2F};
    glm::vec3 high = grid.Max() + glm::vec3{1.2F, storm ? 2.5F : 4.4F, 1.2F};
    if (changed || m_particles.empty()) {
        m_particles.resize(storm ? kStormCount : kSnowCount);
        std::uniform_real_distribution<float> random(0.0F, 1.0F);
        for (Particle& particle : m_particles) {
            particle.position = {glm::mix(low.x, high.x, random(m_random)),
                                 glm::mix(low.y, high.y, random(m_random)),
                                 glm::mix(low.z, high.z, random(m_random))};
            particle.seed = random(m_random);
        }
    }
    for (Particle& particle : m_particles) {
        const glm::vec3 p = particle.position;
        if (storm) {
            const glm::vec2 wind = environment.WindAt({p.x, p.z});
            particle.velocity = {wind.x, -1.2F - particle.seed, wind.y};
        } else {
            particle.velocity = {0.32F + 0.28F * std::sin(now + particle.seed * 12.0F),
                                 -0.65F - particle.seed * 0.65F, 0.17F};
        }
        const glm::vec3 moved = p + particle.velocity * delta;
        particle.position = {Wrap(moved.x, low.x, high.x), Wrap(moved.y, low.y, high.y),
                             Wrap(moved.z, low.z, high.z)};
    }

    glNamedBufferSubData(m_buffer, 0, m_particles.size() * sizeof(Particle), m_particles.data());
    m_shader.Use();
    m_shader.SetMat4("uViewProjection", viewProjection);
    m_shader.SetInt("uStorm", storm);
    m_shader.SetFloat("uViewportScale", static_cast<float>(framebufferHeight) / 720.0F);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glBindVertexArray(m_vertexArray);
    glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(m_particles.size()));
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_PROGRAM_POINT_SIZE);
}
