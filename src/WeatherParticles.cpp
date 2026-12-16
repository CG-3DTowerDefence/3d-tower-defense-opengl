#include "WeatherParticles.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {

float Wrap(float value, float low, float high) {
    const float extent = high - low;
    return low + (value - low) - extent * std::floor((value - low) / extent);
}

} // namespace

WeatherParticles::WeatherParticles(const std::filesystem::path& shaderDir)
    : m_cpuShader(shaderDir / "weather.vert", shaderDir / "weather.frag"),
      m_computeShader(shaderDir / "weather_particles.comp"),
      m_gpuShader(shaderDir / "weather_gpu.vert", shaderDir / "weather_gpu.frag") {
    m_particles.reserve(ParticleSettings::kMaxCount);
    glCreateVertexArrays(1, &m_cpuVao);
    glCreateBuffers(1, &m_cpuBuffer);
    glNamedBufferStorage(m_cpuBuffer,
                         static_cast<GLsizeiptr>(ParticleSettings::kMaxCount) * sizeof(Particle),
                         nullptr, GL_DYNAMIC_STORAGE_BIT);
    glVertexArrayVertexBuffer(m_cpuVao, 0, m_cpuBuffer, 0, sizeof(Particle));
    glVertexArrayAttribFormat(m_cpuVao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Particle, position));
    glVertexArrayAttribFormat(m_cpuVao, 1, 1, GL_FLOAT, GL_FALSE, offsetof(Particle, seed));
    glVertexArrayAttribFormat(m_cpuVao, 2, 3, GL_FLOAT, GL_FALSE, offsetof(Particle, velocity));
    for (GLuint attribute = 0; attribute < 3; ++attribute) {
        glEnableVertexArrayAttrib(m_cpuVao, attribute);
        glVertexArrayAttribBinding(m_cpuVao, attribute, 0);
    }

    glCreateVertexArrays(1, &m_gpuVao);
    glCreateBuffers(1, &m_gpuBuffer);
    glNamedBufferStorage(m_gpuBuffer,
                         static_cast<GLsizeiptr>(ParticleSettings::kMaxCount) * sizeof(GpuParticle),
                         nullptr, 0);
}

WeatherParticles::~WeatherParticles() {
    glDeleteBuffers(1, &m_gpuBuffer);
    glDeleteVertexArrays(1, &m_gpuVao);
    glDeleteBuffers(1, &m_cpuBuffer);
    glDeleteVertexArrays(1, &m_cpuVao);
}

