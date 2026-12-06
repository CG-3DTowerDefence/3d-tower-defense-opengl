#define GLM_ENABLE_EXPERIMENTAL
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include "SkinnedModel.h"

#include <array>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace {

const cgltf_attribute* FindAttribute(const cgltf_primitive& primitive,
                                     cgltf_attribute_type type) {
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
        if (primitive.attributes[i].type == type) {
            return &primitive.attributes[i];
        }
    }
    return nullptr;
}

void NodeTransform(const cgltf_node& node, glm::vec3& translation,
                   glm::quat& rotation, glm::vec3& scale) {
    if (node.has_matrix != 0) {
        const glm::mat4 matrix = glm::make_mat4(node.matrix);
        glm::vec3 skew;
        glm::vec4 perspective;
        glm::decompose(matrix, scale, rotation, translation, skew, perspective);
        return;
    }

    if (node.has_translation != 0) {
        translation = glm::vec3(node.translation[0], node.translation[1],
                                node.translation[2]);
    }
    if (node.has_rotation != 0) {
        rotation = glm::quat(node.rotation[3], node.rotation[0],
                             node.rotation[1], node.rotation[2]);
    }
    if (node.has_scale != 0) {
        scale = glm::vec3(node.scale[0], node.scale[1], node.scale[2]);
    }
}

glm::vec3 SampleVec3(const std::vector<Vec3Key>& keys, float time,
                     const glm::vec3& fallback) {
    if (keys.empty()) {
        return fallback;
    }
    if (time <= keys.front().time) {
        return keys.front().value;
    }
    if (time >= keys.back().time) {
        return keys.back().value;
    }
    const auto next = std::upper_bound(
        keys.begin(), keys.end(), time,
        [](float value, const Vec3Key& key) { return value < key.time; });
    const auto current = next - 1;
    const float span = next->time - current->time;
    const float alpha = span > 0.0F ? (time - current->time) / span : 0.0F;
    return glm::mix(current->value, next->value, alpha);
}

glm::quat SampleQuat(const std::vector<QuatKey>& keys, float time,
                     const glm::quat& fallback) {
    if (keys.empty()) {
        return fallback;
    }
    if (time <= keys.front().time) {
        return keys.front().value;
    }
    if (time >= keys.back().time) {
        return keys.back().value;
    }
    const auto next = std::upper_bound(
        keys.begin(), keys.end(), time,
        [](float value, const QuatKey& key) { return value < key.time; });
    const auto current = next - 1;
    const float span = next->time - current->time;
    const float alpha = span > 0.0F ? (time - current->time) / span : 0.0F;
    return glm::normalize(glm::slerp(current->value, next->value, alpha));
}

} // namespace

