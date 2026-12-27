#pragma once

#include "SkinnedModel.h"
#include "PbrMaterial.h"

// OpenGL buffer for SkinnedModel vertices. Kept separate from the loader so
// animation/model data can be tested without a GL context.
class SkinnedMesh {
public:
    SkinnedMesh(const SkinnedModel& model, const std::filesystem::path& imageDirectory);
    ~SkinnedMesh();

    SkinnedMesh(const SkinnedMesh&) = delete;
    SkinnedMesh& operator=(const SkinnedMesh&) = delete;
    SkinnedMesh(SkinnedMesh&& other) noexcept;
    SkinnedMesh& operator=(SkinnedMesh&& other) noexcept;

    void Draw() const;
    void DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr,
                       bool legacyBaseColor = false) const;
    glm::vec3 BoundsMin() const { return m_boundsMin; }
    glm::vec3 BoundsMax() const { return m_boundsMax; }

private:
    void Release();

    GLuint m_vertexArray = 0;
    GLuint m_vertexBuffer = 0;
    GLuint m_indexBuffer = 0;
    GLsizei m_indexCount = 0;
    glm::vec3 m_boundsMin{0.0F};
    glm::vec3 m_boundsMax{0.0F};
    struct DrawPart {
        PbrMaterial material;
        std::size_t firstIndex;
        GLsizei indexCount;
    };
    std::vector<DrawPart> m_parts;
    std::vector<std::unique_ptr<Texture2D>> m_textures;
};
