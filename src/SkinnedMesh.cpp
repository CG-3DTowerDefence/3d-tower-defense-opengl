#include "SkinnedMesh.h"

#include <cstddef>
#include <utility>

SkinnedMesh::SkinnedMesh(const SkinnedModel& model)
    : m_indexCount(static_cast<GLsizei>(model.Indices().size())) {
    glCreateVertexArrays(1, &m_vertexArray);
    glCreateBuffers(1, &m_vertexBuffer);
    glCreateBuffers(1, &m_indexBuffer);
    glNamedBufferData(m_vertexBuffer, static_cast<GLsizeiptr>(model.Vertices().size() * sizeof(SkinnedVertex)),
                      model.Vertices().data(), GL_STATIC_DRAW);
    glNamedBufferData(m_indexBuffer, static_cast<GLsizeiptr>(model.Indices().size() * sizeof(std::uint32_t)),
                      model.Indices().data(), GL_STATIC_DRAW);
    glVertexArrayVertexBuffer(m_vertexArray, 0, m_vertexBuffer, 0, sizeof(SkinnedVertex));
    glVertexArrayElementBuffer(m_vertexArray, m_indexBuffer);
    glVertexArrayAttribFormat(m_vertexArray, 0, 3, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, position));
    glVertexArrayAttribFormat(m_vertexArray, 1, 3, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, color));
    glVertexArrayAttribFormat(m_vertexArray, 2, 3, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, normal));
    glVertexArrayAttribIFormat(m_vertexArray, 3, 4, GL_UNSIGNED_INT, offsetof(SkinnedVertex, joints));
    glVertexArrayAttribFormat(m_vertexArray, 4, 4, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, weights));
    for (GLuint attribute = 0; attribute < 5; ++attribute) {
        glVertexArrayAttribBinding(m_vertexArray, attribute, 0);
        glEnableVertexArrayAttrib(m_vertexArray, attribute);
    }
}

SkinnedMesh::~SkinnedMesh() {
    Release();
}

SkinnedMesh::SkinnedMesh(SkinnedMesh&& other) noexcept
    : m_vertexArray(std::exchange(other.m_vertexArray, 0)),
      m_vertexBuffer(std::exchange(other.m_vertexBuffer, 0)),
      m_indexBuffer(std::exchange(other.m_indexBuffer, 0)),
      m_indexCount(std::exchange(other.m_indexCount, 0)) {}

SkinnedMesh& SkinnedMesh::operator=(SkinnedMesh&& other) noexcept {
    if (this != &other) {
        Release();
        m_vertexArray = std::exchange(other.m_vertexArray, 0);
        m_vertexBuffer = std::exchange(other.m_vertexBuffer, 0);
        m_indexBuffer = std::exchange(other.m_indexBuffer, 0);
        m_indexCount = std::exchange(other.m_indexCount, 0);
    }
    return *this;
}

void SkinnedMesh::Release() {
    if (m_indexBuffer != 0) {
        glDeleteBuffers(1, &m_indexBuffer);
        m_indexBuffer = 0;
    }
    if (m_vertexBuffer != 0) {
        glDeleteBuffers(1, &m_vertexBuffer);
        m_vertexBuffer = 0;
    }
    if (m_vertexArray != 0) {
        glDeleteVertexArrays(1, &m_vertexArray);
        m_vertexArray = 0;
    }
}

void SkinnedMesh::Draw() const {
    glBindVertexArray(m_vertexArray);
    glDrawElements(GL_TRIANGLES, m_indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}