int SkinnedModel::FindClip(std::string_view name) const {
    for (std::size_t i = 0; i < m_clips.size(); ++i) {
        if (m_clips[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool SkinnedModel::Load(const std::filesystem::path& path, std::string& error) {
    m_vertices.clear();
    m_indices.clear();
    m_bones.clear();
    m_clips.clear();
    m_boneOrder.clear();

    cgltf_options options{};
    cgltf_data* raw = nullptr;
    const std::string file = path.string();
    cgltf_result result = cgltf_parse_file(&options, file.c_str(), &raw);
    if (result != cgltf_result_success) {
        error = "Could not parse glTF model: " + file;
        return false;
    }
    std::unique_ptr<cgltf_data, void (*)(cgltf_data*)> data(raw, cgltf_free);

    result = cgltf_load_buffers(&options, raw, file.c_str());
    if (result != cgltf_result_success) {
        error = "Could not load glTF buffers: " + file;
        return false;
    }

    const cgltf_node* meshNode = nullptr;
    for (cgltf_size i = 0; i < data->nodes_count; ++i) {
        if (data->nodes[i].mesh != nullptr && data->nodes[i].skin != nullptr) {
            meshNode = &data->nodes[i];
            break;
        }
    }
    if (meshNode == nullptr) {
        error = "glTF has no skinned mesh node: " + file;
        return false;
    }

    std::vector<int> nodeParent(data->nodes_count, -1);
    for (cgltf_size i = 0; i < data->nodes_count; ++i) {
        const cgltf_node& node = data->nodes[i];
        for (cgltf_size child = 0; child < node.children_count; ++child) {
            const auto index =
                static_cast<std::size_t>(node.children[child] - data->nodes);
            if (index < nodeParent.size()) {
                nodeParent[index] = static_cast<int>(i);
            }
        }
    }

    const cgltf_skin& skin = *meshNode->skin;
    if (skin.joints_count == 0 || skin.joints_count > kMaxBones) {
        error = "glTF skin must contain 1 to 64 joints: " + file;
        return false;
    }
    std::vector<int> nodeToBone(data->nodes_count, -1);
    m_bones.reserve(skin.joints_count);

    for (cgltf_size joint = 0; joint < skin.joints_count; ++joint) {
        const cgltf_node& node = *skin.joints[joint];
        const auto nodeIndex = static_cast<std::size_t>(&node - data->nodes);
        nodeToBone[nodeIndex] = static_cast<int>(joint);

        Bone bone;
        bone.name = node.name != nullptr ? node.name : "Bone";
        NodeTransform(node, bone.bindTranslation, bone.bindRotation, bone.bindScale);

        if (skin.inverse_bind_matrices != nullptr) {
            float values[16]{};
            if (cgltf_accessor_read_float(skin.inverse_bind_matrices, joint,
                                          values, 16) != 0) {
                bone.inverseBind = glm::make_mat4(values);
            }
        }
        m_bones.push_back(std::move(bone));
    }

    for (cgltf_size joint = 0; joint < skin.joints_count; ++joint) {
        const cgltf_node& node = *skin.joints[joint];
        const auto nodeIndex = static_cast<std::size_t>(&node - data->nodes);
        const int parentNode = nodeParent[nodeIndex];
        if (parentNode >= 0 &&
            nodeToBone[static_cast<std::size_t>(parentNode)] >= 0) {
            m_bones[joint].parent = nodeToBone[static_cast<std::size_t>(parentNode)];
        }
    }

    // Parent-first order for the world transform pass.
    std::vector<bool> added(m_bones.size(), false);
    for (std::size_t i = 0; i < m_bones.size(); ++i) {
        std::vector<int> chain;
        int bone = static_cast<int>(i);
        while (bone >= 0 && !added[static_cast<std::size_t>(bone)] &&
               chain.size() <= m_bones.size()) {
            chain.push_back(bone);
            bone = m_bones[static_cast<std::size_t>(bone)].parent;
        }
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            if (!added[static_cast<std::size_t>(*it)]) {
                m_boneOrder.push_back(*it);
                added[static_cast<std::size_t>(*it)] = true;
            }
        }
    }

    if (!BuildMesh(raw, error)) {
        return false;
    }

    for (cgltf_size animationIndex = 0; animationIndex < data->animations_count;
         ++animationIndex) {
        const cgltf_animation& animation = data->animations[animationIndex];
        AnimationClip clip;
        clip.name = animation.name != nullptr
                        ? animation.name
                        : "Clip" + std::to_string(animationIndex);
        clip.bones.resize(m_bones.size());

        for (cgltf_size channelIndex = 0; channelIndex < animation.channels_count;
             ++channelIndex) {
            const cgltf_animation_channel& channel =
                animation.channels[channelIndex];
            if (channel.target_node == nullptr || channel.sampler == nullptr) {
                continue;
            }
            const auto nodeIndex = static_cast<std::size_t>(
                channel.target_node - data->nodes);
            const int bone = nodeToBone[nodeIndex];
            if (bone < 0) {
                continue;
            }

            const cgltf_accessor* input = channel.sampler->input;
            const cgltf_accessor* output = channel.sampler->output;
            if (input == nullptr || output == nullptr || input->count == 0) {
                continue;
            }

            const bool rotation =
                channel.target_path == cgltf_animation_path_type_rotation;
            const int components = rotation ? 4 : 3;
            const std::size_t keyCount = input->count;
            const std::size_t stride =
                output->count >= keyCount ? output->count / keyCount : 1;
            const std::size_t valueOffset = stride >= 3 ? 1 : 0;

            BoneAnimation& track = clip.bones[static_cast<std::size_t>(bone)];
            for (std::size_t key = 0; key < keyCount; ++key) {
                float time = 0.0F;
                if (cgltf_accessor_read_float(input, key, &time, 1) == 0) {
                    continue;
                }
                const std::size_t sampleIndex = key * stride + valueOffset;
                float value[4]{};
                if (cgltf_accessor_read_float(output, sampleIndex, value,
                                              components) == 0) {
                    continue;
                }
                clip.duration = std::max(clip.duration, time);
                if (rotation) {
                    track.rotation.push_back(
                        {time, glm::quat(value[3], value[0], value[1], value[2])});
                } else {
                    const glm::vec3 vec{value[0], value[1], value[2]};
                    if (channel.target_path ==
                        cgltf_animation_path_type_translation) {
                        track.translation.push_back({time, vec});
                    } else if (channel.target_path ==
                               cgltf_animation_path_type_scale) {
                        track.scale.push_back({time, vec});
                    }
                }
            }
        }
        m_clips.push_back(std::move(clip));
    }

    if (m_vertices.empty() || m_bones.empty()) {
        error = "glTF model has no usable vertices or bones: " + file;
        return false;
    }
    return true;
}

bool SkinnedModel::BuildMesh(const void* opaque, std::string& error) {
    const auto& data = *static_cast<const cgltf_data*>(opaque);

    const cgltf_node* meshNode = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (data.nodes[i].mesh != nullptr && data.nodes[i].skin != nullptr) {
            meshNode = &data.nodes[i];
            break;
        }
    }
    if (meshNode == nullptr || meshNode->mesh == nullptr) {
        error = "glTF has no skinned mesh";
        return false;
    }

    for (cgltf_size primitiveIndex = 0;
         primitiveIndex < meshNode->mesh->primitives_count; ++primitiveIndex) {
        const cgltf_primitive& primitive =
            meshNode->mesh->primitives[primitiveIndex];
        const cgltf_attribute* position =
            FindAttribute(primitive, cgltf_attribute_type_position);
        if (position == nullptr || position->data == nullptr) {
            continue;
        }
        const cgltf_attribute* normal =
            FindAttribute(primitive, cgltf_attribute_type_normal);
        const cgltf_attribute* joints =
            FindAttribute(primitive, cgltf_attribute_type_joints);
        const cgltf_attribute* weights =
            FindAttribute(primitive, cgltf_attribute_type_weights);
        const cgltf_attribute* color =
            FindAttribute(primitive, cgltf_attribute_type_color);

        glm::vec3 baseColor{1.0F};
        if (primitive.material != nullptr) {
            const auto& factor =
                primitive.material->pbr_metallic_roughness.base_color_factor;
            baseColor = {factor[0], factor[1], factor[2]};
        }

        const auto baseVertex = static_cast<std::uint32_t>(m_vertices.size());
        for (cgltf_size i = 0; i < position->data->count; ++i) {
            SkinnedVertex vertex;
            float values[4]{};
            if (cgltf_accessor_read_float(position->data, i, values, 3) == 0) {
                continue;
            }
            vertex.position = {values[0], values[1], values[2]};

            if (normal != nullptr && normal->data != nullptr &&
                cgltf_accessor_read_float(normal->data, i, values, 3) != 0) {
                vertex.normal = {values[0], values[1], values[2]};
            }

            glm::vec3 colorValue{1.0F};
            if (color != nullptr && color->data != nullptr) {
                if (cgltf_accessor_read_float(color->data, i, values, 3) != 0) {
                    colorValue = {values[0], values[1], values[2]};
                }
            }
            vertex.color = baseColor * colorValue;

            cgltf_uint jointValues[4]{};
            if (joints != nullptr && joints->data != nullptr) {
                cgltf_accessor_read_uint(joints->data, i, jointValues, 4);
            }
            vertex.joints = {jointValues[0], jointValues[1], jointValues[2],
                             jointValues[3]};
            if (glm::any(glm::greaterThanEqual(vertex.joints, glm::uvec4(static_cast<unsigned>(m_bones.size()))))) {
                error = "glTF vertex refers to a joint outside its skin";
                return false;
            }

            float weightValues[4]{1.0F, 0.0F, 0.0F, 0.0F};
            if (weights != nullptr && weights->data != nullptr) {
                cgltf_accessor_read_float(weights->data, i, weightValues, 4);
            }
            const float sum = weightValues[0] + weightValues[1] +
                              weightValues[2] + weightValues[3];
            if (sum > 0.0F) {
                for (float& weight : weightValues) {
                    weight /= sum;
                }
            } else {
                weightValues[0] = 1.0F;
            }
            vertex.weights = {weightValues[0], weightValues[1],
                              weightValues[2], weightValues[3]};

            m_vertices.push_back(vertex);
        }

        if (primitive.indices != nullptr) {
            for (cgltf_size i = 0; i < primitive.indices->count; ++i) {
                m_indices.push_back(
                    baseVertex + static_cast<std::uint32_t>(
                                     cgltf_accessor_read_index(primitive.indices, i)));
            }
        } else {
            for (cgltf_size i = 0; i < position->data->count; ++i) {
                m_indices.push_back(baseVertex + static_cast<std::uint32_t>(i));
            }
        }
    }

    return !m_vertices.empty() && !m_indices.empty();
}

void SkinnedModel::ComputeJointMatrices(int clipIndex, float time,
                                        std::vector<glm::mat4>& out) const {
    const auto boneCount = m_bones.size();
    out.resize(boneCount);
    if (boneCount == 0) {
        return;
    }

    const AnimationClip* clip = nullptr;
    if (clipIndex >= 0 && static_cast<std::size_t>(clipIndex) < m_clips.size()) {
        clip = &m_clips[static_cast<std::size_t>(clipIndex)];
    }

    float sampleTime = time;
    if (clip != nullptr && clip->duration > 0.0F) {
        sampleTime = std::clamp(time, 0.0F, clip->duration);
    }

    std::array<glm::mat4, kMaxBones> world;
    for (const int index : m_boneOrder) {
        const auto i = static_cast<std::size_t>(index);
        const Bone& bone = m_bones[i];
        glm::vec3 translation = bone.bindTranslation;
        glm::quat rotation = bone.bindRotation;
        glm::vec3 scale = bone.bindScale;

        if (clip != nullptr && i < clip->bones.size()) {
            const BoneAnimation& track = clip->bones[i];
            translation = SampleVec3(track.translation, sampleTime, translation);
            rotation = SampleQuat(track.rotation, sampleTime, rotation);
            scale = SampleVec3(track.scale, sampleTime, scale);
        }

        glm::mat4 matrix = glm::translate(glm::mat4{1.0F}, translation);
        matrix *= glm::mat4_cast(rotation);
        matrix = glm::scale(matrix, scale);
        world[i] = bone.parent >= 0 ? world[static_cast<std::size_t>(bone.parent)] * matrix : matrix;
    }

    for (std::size_t i = 0; i < boneCount; ++i) {
        out[i] = world[i] * m_bones[i].inverseBind;
    }
}