void WeatherParticles::UpdateCpu(const Environment& environment, const MapGrid& grid, int targetCount,
                                 float delta, bool changed, WeatherKind weather) {
    const bool storm = weather == WeatherKind::Storm;
    const float now = environment.AnimationTime();
    const glm::vec3 low = grid.Min() - glm::vec3{1.2F, 0.4F, 1.2F};
    const glm::vec3 high = grid.Max() + glm::vec3{1.2F, storm ? 2.5F : 4.4F, 1.2F};
    const std::size_t count = static_cast<std::size_t>(
        std::clamp(targetCount, ParticleSettings::kMinCount, ParticleSettings::kMaxCount));
    if (changed || m_particles.size() != count) {
        m_particles.resize(count);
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
    glNamedBufferSubData(m_cpuBuffer, 0,
                         static_cast<GLsizeiptr>(m_particles.size() * sizeof(Particle)),
                         m_particles.data());
}

void WeatherParticles::OnResetHistory() {
    m_particles.clear();
    m_random.seed(437);
    m_gpuInitialized = false;
    m_activeCount = 0;
    m_previousTime = 0.0F;
    m_frameCounter = 1;
}

void WeatherParticles::Simulate(const Environment& environment, const MapGrid& grid,
                                const ParticleSettings& settings, WeatherKind weather) {
    const float now = environment.AnimationTime();
    const float delta = std::clamp(now - m_previousTime, 0.0F, 0.05F);
    const bool reset = weather != m_previousWeather || now < m_previousTime ||
                       settings.mode != m_previousMode;
    m_previousTime = now;
    m_previousWeather = weather;
    m_previousMode = settings.mode;

    if (weather == WeatherKind::None) {
        m_particles.clear();
        m_gpuInitialized = false;
        m_activeCount = 0;
        return;
    }

    const int count = std::clamp(settings.count, ParticleSettings::kMinCount, ParticleSettings::kMaxCount);
    m_activeCount = count;

    if (settings.mode == ParticleMode::CpuLegacy) {
        m_gpuInitialized = false;
        UpdateCpu(environment, grid, count, delta, reset, weather);
        return;
    }

    const bool storm = weather == WeatherKind::Storm;
    const bool mapleLeaves = weather == WeatherKind::Embers;
    const glm::vec3 low = mapleLeaves
        ? (grid.Min() - glm::vec3{10.5F, 0.10F, 10.5F})
        : (grid.Min() - glm::vec3{1.2F, 0.4F, 1.2F});
    const glm::vec3 high = mapleLeaves
        ? (grid.Max() + glm::vec3{10.5F, 6.8F, 5.5F})
        : (grid.Max() + glm::vec3{1.2F, storm ? 2.5F : 4.4F, 1.2F});
    const bool needInit = reset || !m_gpuInitialized;
    const int dispatchCount = needInit ? ParticleSettings::kMaxCount : count;
    const GLuint groups = static_cast<GLuint>((dispatchCount + 255) / 256);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_gpuBuffer);
    m_computeShader.Use();
    m_computeShader.SetVec3("uBoundsMin", low);
    m_computeShader.SetVec3("uBoundsMax", high);
    m_computeShader.SetFloat("uTime", now);
    m_computeShader.SetFloat("uDelta", delta);
    m_computeShader.SetInt("uCount", dispatchCount);
    m_computeShader.SetInt("uStorm", storm);
    m_computeShader.SetInt("uWeather", static_cast<int>(weather));
    m_computeShader.SetInt("uReset", needInit);
    const std::uint32_t frameSeed = (delta > 0.0F || needInit) ? m_frameCounter++ : m_frameCounter;
    glUniform1ui(glGetUniformLocation(m_computeShader.Id(), "uFrameSeed"), frameSeed);
    glDispatchCompute(groups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    m_gpuInitialized = true;
}

void WeatherParticles::Draw(const Environment& environment, const MapGrid& /*grid*/, const Camera& camera,
                            const glm::mat4& projection, const glm::mat4& viewProjection,
                            int framebufferHeight, GLuint sceneDepthCopy,
                            const ParticleSettings& settings, WeatherKind weather, float opacity,
                            const glm::vec3& lightDirection) {
    if (weather == WeatherKind::None || m_activeCount <= 0) {
        return;
    }

    const bool storm = weather == WeatherKind::Storm;
    if (settings.mode == ParticleMode::CpuLegacy) {
        if (m_particles.empty()) {
            return;
        }
        m_cpuShader.Use();
        m_cpuShader.SetMat4("uViewProjection", viewProjection);
        m_cpuShader.SetInt("uStorm", storm);
        m_cpuShader.SetFloat("uViewportScale",
                             static_cast<float>(framebufferHeight) / 720.0F * settings.size);
        glEnable(GL_PROGRAM_POINT_SIZE);
        glBindVertexArray(m_cpuVao);
        glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(m_particles.size()));
        glBindVertexArray(0);
        glDisable(GL_PROGRAM_POINT_SIZE);
        return;
    }

    const glm::mat4 view = camera.View();
    const glm::vec3 right{view[0][0], view[1][0], view[2][0]};
    const glm::vec3 up{view[0][1], view[1][1], view[2][1]};
    const glm::vec3 forward{-view[0][2], -view[1][2], -view[2][2]};

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, m_gpuBuffer);
    m_gpuShader.Use();
    m_gpuShader.SetMat4("uViewProjection", viewProjection);
    m_gpuShader.SetVec3("uCameraRight", right);
    m_gpuShader.SetVec3("uCameraUp", up);
    m_gpuShader.SetVec3("uCameraForward", forward);
    m_gpuShader.SetFloat("uSizeScale", settings.size);
    m_gpuShader.SetInt("uStorm", storm);
    m_gpuShader.SetInt("uWeather", static_cast<int>(weather));
    m_gpuShader.SetFloat("uAnimationTime", environment.AnimationTime());
    m_gpuShader.SetVec3("uLightDirection", lightDirection);
    m_gpuShader.SetFloat("uEmissiveBoost", settings.emissiveBoost);
    m_gpuShader.SetFloat("uOpacity", opacity);
    const bool useSoft = settings.softParticles && sceneDepthCopy != 0;
    m_gpuShader.SetInt("uSoftParticles", useSoft ? 1 : 0);
    m_gpuShader.SetFloat("uSoftParticleFade", settings.softParticleFade);
    glUniform2f(glGetUniformLocation(m_gpuShader.Id(), "uProjZ"), projection[2][2], projection[3][2]);
    if (useSoft) {
        glBindTextureUnit(5, sceneDepthCopy);
    }
    glBindVertexArray(m_gpuVao);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, m_activeCount);
    glBindVertexArray(0);
    if (useSoft) {
        glBindTextureUnit(5, 0);
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
}
