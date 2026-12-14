#include "StaticMesh.h"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <map>
#include <tuple>
#include <utility>

StaticMesh::StaticMesh(const StaticModel& model, const std::filesystem::path& imageDirectory)
    : m_indexCount(static_cast<GLsizei>(model.Indices().size())) {
    m_parts.reserve(model.Parts().size());
    std::map<std::tuple<int, bool, int, int, int, int>, GLuint> cached;
    for (const auto& part : model.Parts()) {
        DrawPart draw{{part.factors}, part.firstIndex, static_cast<GLsizei>(part.indexCount)};
        for (std::size_t channel = 0; channel < MaterialChannels; ++channel) {
            const auto& ref = part.textures[channel];
            if (ref.image < 0 || static_cast<std::size_t>(ref.image) >= model.Images().size()) {
                continue;
            }
            const bool srgb = channel == BaseColor || channel == Emissive;
            const auto key = std::make_tuple(ref.image, srgb, ref.minFilter, ref.magFilter, ref.wrapS, ref.wrapT);
            auto [entry, inserted] = cached.try_emplace(key, 0);
            if (inserted) {
                auto image = DecodeMaterialImage(model.Images()[ref.image], imageDirectory);
                auto texture = UploadMaterialTexture(image, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, ref);
                if (texture) {
                    entry->second = texture->Id();
                    m_textures.push_back(std::move(texture));
                } else {
                    std::cerr << "Could not decode static glTF image " << ref.image
                              << ". Using material defaults.\n";
                }
            }
            draw.material.maps[channel] = entry->second;
        }
        m_parts.push_back(draw);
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
      m_parts(std::move(other.m_parts)),
      m_textures(std::move(other.m_textures)) {}

StaticMesh& StaticMesh::operator=(StaticMesh&& other) noexcept {
    if (this != &other) {
        Release();
        m_vertexArray = std::exchange(other.m_vertexArray, 0);
        m_vertexBuffer = std::exchange(other.m_vertexBuffer, 0);
        m_indexBuffer = std::exchange(other.m_indexBuffer, 0);
        m_indexCount = std::exchange(other.m_indexCount, 0);
        m_parts = std::move(other.m_parts);
        m_textures = std::move(other.m_textures);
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

void StaticMesh::DrawSubPartGeometry(int partIndex) const {
    if (partIndex < 0 || static_cast<std::size_t>(partIndex) >= m_parts.size()) {
        return;
    }
    const auto& part = m_parts[static_cast<std::size_t>(partIndex)];
    glBindVertexArray(m_vertexArray);
    glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                   reinterpret_cast<const void*>(part.firstIndex * sizeof(std::uint32_t)));
    glBindVertexArray(0);
}

void StaticMesh::DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr,
                               const glm::vec3* emissiveOverride, float emissiveScale) const {
    glBindVertexArray(m_vertexArray);
    for (const auto& part : m_parts) {
        const auto& f = part.material.factors;
        const float baseLum = std::max({f.emissiveColor.r, f.emissiveColor.g, f.emissiveColor.b});
        if (pbr) {
            library.Bind(shader, part.material);
            if (baseLum > 0.001F) {
                if (emissiveOverride != nullptr) {
                    shader.SetVec3("uEmissiveFactor", (*emissiveOverride) * f.emissiveStrength * emissiveScale);
                } else if (emissiveScale != 1.0F) {
                    shader.SetVec3("uEmissiveFactor", f.emission * emissiveScale);
                }
            }
        } else {
            shader.SetVec4("uBaseColorFactor", f.baseColor);
            if (baseLum > 0.001F && emissiveOverride != nullptr) {
                shader.SetVec3("uEmissiveFactor", (*emissiveOverride) * f.emissiveStrength * emissiveScale);
            } else {
                shader.SetVec3("uEmissiveFactor", f.emission * emissiveScale);
            }
        }
        glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                       reinterpret_cast<const void*>(part.firstIndex * sizeof(std::uint32_t)));
    }
    glBindVertexArray(0);
    shader.SetVec4("uBaseColorFactor", glm::vec4{1.0F});
    shader.SetVec3("uEmissiveFactor", glm::vec3{0.0F});
}

void StaticMesh::DrawSubPart(int partIndex, const Shader& shader, const MaterialLibrary& library, bool pbr) const {
    if (partIndex < 0 || static_cast<std::size_t>(partIndex) >= m_parts.size()) {
        return;
    }
    const auto& part = m_parts[static_cast<std::size_t>(partIndex)];
    glBindVertexArray(m_vertexArray);
    if (pbr) {
        library.Bind(shader, part.material);
    } else {
        shader.SetVec4("uBaseColorFactor", part.material.factors.baseColor);
        shader.SetVec3("uEmissiveFactor", part.material.factors.emission);
    }
    glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                   reinterpret_cast<const void*>(part.firstIndex * sizeof(std::uint32_t)));
    glBindVertexArray(0);
    shader.SetVec4("uBaseColorFactor", glm::vec4{1.0F});
    shader.SetVec3("uEmissiveFactor", glm::vec3{0.0F});
}

void StaticMesh::DrawSubPartTextured(int partIndex, GLuint fallbackWhite, GLuint fallbackNormal,
                                     GLuint fallbackBlack) const {
    if (partIndex < 0 || static_cast<std::size_t>(partIndex) >= m_parts.size()) {
        return;
    }
    const auto& part = m_parts[static_cast<std::size_t>(partIndex)];
    glBindTextureUnit(0, part.material.maps[BaseColor] ? part.material.maps[BaseColor] : fallbackWhite);
    glBindTextureUnit(1, part.material.maps[NormalMap] ? part.material.maps[NormalMap] : fallbackNormal);
    glBindTextureUnit(2, part.material.maps[MetallicRoughness] ? part.material.maps[MetallicRoughness] : fallbackWhite);
    glBindTextureUnit(3, part.material.maps[Emissive] ? part.material.maps[Emissive] : fallbackBlack);
    glBindVertexArray(m_vertexArray);
    glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                   reinterpret_cast<const void*>(part.firstIndex * sizeof(std::uint32_t)));
    glBindVertexArray(0);
}
