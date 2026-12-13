#pragma once
// 8 职业 glTF 姿态求值：F10 展示场与主战场共用同一份实现（零 GL 依赖）。
// 调用方只读 td::TowerCombatState，绝不反写逻辑。
#include "StaticRig.h"
#include "TowerRenderSnapshot.h"

#include <glm/glm.hpp>

#include <vector>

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
