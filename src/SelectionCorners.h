#pragma once

#include "Shader.h"

// Projects unit-size corner segments through the chosen object's local bounds.
class SelectionCorners {
public:
    explicit SelectionCorners(const std::filesystem::path& shaderDir);
    ~SelectionCorners();
    SelectionCorners(const SelectionCorners&) = delete;
    SelectionCorners& operator=(const SelectionCorners&) = delete;

    void Draw(const glm::mat4& transform, bool flat) const;

private:
    Shader m_shader;
    GLuint m_vao = 0;
    GLuint m_vertices = 0;
};
