#pragma once

#include "MaterialData.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct SkinnedVertex {
    glm::vec3 position{0.0F};
    glm::vec3 normal{0.0F, 1.0F, 0.0F};
    glm::vec3 color{1.0F};
    glm::uvec4 joints{0U};
    glm::vec4 weights{1.0F, 0.0F, 0.0F, 0.0F};
    glm::vec4 tangent{1.0F, 0.0F, 0.0F, 1.0F};
    glm::vec4 baseMrUv{0.0F};
    glm::vec4 normalAoUv{0.0F};
    glm::vec2 emissiveUv{0.0F};
    float alpha = 1.0F;
};

struct Bone {
    std::string name;
    int parent = -1;
    glm::vec3 bindTranslation{0.0F};
    glm::quat bindRotation{1.0F, 0.0F, 0.0F, 0.0F};
    glm::vec3 bindScale{1.0F};
    glm::mat4 inverseBind{1.0F};
};

struct Vec3Key {
    float time = 0.0F;
    glm::vec3 value{0.0F};
};

struct QuatKey {
    float time = 0.0F;
    glm::quat value{1.0F, 0.0F, 0.0F, 0.0F};
};

struct BoneAnimation {
    std::vector<Vec3Key> translation;
    std::vector<QuatKey> rotation;
    std::vector<Vec3Key> scale;
};

struct AnimationClip {
    std::string name;
    float duration = 0.0F;
    std::vector<BoneAnimation> bones;
};

// glTF skinned mesh + animation data. Does not touch OpenGL, so it can be
// loaded and evaluated in unit tests.
class SkinnedModel {
public:
    static constexpr int kMaxBones = 64;

    bool Load(const std::filesystem::path& path, std::string& error);

    const std::vector<SkinnedVertex>& Vertices() const { return m_vertices; }
    const std::vector<std::uint32_t>& Indices() const { return m_indices; }
    const std::vector<Bone>& Bones() const { return m_bones; }
    const std::vector<AnimationClip>& Clips() const { return m_clips; }
    const std::vector<MaterialImage>& Images() const { return m_images; }
    const std::vector<MaterialPart>& Parts() const { return m_parts; }

    int FindClip(std::string_view name) const;

    // Samples the clip at `time` (clamped to the clip duration) and writes one
    // skinning matrix per bone. Bind pose is used when clip < 0.
    void ComputeJointMatrices(int clipIndex, float time,
                              std::vector<glm::mat4>& out) const;

private:
    bool BuildMesh(const void* data, std::string& error);

    std::vector<SkinnedVertex> m_vertices;
    std::vector<std::uint32_t> m_indices;
    std::vector<Bone> m_bones;
    std::vector<AnimationClip> m_clips;
    std::vector<int> m_boneOrder;
    std::vector<MaterialImage> m_images;
    std::vector<MaterialPart> m_parts;
};
