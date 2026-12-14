#include "TowerRigPose.h"

#include <algorithm>
#include <cmath>

void ApplyFrameOverride(std::vector<glm::mat4>& world, const std::vector<int>& parents,
                        int node, const glm::mat4& extra) {
    if (world.empty() || node < 0 || node >= static_cast<int>(world.size())) {
        return;
    }
    const std::size_t target = static_cast<std::size_t>(node);
    const glm::mat4 anchor = world[target] * extra * glm::inverse(world[target]);
    for (std::size_t i = 0; i < world.size(); ++i) {
        int p = static_cast<int>(i);
        bool descendant = false;
        while (p >= 0 && p < static_cast<int>(parents.size())) {
            if (p == node) {
                descendant = true;
                break;
            }
            p = parents[static_cast<std::size_t>(p)];
        }
        if (descendant) {
            world[i] = anchor * world[i];
        }
    }
}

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
                          std::vector<glm::mat4>& world) {
    if (rig.NodeCount() <= 0) {
        return;
    }
    const td::TowerAnimSelection selection = td::SelectTowerAnimation(combat);
    int clip = rig.FindAnimation(selection.trackName);
    if (clip < 0 && !selection.loop) {
        clip = rig.FindAnimation("Attack");
    }
    if (clip < 0) {
        clip = idleClip; // 缺轨防呆：退回 Idle，绝不基础姿势僵死
    }
    const float dt = std::max(0.0F, deltaSeconds);
    const auto count = static_cast<std::size_t>(rig.NodeCount());
    runtime.sampleScratch.resize(count);
    world.resize(count);
    rig.SampleWorld(clip, selection.sampleTimeSec, selection.loop || clip == idleClip,
                    world.data(), runtime.sampleScratch);

    // 运行时接管（采样后、绘制前）
    runtime.curYawRad = (specialistLockYaw || cls == td::TowerClass::Specialist)
        ? 0.0F
        : td::MoveTowardsAngle(runtime.curYawRad, 0.0F, 10.0F * dt);
    const float targetRoll = (cls == td::TowerClass::Sniper &&
                              combat.mode == td::TowerMode::Sniper_Fan)
        ? glm::half_pi<float>() : 0.0F;
    runtime.curRollRad = td::MoveTowardsScalar(runtime.curRollRad, targetRoll, 6.0F * dt);
    const float targetShield = (cls == td::TowerClass::Defender && combat.skillActive)
        ? 1.85F : 1.0F;
    runtime.curShieldScale = td::MoveTowardsScalar(runtime.curShieldScale, targetShield, 4.0F * dt);

    ApplyFrameOverride(world, rig.Parents(), turretNode,
                       glm::rotate(glm::mat4(1.0F), runtime.curYawRad, glm::vec3{0.0F, 1.0F, 0.0F}));
    ApplyFrameOverride(world, rig.Parents(), bowNode,
                       glm::rotate(glm::mat4(1.0F), runtime.curRollRad, glm::vec3{0.0F, 0.0F, 1.0F}));
    ApplyFrameOverride(world, rig.Parents(), shieldNode,
                       glm::scale(glm::mat4(1.0F), glm::vec3{runtime.curShieldScale}));
}
