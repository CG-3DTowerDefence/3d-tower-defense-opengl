#pragma once

#include "IRenderModule.h"

#include "Camera.h"
#include "Environment.h"
#include "RenderPipeline.h"
#include "Shader.h"

#include <cstdint>
#include <random>
#include <vector>

class WeatherParticles : public IRenderModule {
public:
    const char* Name() const override { return "WeatherParticles"; }
    void OnResetHistory() override;
    void OnLevelRebuilt(const Game&) override { OnResetHistory(); }

    explicit WeatherParticles(const std::filesystem::path& shaderDir);
    ~WeatherParticles();

    WeatherParticles(const WeatherParticles&) = delete;
    WeatherParticles& operator=(const WeatherParticles&) = delete;

    void Simulate(const Environment& environment, const MapGrid& grid, const ParticleSettings& settings,
                  WeatherKind weather);
    void Draw(const Environment& environment, const MapGrid& grid, const Camera& camera,
              const glm::mat4& projection, const glm::mat4& viewProjection,
              int framebufferHeight, GLuint sceneDepthCopy, const ParticleSettings& settings,
              WeatherKind weather, float opacity = 1.0F,
              const glm::vec3& lightDirection = glm::vec3{-0.4F, 0.8F, 0.4F});
    int ActiveCount() const { return m_activeCount; }

private:
    struct Particle {
        glm::vec3 position;
        float seed;
        glm::vec3 velocity;
    };

    struct GpuParticle {
        glm::vec4 posLife;
        glm::vec4 velSize;
        glm::vec4 colorSeed;
    };

    void UpdateCpu(const Environment& environment, const MapGrid& grid, int targetCount,
                   float delta, bool changed, WeatherKind weather);

    Shader m_cpuShader;
    Shader m_computeShader;
    Shader m_gpuShader;
    GLuint m_cpuVao = 0;
    GLuint m_cpuBuffer = 0;
    GLuint m_gpuVao = 0;
    GLuint m_gpuBuffer = 0;
    std::vector<Particle> m_particles;
    std::mt19937 m_random{437};
    WeatherKind m_previousWeather = WeatherKind::None;
    ParticleMode m_previousMode = ParticleMode::GpuCompute;
    float m_previousTime = 0.0F;
    bool m_gpuInitialized = false;
    int m_activeCount = 0;
    std::uint32_t m_frameCounter = 1;
};
