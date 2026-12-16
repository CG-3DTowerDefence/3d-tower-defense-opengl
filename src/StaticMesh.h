#pragma once

#include "PbrMaterial.h"
#include "StaticModel.h"

#include <glad/glad.h>

#include <filesystem>
#include <memory>
#include <vector>

// OpenGL GPU buffers + multi-material textured draw helper for StaticModel.
class StaticMesh {
public:
    explicit StaticMesh(const StaticModel& model, const std::filesystem::path& imageDirectory = {});
    ~StaticMesh();

    StaticMesh(const StaticMesh&) = delete;
    StaticMesh& operator=(const StaticMesh&) = delete;
    StaticMesh(StaticMesh&& other) noexcept;
    StaticMesh& operator=(StaticMesh&& other) noexcept;

    void Draw() const;
    void DrawSubPartGeometry(int partIndex) const;
    void DrawMaterials(const Shader& shader, const MaterialLibrary& library, bool pbr,
                       const glm::vec3* emissiveOverride = nullptr, float emissiveScale = 1.0F) const;
    void DrawSubPart(int partIndex, const Shader& shader, const MaterialLibrary& library, bool pbr) const;
    void DrawSubPartTextured(int partIndex, GLuint fallbackWhite, GLuint fallbackNormal, GLuint fallbackBlack) const;
    int PartCount() const { return static_cast<int>(m_parts.size()); }
    const PbrMaterial& PartMaterial(int partIndex) const {
        return m_parts[static_cast<std::size_t>(partIndex)].material;
    }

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
    std::vector<std::unique_ptr<Texture2D>> m_textures;
};
