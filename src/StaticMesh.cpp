#include "StaticMesh.h"

#include <cstddef>
#include <utility>

StaticMesh::StaticMesh(const StaticModel& model)
    : m_indexCount(static_cast<GLsizei>(model.Indices().size())) {
    m_parts.reserve(model.Parts().size());
    for (const auto& part : model.Parts()) {
        m_parts.push_back(DrawPart{{part.factors}, part.firstIndex, static_cast<GLsizei>(part.indexCount)});
    }

    glCreateVertexArrays(1, &m_vertexArray);
    glCreateBuffers(1, &m_vertexBuffer);
    glCreateBuffers(1, &m_indexBuffer);
    glNamedBufferData(m_vertexBuffer,
                      static_cast<GLsizeiptr>(model.Vertices().size() * sizeof(StaticVertex)),
                      model.Vertices().data(), GL_STATIC_DRAW);
    glNamedBufferData(m_indexBuffer,
                      static_cast<GLsizeiptr>(model.Indices().size() * sizeof(std::uint32_t)),
                      model.Indices().data(), GL_STATIC_DRAW);
    glVertexArrayVertexBuffer(m_vertexArray, 0, m_vertexBuffer, 0, sizeof(StaticVertex));
    glVertexArrayElementBuffer(m_vertexArray, m_indexBuffer);

    // Matches assets/shaders/mesh.vert attribute layout (0, 1, 2, 5, 8).
    glVertexArrayAttribFormat(m_vertexArray, 0, 3, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, position));
    glVertexArrayAttribFormat(m_vertexArray, 1, 3, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, color));
    glVertexArrayAttribFormat(m_vertexArray, 2, 3, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, normal));
    glVertexArrayAttribFormat(m_vertexArray, 5, 2, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, uv));
    glVertexArrayAttribFormat(m_vertexArray, 8, 4, GL_FLOAT, GL_FALSE, offsetof(StaticVertex, tangent));
    for (const GLuint attr : {0U, 1U, 2U, 5U, 8U}) {
        glVertexArrayAttribBinding(m_vertexArray, attr, 0);
        glEnableVertexArrayAttrib(m_vertexArray, attr);
    }
}

StaticMesh::~StaticMesh() {
    Release();
}

StaticMesh::StaticMesh(StaticMesh&& other) noexcept
    : m_vertexArray(std::exchange(other.m_vertexArray, 0)),
      m_vertexBuffer(std::exchange(other.m_vertexBuffer, 0)),
      m_indexBuffer(std::exchange(other.m_indexBuffer, 0)),
      m_indexCount(std::exchange(other.m_indexCount, 0)),
      m_parts(std::move(other.m_parts)) {}

StaticMesh& StaticMesh::operator=(StaticMesh&& other) noexcept {
    if (this != &other) {
        Release();
        m_vertexArray = std::exchange(other.m_vertexArray, 0);
        m_vertexBuffer = std::exchange(other.m_vertexBuffer, 0);
        m_indexBuffer = std::exchange(other.m_indexBuffer, 0);
        m_indexCount = std::exchange(other.m_indexCount, 0);
        m_parts = std::move(other.m_parts);
    }
    return *this;
}

void StaticMesh::Release() {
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

void StaticMesh::Draw() const {
    glBindVertexArray(m_vertexArray);
    glDrawElements(GL_TRIANGLES, m_indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void StaticMesh::DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr) const {
    glBindVertexArray(m_vertexArray);
    for (const auto& part : m_parts) {
        if (pbr) {
            library.Bind(shader, part.material);
        } else {
            shader.SetVec4("uBaseColorFactor", part.material.factors.baseColor);
            shader.SetVec3("uEmissiveFactor", part.material.factors.emission);
        }
        glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                       reinterpret_cast<const void*>(part.firstIndex * sizeof(std::uint32_t)));
    }
    glBindVertexArray(0);
    shader.SetVec4("uBaseColorFactor", glm::vec4{1.0F});
    shader.SetVec3("uEmissiveFactor", glm::vec3{0.0F});
}
