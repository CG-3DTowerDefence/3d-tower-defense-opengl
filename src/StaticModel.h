#pragma once

#include "MaterialData.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct StaticVertex {
    glm::vec3 position{0.0F};
    glm::vec3 color{1.0F};
    glm::vec3 normal{0.0F, 1.0F, 0.0F};
    glm::vec2 uv{0.0F};
    glm::vec4 tangent{1.0F, 0.0F, 0.0F, 1.0F};
};

// Pure CPU glTF 2.0 static mesh loader (via cgltf). Does not touch OpenGL,
// so unit tests (model_test) can validate geometry, normals, UVs, and bounds.
class StaticModel {
public:
    bool Load(const std::filesystem::path& path, std::string& error);
    // Node-local variant used by StaticRig: geometry stays in each glTF node's
    // local space and partNodes receives the owning node index per material part.
    bool LoadLocal(const std::filesystem::path& path, std::string& error,
                   std::vector<int>& partNodes);

    const std::vector<StaticVertex>& Vertices() const { return m_vertices; }
    const std::vector<std::uint32_t>& Indices() const { return m_indices; }
    const std::vector<MaterialPart>& Parts() const { return m_parts; }
    const std::vector<MaterialImage>& Images() const { return m_images; }
    glm::vec3 BoundsMin() const { return m_boundsMin; }
    glm::vec3 BoundsMax() const { return m_boundsMax; }

private:
    bool LoadImpl(const std::filesystem::path& path, std::string& error, bool bakeNodeTransforms,
                  std::vector<int>* partNodes);
    std::vector<StaticVertex> m_vertices;
    std::vector<std::uint32_t> m_indices;
    std::vector<MaterialPart> m_parts;
    std::vector<MaterialImage> m_images;
    glm::vec3 m_boundsMin{0.0F};
    glm::vec3 m_boundsMax{0.0F};
};
