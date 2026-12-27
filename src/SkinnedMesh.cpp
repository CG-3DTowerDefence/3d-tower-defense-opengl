#include "SkinnedMesh.h"

#include <cstddef>
#include <iostream>
#include <map>
#include <tuple>
#include <utility>

SkinnedMesh::SkinnedMesh(const SkinnedModel& model, const std::filesystem::path& imageDirectory)
    : m_indexCount(static_cast<GLsizei>(model.Indices().size())) {
    if (!model.Vertices().empty()) {
        m_boundsMin = m_boundsMax = model.Vertices().front().position;
        for (const auto& vertex : model.Vertices()) {
            m_boundsMin = glm::min(m_boundsMin, vertex.position);
            m_boundsMax = glm::max(m_boundsMax, vertex.position);
        }
    }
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
                    std::cerr << "Could not decode glTF image " << ref.image << ". Using material defaults.\n";
                }
            }
            draw.material.maps[channel] = entry->second;
        }
        m_parts.push_back(draw);
    }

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
    glVertexArrayAttribFormat(m_vertexArray, 5, 4, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, baseMrUv));
    glVertexArrayAttribFormat(m_vertexArray, 6, 4, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, normalAoUv));
    glVertexArrayAttribFormat(m_vertexArray, 7, 2, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, emissiveUv));
    glVertexArrayAttribFormat(m_vertexArray, 8, 4, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, tangent));
    glVertexArrayAttribFormat(m_vertexArray, 9, 1, GL_FLOAT, GL_FALSE, offsetof(SkinnedVertex, alpha));
    for (GLuint attribute = 0; attribute < 10; ++attribute) {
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
      m_indexCount(std::exchange(other.m_indexCount, 0)),
      m_boundsMin(other.m_boundsMin), m_boundsMax(other.m_boundsMax),
      m_parts(std::move(other.m_parts)), m_textures(std::move(other.m_textures)) {}

SkinnedMesh& SkinnedMesh::operator=(SkinnedMesh&& other) noexcept {
    if (this != &other) {
        Release();
        m_vertexArray = std::exchange(other.m_vertexArray, 0);
        m_vertexBuffer = std::exchange(other.m_vertexBuffer, 0);
        m_indexBuffer = std::exchange(other.m_indexBuffer, 0);
        m_indexCount = std::exchange(other.m_indexCount, 0);
        m_boundsMin = other.m_boundsMin;
        m_boundsMax = other.m_boundsMax;
        m_parts = std::move(other.m_parts);
        m_textures = std::move(other.m_textures);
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

void SkinnedMesh::DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr,
                                bool legacyBaseColor) const {
    // Some models supply all of their colour through the base map, without vertex colours.
    constexpr GLuint baseUnit = 7; // uBaseColor in mesh.frag
    const bool textured = !pbr && legacyBaseColor;
    GLint previousBase = 0;
    if (textured) glGetIntegeri_v(GL_TEXTURE_BINDING_2D, baseUnit, &previousBase);
    glBindVertexArray(m_vertexArray);
    for (const auto& part : m_parts) {
        if (pbr) {
            library.Bind(shader, part.material);
        } else {
            shader.SetVec4("uBaseColorFactor", part.material.factors.baseColor);
            if (textured) {
                const GLuint base = part.material.maps[BaseColor];
                shader.SetInt("uLegacyBaseColor", base != 0);
                if (base) glBindTextureUnit(baseUnit, base);
            }
        }
        glDrawElements(GL_TRIANGLES, part.indexCount, GL_UNSIGNED_INT,
                       reinterpret_cast<const void*>(part.firstIndex * sizeof(std::uint32_t)));
    }
    glBindVertexArray(0);
    if (textured) {
        shader.SetInt("uLegacyBaseColor", 0);
        glBindTextureUnit(baseUnit, static_cast<GLuint>(previousBase));
    }
}
