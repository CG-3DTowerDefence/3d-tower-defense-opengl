#pragma once

#include "RingSsbo.h"

#include "RenderTargets.h"
#include "Shader.h"

#include <array>

struct LtcSettings {
    bool enabled = false;
    bool water = true;
    bool twoSided = false;
    bool demo = false;
    bool viewOnly = false;
    float intensity = 1.0F;
    float panelSize = 1.0F;
    float panelPower = 12.0F;
};

class LtcAreaLights {
public:
    static constexpr int kMaxLights = 32;
    static constexpr glm::vec3 kDemoCenter{0.0F, 2.05F, -0.85F};
    static constexpr glm::vec3 kDemoHorizontal{1.15F, 0.0F, 0.0F};
    static constexpr glm::vec3 kDemoVertical{0.0F, 0.34F, 0.22F};
    static constexpr glm::vec3 kDemoColor{1.0F, 0.76F, 0.47F};

    LtcAreaLights();
    LtcAreaLights(const LtcAreaLights&) = delete;
    LtcAreaLights& operator=(const LtcAreaLights&) = delete;

    void Clear() { m_count = 0; }
    void Add(glm::vec3 center, glm::vec3 halfX, glm::vec3 halfY, glm::vec3 color,
             float radiance, float radius, bool twoSided);
    void Upload();
    void Configure(const Shader& shader, const LtcSettings& settings) const;
    void UploadCalibration(const LtcSettings& settings);
    void ConfigureCalibration(const Shader& shader, const LtcSettings& settings) const;
    int Count() const { return m_count; }

private:
    struct alignas(16) Rectangle {
        std::array<glm::vec4, 4> vertices;
        glm::vec4 colorIntensity;
        glm::vec4 centerRadius;
    };
    static_assert(sizeof(Rectangle) == 96);
    static Rectangle MakeRectangle(glm::vec3 center, glm::vec3 halfX, glm::vec3 halfY, glm::vec3 color,
                                   float radiance, float radius, bool twoSided);
    void Bind(const Shader& shader, const LtcSettings& settings, int count) const;

    Texture2D m_matrix{64, 64, GL_RGBA16F, GL_LINEAR};
    Texture2D m_amplitude{64, 64, GL_RGBA16F, GL_LINEAR};
    RingSsbo m_scene;
    RingSsbo m_calibration;
    std::array<Rectangle, kMaxLights> m_lights{};
    int m_count = 0;
};
