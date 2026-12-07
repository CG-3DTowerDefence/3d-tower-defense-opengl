#pragma once

#include "PbrMaterial.h"
#include "StaticModel.h"

#include <glad/glad.h>

#include <vector>

// OpenGL GPU buffers + multi-material draw helper for StaticModel.
class StaticMesh {
public:
    explicit StaticMesh(const StaticModel& model);
    ~StaticMesh();

    StaticMesh(const StaticMesh&) = delete;
    StaticMesh& operator=(const StaticMesh&) = delete;
    StaticMesh(StaticMesh&& other) noexcept;
    StaticMesh& operator=(StaticMesh&& other) noexcept;

    void Draw() const;
    void DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr) const;

private:
    void Release();

    struct DrawPart {
        PbrMaterial material;
        std::size_t firstIndex = 0;
        GLsizei indexCount = 0;
    };

    GLuint m_vertexArray = 0;
    GLuint m_vertexBuffer = 0;
    GLuint m_indexBuffer = 0;
    GLsizei m_indexCount = 0;
    std::vector<DrawPart> m_parts;
};
