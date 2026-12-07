#pragma once

#include "Shader.h"

class TileLights {
public:
    static constexpr int kTileSize = 16;
    static constexpr int kMaxLightsPerTile = 128;

    explicit TileLights(const std::filesystem::path& shaderDir);
    ~TileLights();
    TileLights(const TileLights&) = delete;
    TileLights& operator=(const TileLights&) = delete;

    void Cull(GLuint depth, glm::ivec2 pixels, const glm::mat4& view, const glm::mat4& projection, int lightCount);
    glm::ivec2 Grid() const { return m_grid; }
    static glm::ivec2 GridFor(glm::ivec2 pixels);

private:
    Shader m_shader;
    GLuint m_buffer = 0;
    glm::ivec2 m_grid{0};
};
