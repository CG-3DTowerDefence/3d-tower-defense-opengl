#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <vector>

class Game;
class Shader;

struct LightSettings {
    static constexpr int kMaxStressLights = 256;
    bool enabled = true;
    bool towers = true;
    bool projectiles = true;
    bool resonance = true;
    float towerIntensity = 6.5F;
    float projectileIntensity = 3.0F;
    float resonanceIntensity = 0.24F;
    int extra = 0;
};

class DynamicLights {
public:
    // Four vec4 fields match GLSL std430, including the array stride.
    struct alignas(16) Light {
        glm::vec4 positionRadius;
        glm::vec4 colorIntensity;
        glm::vec4 directionOuter;
        glm::vec4 coneType; // x = innerCos, y = isSpot, z = spotShadowSlot (-1 if none), w = unused
    };
    static_assert(sizeof(Light) == 64);

    DynamicLights();
    ~DynamicLights();
    DynamicLights(const DynamicLights&) = delete;
    DynamicLights& operator=(const DynamicLights&) = delete;
    void Update(const Game& game, const LightSettings& settings);
    void Upload();
    void Bind() const;
    void Configure(const Shader& shader) const;
    int Count() const { return static_cast<int>(m_lights.size()); }
    std::vector<Light>& MutableLights() { return m_lights; }

private:
    void AddPoint(glm::vec3 position, float radius, glm::vec3 color, float intensity);
    std::vector<Light> m_lights;
    std::size_t m_capacity = 0;
    GLuint m_buffer = 0;
};
