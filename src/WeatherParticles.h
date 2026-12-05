#pragma once

#include "Environment.h"
#include "Shader.h"

#include <random>
#include <vector>

class WeatherParticles {
public:
    explicit WeatherParticles(const std::filesystem::path& shaderDir);
    ~WeatherParticles();

    WeatherParticles(const WeatherParticles&) = delete;
    WeatherParticles& operator=(const WeatherParticles&) = delete;

    void Draw(const Environment& environment, const MapGrid& grid,
              const glm::mat4& viewProjection, int framebufferHeight);

private:
    struct Particle {
        glm::vec3 position;
        float seed;
        glm::vec3 velocity;
    };

    Shader m_shader;
    GLuint m_vertexArray = 0;
    GLuint m_buffer = 0;
    std::vector<Particle> m_particles;
    std::mt19937 m_random{437};
    EnvironmentState m_previousState = EnvironmentState::Normal;
    float m_previousTime = 0.0F;
};
