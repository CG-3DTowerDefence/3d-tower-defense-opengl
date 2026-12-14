#pragma once
// 8 职业 glTF 姿态求值：F10 展示场与主战场共用同一份实现（零 GL 依赖）。
// 调用方只读 td::TowerCombatState，绝不反写逻辑。
#include "StaticRig.h"
#include "TowerRenderSnapshot.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

// 查找重装护盾缩放根节点：优先匹配包含 Barrier/Shield 且带 Root 后缀的父节点
// （例如 Shu_BarrierHalo_Root），避免误绑子节点导致 CoreLine 与 Glass 分离。
inline int FindTowerShieldNode(const std::vector<std::string>& nodeNames) {
    int fallback = -1;
    for (std::size_t i = 0; i < nodeNames.size(); ++i) {
        const std::string& name = nodeNames[i];
        if (name.find("Barrier") != std::string::npos ||
            name.find("Shield") != std::string::npos) {
            if (name.find("Root") != std::string::npos) {
                return static_cast<int>(i);
            }
            if (fallback < 0) {
                fallback = static_cast<int>(i);
            }
        }
    }
    return fallback;
}

// 在节点的自身坐标系里插入一个额外变换，并同步作用到它的全部后代节点。
// world[i] = world[node] * chain  =>  world[i]' = world[node] * extra * chain
void ApplyFrameOverride(std::vector<glm::mat4>& world, const std::vector<int>& parents,
                        int node, const glm::mat4& extra);

struct TowerRigRuntime {
    float curYawRad = 0.0f;
    float curRollRad = 0.0f;
    float curShieldScale = 1.0f;
    std::vector<StaticRig::NodePose> sampleScratch;
};

// 采样 NLA 轨道 + 施加三项运行时接管（Turret_Yaw / Bow_Pitch_Roll / 护盾外扩）。
// specialistLockYaw：特种严格锁定部署朝向，其余职业按平滑转向部署朝向。
void EvaluateTowerRigPose(const StaticRig& rig,
                          int idleClip,
                          int turretNode,
                          int bowNode,
                          int shieldNode,
                          td::TowerClass cls,
                          const td::TowerCombatState& combat,
                          bool specialistLockYaw,
                          float deltaSeconds,
                          TowerRigRuntime& runtime,
                          std::vector<glm::mat4>& world);
