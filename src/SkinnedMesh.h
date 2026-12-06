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
    void DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr) const;

private:
    void Release();

    GLuint m_vertexArray = 0;
    GLuint m_vertexBuffer = 0;
    GLuint m_indexBuffer = 0;
    GLsizei m_indexCount = 0;
    struct DrawPart {
        PbrMaterial material;
        std::size_t firstIndex;
        GLsizei indexCount;
    };
    std::vector<DrawPart> m_parts;
    std::vector<std::unique_ptr<Texture2D>> m_textures;
};
