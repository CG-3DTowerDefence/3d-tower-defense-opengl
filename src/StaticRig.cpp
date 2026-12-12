#include "StaticRig.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <cgltf.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

namespace {

struct CgltfDeleter {
    void operator()(cgltf_data* data) const {
        if (data != nullptr) cgltf_free(data);
    }
};

glm::vec4 ReadKeyValue(const cgltf_accessor* accessor, cgltf_size index, int components) {
    float values[4]{0.0F, 0.0F, 0.0F, 0.0F};
    cgltf_accessor_read_float(accessor, index, values, static_cast<cgltf_size>(components));
    return {values[0], values[1], values[2], values[3]};
}

int AnimationPath(cgltf_animation_path_type path) {
    switch (path) {
        case cgltf_animation_path_type_translation: return 0;
        case cgltf_animation_path_type_rotation: return 1;
        case cgltf_animation_path_type_scale: return 2;
        default: return -1;
    }
}

} // namespace

bool StaticRig::Load(const std::filesystem::path& path, std::string& error) {
    m_partNodes.clear();
    m_parents.clear();
    m_restLocal.clear();
    m_nodeNames.clear();
    m_order.clear();
    m_animations.clear();
    m_boundsMin = glm::vec3{0.0F};
    m_boundsMax = glm::vec3{0.0F};

    if (!m_geometry.LoadLocal(path, error, m_partNodes)) {
        return false;
    }

    cgltf_options options{};
    cgltf_data* raw = nullptr;
    const std::string pathStr = path.string();
    if (cgltf_parse_file(&options, pathStr.c_str(), &raw) != cgltf_result_success) {
        error = "Failed to parse rig glTF: " + pathStr;
        return false;
    }
    std::unique_ptr<cgltf_data, CgltfDeleter> data(raw);
    if (cgltf_load_buffers(&options, data.get(), pathStr.c_str()) != cgltf_result_success) {
        error = "Failed to load rig glTF buffers: " + pathStr;
        return false;
    }

    const cgltf_size nodeCount = data->nodes_count;
    m_parents.assign(nodeCount, -1);
    m_restLocal.assign(nodeCount, glm::mat4{1.0F});
    m_nodeNames.resize(nodeCount);
    for (cgltf_size i = 0; i < nodeCount; ++i) {
        const cgltf_node& node = data->nodes[i];
        m_nodeNames[i] = node.name != nullptr ? node.name : "Node";
        if (node.parent != nullptr) {
            m_parents[i] = static_cast<int>(node.parent - data->nodes);
        }
        cgltf_float local[16];
        cgltf_node_transform_local(&node, local);
        m_restLocal[i] = glm::make_mat4(local);
    }

    // Parents must precede children for the world-matrix pass.
    std::vector<bool> visited(nodeCount, false);
    const auto visit = [&](auto&& self, cgltf_size index) -> void {
        if (visited[index]) return;
        if (m_parents[index] >= 0) self(self, static_cast<cgltf_size>(m_parents[index]));
        if (!visited[index]) {
            visited[index] = true;
            m_order.push_back(static_cast<int>(index));
        }
    };
    if (data->scene != nullptr) {
        for (cgltf_size i = 0; i < data->scene->nodes_count; ++i) {
            const cgltf_node* root = data->scene->nodes[i];
            if (root != nullptr) {
                visit(visit, static_cast<cgltf_size>(root - data->nodes));
            }
        }
    }
    for (cgltf_size i = 0; i < nodeCount; ++i) visit(visit, i);

    // Rest-pose world bounds from accessor min/max corners.
    std::vector<glm::mat4> restWorld;
    RestWorld(restWorld);
    m_boundsMin = glm::vec3{1.0e9F};
    m_boundsMax = glm::vec3{-1.0e9F};
    for (cgltf_size i = 0; i < nodeCount; ++i) {
        const cgltf_node& node = data->nodes[i];
        if (node.mesh == nullptr) continue;
        for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
            const cgltf_primitive& prim = node.mesh->primitives[p];
            const cgltf_accessor* pos = nullptr;
            for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                if (prim.attributes[a].type == cgltf_attribute_type_position) {
                    pos = prim.attributes[a].data;
                    break;
                }
            }
            if (pos == nullptr || pos->count == 0 || pos->min == nullptr || pos->max == nullptr) continue;
            for (int corner = 0; corner < 8; ++corner) {
                const glm::vec3 local{
                    (corner & 1) ? pos->max[0] : pos->min[0],
                    (corner & 2) ? pos->max[1] : pos->min[1],
                    (corner & 4) ? pos->max[2] : pos->min[2]};
                const glm::vec3 world = glm::vec3(restWorld[i] * glm::vec4(local, 1.0F));
                m_boundsMin = glm::min(m_boundsMin, world);
                m_boundsMax = glm::max(m_boundsMax, world);
            }
        }
    }
    if (m_boundsMin.x > m_boundsMax.x) {
        m_boundsMin = glm::vec3{0.0F};
        m_boundsMax = glm::vec3{0.0F};
    }

    m_animations.reserve(data->animations_count);
    for (cgltf_size a = 0; a < data->animations_count; ++a) {
        const cgltf_animation& animation = data->animations[a];
        RigAnimation out;
        out.name = animation.name != nullptr ? animation.name : ("Clip" + std::to_string(a));
        for (cgltf_size c = 0; c < animation.channels_count; ++c) {
            const cgltf_animation_channel& channel = animation.channels[c];
            const int pathKind = AnimationPath(channel.target_path);
            if (pathKind < 0 || channel.target_node == nullptr || channel.sampler == nullptr) continue;
            const cgltf_animation_sampler& sampler = *channel.sampler;
            const cgltf_accessor* input = sampler.input;
            const cgltf_accessor* output = sampler.output;
            if (input == nullptr || output == nullptr) continue;
            RigChannel outChannel;
            outChannel.node = static_cast<int>(channel.target_node - data->nodes);
            outChannel.path = pathKind;
            const cgltf_size keyCount = std::min(input->count, output->count);
            outChannel.keys.reserve(keyCount);
            float previousTime = 0.0F;
            for (cgltf_size k = 0; k < keyCount; ++k) {
                float time = 0.0F;
                cgltf_accessor_read_float(input, k, &time, 1);
                if (k > 0 && time < previousTime) time = previousTime;
                previousTime = time;
                RigKey key;
                key.time = time;
                key.value = ReadKeyValue(output, k, pathKind == 1 ? 4 : 3);
                if (pathKind == 1) {
                    const glm::quat q{key.value.w, key.value.x, key.value.y, key.value.z};
                    const glm::quat normalized = glm::dot(q, q) > 1.0e-12F ? glm::normalize(q) : glm::quat{1, 0, 0, 0};
                    key.value = {normalized.x, normalized.y, normalized.z, normalized.w};
                }
                outChannel.keys.push_back(key);
                out.duration = std::max(out.duration, time);
            }
            if (!outChannel.keys.empty()) {
                out.channels.push_back(std::move(outChannel));
            }
        }
        m_animations.push_back(std::move(out));
    }
    return true;
}

