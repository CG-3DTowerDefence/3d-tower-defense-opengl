#pragma once

#include "IRenderModule.h"

#include "Environment.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <array>
#include <memory>

class GpuTimer;

struct CloudSettings {
    bool enabled = false;
    bool shadows = false;
    bool viewShadow = false;
    float coverage = 0.52F;
    float density = 1.0F;
    float wind = 1.0F;
    float silver = 1.0F;
    float darken = 0.48F;
    int steps = 24;
};

class VolumetricClouds : public IRenderModule {
public:
    const char* Name() const override { return "VolumetricClouds"; }
    void OnResize(glm::ivec2) override { Invalidate(); }
    void OnResetHistory() override { Reset(); }
    void OnLevelRebuilt(const Game& game) override;

    explicit VolumetricClouds(const std::filesystem::path& shaders);
    ~VolumetricClouds();
    VolumetricClouds(const VolumetricClouds&) = delete;
    VolumetricClouds& operator=(const VolumetricClouds&) = delete;

    void Prepare(const CloudSettings& settings, const Environment& env, glm::vec3 sun, bool paused, GpuTimer& timer);
    void Invalidate() { m_valid = false; }
    void Reset();
    void RebuildNoise();
    void Draw(GLuint vao, GLuint scene, glm::ivec2 size, const glm::mat4& viewProjection,
              const glm::mat4& prevViewProjection, GLuint transmittance, GLuint skyView,
              glm::vec3 sunRadiance, bool moved, bool paused, const CloudSettings& settings);
    void ShowShadow(GLuint vao, GLuint scene, glm::ivec2 size) const;
    GLuint ShadowPreview() const { return m_shadowActive ? m_shadow.Id() : m_white.Id(); }

private:
    struct History {
        explicit History(glm::ivec2 size);
        Texture2D color;
        Framebuffer fbo;
    };

    void SetDensity(const Shader& shader) const;
    void UploadShadowBounds() const;
    void Composite(GLuint vao, GLuint scene, glm::ivec2 size, GLuint texture, bool preview) const;

    Shader m_noiseShader;
    Shader m_shadowShader;
    Shader m_traceShader;
    Shader m_compositeShader;
    GLuint m_boundsUbo = 0;
    glm::vec2 m_shadowMin{-10.0F, -6.0F};
    glm::vec2 m_shadowSize{20.0F, 12.0F};
    bool m_boundsDirty = true;
    std::array<GLuint, 2> m_noise{};
    Texture2D m_shadow{256, 256, GL_R16F, GL_LINEAR};
    Texture2D m_white{1, 1, GL_R16F, GL_NEAREST};
    std::array<std::unique_ptr<History>, 2> m_history;
    glm::ivec2 m_size{0};
    glm::vec2 m_drift{0};
    glm::vec4 m_profile{0};
    glm::vec4 m_layer{0};
    glm::vec3 m_sun{0};
    glm::vec3 m_lastRadiance{-1};
    float m_darken = -1.0F;
    float m_coverage = -1.0F;
    float m_density = -1.0F;
    float m_time = -1.0F;
    float m_silver = -1.0F;
    int m_steps = 0;
    int m_current = 0;
    int m_phase = 0;
    GLuint m_skyView = 0;
    bool m_valid = false;
    bool m_shadowActive = false;
    bool m_wasPaused = false;
    EnvironmentState m_lastEnvironment = EnvironmentState::Normal;
};
