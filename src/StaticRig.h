#pragma once

#include "StaticModel.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Node-animated static glTF rig (no skin). Tower models authored in Blender use
// object/node TRS animation (Idle / Attack) rather than armature skins, so this
// loader keeps the node hierarchy and samples those channels for rendering.
struct RigKey {
    float time = 0.0F;
    glm::vec4 value{0.0F};
};

struct RigChannel {
    int node = -1;
    int path = 0; // 0 translation, 1 rotation, 2 scale
    std::vector<RigKey> keys;
};

struct RigAnimation {
    std::string name;
    float duration = 0.0F;
    std::vector<RigChannel> channels;
};

class StaticRig {
public:
    bool Load(const std::filesystem::path& path, std::string& error);

    const StaticModel& Geometry() const { return m_geometry; }
    const std::vector<int>& PartNodes() const { return m_partNodes; }
    const std::vector<int>& Parents() const { return m_parents; }
    const std::vector<glm::mat4>& RestLocal() const { return m_restLocal; }
    const std::vector<std::string>& NodeNames() const { return m_nodeNames; }
    const std::vector<RigAnimation>& Animations() const { return m_animations; }
    int NodeCount() const { return static_cast<int>(m_parents.size()); }
    int FindAnimation(std::string_view name) const;
    glm::vec3 BoundsMin() const { return m_boundsMin; }
    glm::vec3 BoundsMax() const { return m_boundsMax; }
    float Height() const { return m_boundsMax.y - m_boundsMin.y; }

    struct NodePose {
        glm::vec3 translation{0.0F};
        glm::quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
        glm::vec3 scale{1.0F};
    };
    void RestWorld(std::vector<glm::mat4>& world) const;
    void SampleWorld(int animation, float time, std::vector<glm::mat4>& world) const;
    // Caller supplies NodeCount() matrices and a pre-sized scratch buffer.
    void SampleWorld(int animation, float time, bool loop, glm::mat4* world,
                     std::vector<NodePose>& poses) const;

private:
    void BuildWorld(const std::vector<NodePose>& poses, glm::mat4* world) const;
    static NodePose PoseFromMatrix(const glm::mat4& matrix);

    StaticModel m_geometry;
    std::vector<int> m_partNodes;
    std::vector<int> m_parents;
    std::vector<glm::mat4> m_restLocal;
    std::vector<std::string> m_nodeNames;
    std::vector<int> m_order;
    std::vector<RigAnimation> m_animations;
    glm::vec3 m_boundsMin{0.0F};
    glm::vec3 m_boundsMax{0.0F};
};