int StaticRig::FindAnimation(std::string_view name) const {
    for (std::size_t i = 0; i < m_animations.size(); ++i) {
        if (m_animations[i].name == name) return static_cast<int>(i);
    }
    for (std::size_t i = 0; i < m_animations.size(); ++i) {
        if (m_animations[i].name.size() != name.size()) continue;
        bool equal = true;
        for (std::size_t c = 0; c < name.size(); ++c) {
            if (std::tolower(static_cast<unsigned char>(m_animations[i].name[c])) !=
                std::tolower(static_cast<unsigned char>(name[c]))) {
                equal = false;
                break;
            }
        }
        if (equal) return static_cast<int>(i);
    }
    return -1;
}

StaticRig::NodePose StaticRig::PoseFromMatrix(const glm::mat4& matrix) {
    NodePose pose;
    glm::vec3 skew{0.0F};
    glm::vec4 perspective{0.0F};
    glm::decompose(matrix, pose.scale, pose.rotation, pose.translation, skew, perspective);
    if (glm::dot(pose.rotation, pose.rotation) < 1.0e-12F) {
        pose.rotation = glm::quat{1.0F, 0.0F, 0.0F, 0.0F};
    }
    return pose;
}

void StaticRig::BuildWorld(const std::vector<NodePose>& poses, glm::mat4* world) const {
    for (const int index : m_order) {
        const auto i = static_cast<std::size_t>(index);
        const NodePose& pose = poses[i];
        glm::mat4 local = glm::translate(glm::mat4{1.0F}, pose.translation);
        local *= glm::mat4_cast(pose.rotation);
        local = glm::scale(local, pose.scale);
        const int parent = m_parents[i];
        world[i] = parent >= 0 ? world[static_cast<std::size_t>(parent)] * local : local;
    }
}

void StaticRig::RestWorld(std::vector<glm::mat4>& world) const {
    std::vector<NodePose> poses(m_restLocal.size());
    for (std::size_t i = 0; i < m_restLocal.size(); ++i) {
        poses[i] = PoseFromMatrix(m_restLocal[i]);
    }
    world.resize(poses.size());
    BuildWorld(poses, world.data());
}

void StaticRig::SampleWorld(int animation, float time, std::vector<glm::mat4>& world) const {
    std::vector<NodePose> poses(m_restLocal.size());
    world.resize(poses.size());
    SampleWorld(animation, time, true, world.data(), poses);
}

void StaticRig::SampleWorld(int animation, float time, bool loop, glm::mat4* world,
                           std::vector<NodePose>& poses) const {
    for (std::size_t i = 0; i < m_restLocal.size(); ++i) {
        poses[i] = PoseFromMatrix(m_restLocal[i]);
    }
    if (animation >= 0 && animation < static_cast<int>(m_animations.size())) {
        const RigAnimation& clip = m_animations[static_cast<std::size_t>(animation)];
        const float duration = std::max(clip.duration, 0.0001F);
        const float sampleTime = loop ? std::fmod(std::max(0.0F, time), duration)
                                      : std::clamp(time, 0.0F, duration);
        for (const RigChannel& channel : clip.channels) {
            if (channel.node < 0 || channel.node >= static_cast<int>(poses.size())) continue;
            NodePose& pose = poses[static_cast<std::size_t>(channel.node)];
            const auto& keys = channel.keys;
            if (keys.empty()) continue;
            std::size_t right = 1;
            while (right < keys.size() && keys[right].time < sampleTime) ++right;
            const RigKey& a = keys[std::min(right - 1, keys.size() - 1)];
            const RigKey& b = keys[std::min(right, keys.size() - 1)];
            const float span = std::max(b.time - a.time, 1.0e-5F);
            const float t = std::clamp((sampleTime - a.time) / span, 0.0F, 1.0F);
            if (channel.path == 1) {
                const glm::quat qa{a.value.w, a.value.x, a.value.y, a.value.z};
                const glm::quat qb{b.value.w, b.value.x, b.value.y, b.value.z};
                pose.rotation = glm::normalize(glm::slerp(qa, qb, t));
            } else {
                const glm::vec3 va{a.value};
                const glm::vec3 vb{b.value};
                if (channel.path == 0) {
                    pose.translation = glm::mix(va, vb, t);
                } else {
                    pose.scale = glm::mix(va, vb, t);
                }
            }
        }
    }
    BuildWorld(poses, world);
}
