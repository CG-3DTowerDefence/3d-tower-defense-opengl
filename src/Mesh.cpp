#include "Mesh.h"

#include <cstddef>
#include <utility>

Mesh::Mesh(std::vector<Vertex> vertices, std::vector<std::uint32_t> indices,
           GLenum primitive)
    : m_indexCount(static_cast<GLsizei>(indices.size())), m_primitive(primitive) {
    glCreateVertexArrays(1, &m_vertexArray);
    glCreateBuffers(1, &m_vertexBuffer);
    glCreateBuffers(1, &m_indexBuffer);
    glNamedBufferData(m_vertexBuffer, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                      vertices.data(), GL_STATIC_DRAW);
    glNamedBufferData(m_indexBuffer, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)),
                      indices.data(), GL_STATIC_DRAW);
    glVertexArrayVertexBuffer(m_vertexArray, 0, m_vertexBuffer, 0, sizeof(Vertex));
    glVertexArrayElementBuffer(m_vertexArray, m_indexBuffer);
    glVertexArrayAttribFormat(m_vertexArray, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    glVertexArrayAttribFormat(m_vertexArray, 1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, color));
    glVertexArrayAttribFormat(m_vertexArray, 2, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, normal));
    glVertexArrayAttribFormat(m_vertexArray, 5, 2, GL_FLOAT, GL_FALSE, offsetof(Vertex, uv));
    glVertexArrayAttribFormat(m_vertexArray, 8, 4, GL_FLOAT, GL_FALSE, offsetof(Vertex, tangent));
    for (const GLuint attribute : {0U, 1U, 2U, 5U, 8U}) {
        glVertexArrayAttribBinding(m_vertexArray, attribute, 0);
        glEnableVertexArrayAttrib(m_vertexArray, attribute);
    }
}

Mesh::~Mesh() {
    if (m_indexBuffer != 0) {
        glDeleteBuffers(1, &m_indexBuffer);
    }
    if (m_vertexBuffer != 0) {
        glDeleteBuffers(1, &m_vertexBuffer);
    }
    if (m_vertexArray != 0) {
        glDeleteVertexArrays(1, &m_vertexArray);
    }
}

Mesh::Mesh(Mesh&& other) noexcept
    : m_vertexArray(std::exchange(other.m_vertexArray, 0)),
      m_vertexBuffer(std::exchange(other.m_vertexBuffer, 0)),
      m_indexBuffer(std::exchange(other.m_indexBuffer, 0)),
      m_indexCount(std::exchange(other.m_indexCount, 0)),
      m_primitive(other.m_primitive) {}

Mesh& Mesh::operator=(Mesh&& other) noexcept {
    if (this != &other) {
        if (m_indexBuffer != 0) {
            glDeleteBuffers(1, &m_indexBuffer);
        }
        if (m_vertexBuffer != 0) {
            glDeleteBuffers(1, &m_vertexBuffer);
        }
        if (m_vertexArray != 0) {
            glDeleteVertexArrays(1, &m_vertexArray);
        }

        m_vertexArray = std::exchange(other.m_vertexArray, 0);
        m_vertexBuffer = std::exchange(other.m_vertexBuffer, 0);
        m_indexBuffer = std::exchange(other.m_indexBuffer, 0);
        m_indexCount = std::exchange(other.m_indexCount, 0);
        m_primitive = other.m_primitive;
    }
    return *this;
}

void Mesh::Draw() const {
    glBindVertexArray(m_vertexArray);
    glDrawElements(m_primitive, m_indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}
