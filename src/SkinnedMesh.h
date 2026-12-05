#pragma once

#include "SkinnedModel.h"

#include <glad/glad.h>

// OpenGL buffer for SkinnedModel vertices. Kept separate from the loader so
// animation/model data can be tested without a GL context.
class SkinnedMesh {
public:
    explicit SkinnedMesh(const SkinnedModel& model);
    ~SkinnedMesh();

    SkinnedMesh(const SkinnedMesh&) = delete;
    SkinnedMesh& operator=(const SkinnedMesh&) = delete;
    SkinnedMesh(SkinnedMesh&& other) noexcept;
    SkinnedMesh& operator=(SkinnedMesh&& other) noexcept;

    void Draw() const;

private:
    void Release();

    GLuint m_vertexArray = 0;
    GLuint m_vertexBuffer = 0;
    GLuint m_indexBuffer = 0;
    GLsizei m_indexCount = 0;
};
