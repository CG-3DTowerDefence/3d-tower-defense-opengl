// 第二步验收：NLA 轨道路由契约 + cgltf 纯节点 TRS 采样 + C++ 运行时节点接管。
// 全程零 OpenGL / GLFW / ImGui，可直接跑无窗口 CTest。
#define CGLTF_IMPLEMENTATION
#include "TowerAnimBridge.h"
#include "TowerRenderSnapshot.h"
#include "TowerRigPose.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>

namespace {

int failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

using namespace td;

TowerCombatState MakeTower(TowerClass cls,
                           TowerState state,
                           TowerMode mode = TowerMode::Default,
                           bool skillActive = false,
                           float animTime = 0.0f) {
    TowerCombatState t;
    t.cls = cls;
    t.state = state;
    t.mode = mode;
    t.skillActive = skillActive;
    t.animTimeSec = animTime;
    return t;
}

bool TrackIs(const TowerCombatState& t, const char* expected) {
    return std::strcmp(SelectTowerAnimation(t).trackName, expected) == 0;
}

bool SameMatrix(const glm::mat4& a, const glm::mat4& b, float eps) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            if (std::abs(a[c][r] - b[c][r]) > eps) return false;
        }
    }
    return true;
}

bool AllFinite(const glm::mat4& m) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            if (!std::isfinite(m[c][r])) return false;
        }
    }
    return true;
}

// 轨道总时长 = 所有 sampler 输入访问器最后一个关键帧时间的最大值
float AnimDuration(const cgltf_data* data, const char* name) {
    for (cgltf_size i = 0; i < data->animations_count; ++i) {
        const cgltf_animation& anim = data->animations[i];
        if (anim.name == nullptr || std::strcmp(anim.name, name) != 0) continue;
        float tMax = 0.0f;
        for (cgltf_size s = 0; s < anim.samplers_count; ++s) {
            const cgltf_accessor* in = anim.samplers[s].input;
            if (in == nullptr || in->count == 0) continue;
            float t = 0.0f;
            cgltf_accessor_read_float(in, in->count - 1, &t, 1);
            tMax = std::max(tMax, t);
        }
        return tMax;
    }
    return 0.0f;
}

// ---------------------------------------------------------------------------
// 1. 状态 -> NLA 轨道路由契约（8 职业 30 条轨道）
// ---------------------------------------------------------------------------
void TestTrackRouting() {
    // 狙击：Idle 循环 / 三模式普攻 / 技能覆盖
    Expect(TrackIs(MakeTower(TowerClass::Sniper, TowerState::Idle), "Idle"),
           "sniper idle routes to Idle");
    Expect(SelectTowerAnimation(MakeTower(TowerClass::Sniper, TowerState::Idle)).loop,
           "idle selection loops");
    Expect(TrackIs(MakeTower(TowerClass::Sniper, TowerState::Attacking), "Attack_Single"),
           "sniper default attack routes to Attack_Single");
    Expect(TrackIs(MakeTower(TowerClass::Sniper, TowerState::Attacking, TowerMode::Sniper_Fan),
                   "Attack_Triple"),
           "sniper fan attack routes to Attack_Triple");
    Expect(TrackIs(MakeTower(TowerClass::Sniper, TowerState::Attacking, TowerMode::Sniper_Pierce),
                   "Attack_Charged"),
           "sniper pierce attack routes to Attack_Charged");
    Expect(TrackIs(MakeTower(TowerClass::Sniper, TowerState::Attacking, TowerMode::Sniper_Precision,
                             true),
                   "Skill"),
           "sniper skill overrides the attack track");
    Expect(TrackIs(MakeTower(TowerClass::Sniper, TowerState::SkillStart), "Skill"),
           "sniper skill start routes to Skill");

    // 术士 / 先锋 / 辅助：统一 Attack / Skill
    Expect(TrackIs(MakeTower(TowerClass::Caster, TowerState::Attacking), "Attack"),
           "caster attack routes to Attack");
    Expect(TrackIs(MakeTower(TowerClass::Caster, TowerState::SkillStart), "Skill"),
           "caster skill start routes to Skill");
    Expect(TrackIs(MakeTower(TowerClass::Vanguard, TowerState::SkillStart), "Skill"),
           "vanguard skill start routes to Skill");
    Expect(TrackIs(MakeTower(TowerClass::Supporter, TowerState::SkillStart), "Skill"),
           "supporter skill start routes to Skill");

    // 近卫：起势 / 收刀 / 普攻
    Expect(TrackIs(MakeTower(TowerClass::Guard, TowerState::SkillStart), "Skill_Start"),
           "guard skill start routes to Skill_Start");
    Expect(TrackIs(MakeTower(TowerClass::Guard, TowerState::SkillEnd), "Skill_End"),
           "guard skill end routes to Skill_End");
    Expect(TrackIs(MakeTower(TowerClass::Guard, TowerState::Attacking), "Attack"),
           "guard in-skill attack routes to Attack");

    // 重装 / 医疗：起势走 Skill_Start
    Expect(TrackIs(MakeTower(TowerClass::Defender, TowerState::SkillStart), "Skill_Start"),
           "defender skill start routes to Skill_Start");
    Expect(TrackIs(MakeTower(TowerClass::Medic, TowerState::SkillStart), "Skill_Start"),
           "medic skill start routes to Skill_Start");

    // 特种：推 / 拉四轨
    Expect(TrackIs(MakeTower(TowerClass::Specialist, TowerState::Attacking, TowerMode::Specialist_Push),
                   "Attack_Push"),
           "specialist push attack routes to Attack_Push");
    Expect(TrackIs(MakeTower(TowerClass::Specialist, TowerState::Attacking, TowerMode::Specialist_Pull),
                   "Attack_Pull"),
           "specialist pull attack routes to Attack_Pull");
    Expect(TrackIs(MakeTower(TowerClass::Specialist, TowerState::SkillStart, TowerMode::Specialist_Push),
                   "Skill_Push"),
           "specialist push skill routes to Skill_Push");
    {
        auto pull = MakeTower(TowerClass::Specialist, TowerState::SkillStart, TowerMode::Specialist_Pull);
        pull.activeSkillMode = TowerMode::Specialist_Pull;
        Expect(TrackIs(pull, "Skill_Pull"),
               "specialist pull skill routes to Skill_Pull");
    }

    // 采样时间必须严格等于无头 animTimeSec（渲染层绝不反推）
    {
        const auto sel = SelectTowerAnimation(
            MakeTower(TowerClass::Sniper, TowerState::Attacking, TowerMode::Default, false, 0.123f));
        Expect(std::abs(sel.sampleTimeSec - 0.123f) < 1e-6f,
               "sample time follows the headless animTimeSec");
        Expect(!sel.loop, "attack selection does not loop");
    }

    // 近卫技能激活期攻击空窗：定格 Skill_Start 末帧，严禁回退 Idle
    {
        const TowerCombatState t = MakeTower(TowerClass::Guard, TowerState::Idle, TowerMode::Default, true);
        const auto sel = SelectTowerAnimation(t);
        Expect(std::strcmp(sel.trackName, "Skill_Start") == 0,
               "guard skill window freezes on Skill_Start instead of Idle");
        Expect(std::abs(sel.sampleTimeSec - FrameToSec(15)) < 1e-6f,
               "guard freeze samples the Skill_Start end frame (15f = 0.5s)");
        Expect(!sel.loop, "guard freeze does not loop");
    }
}

// ---------------------------------------------------------------------------
// 2. 未绑定求值器必须安全空转
// ---------------------------------------------------------------------------
void TestUnboundAnimator() {
    GltfNodeAnimator animator;
    glm::mat4 out(1.0f);
    animator.Evaluate(TowerAnimSelection{"Idle", 0.5f, true}, TowerNodeOverrides{}, glm::mat4(1.0f));
    Expect(!animator.TryGetNodeWorldMatrix("Socket_Muzzle", out),
           "unbound animator rejects socket queries");
    Expect(!animator.IsNodeVisible(0), "unbound animator reports no visible nodes");
    Expect(animator.FindNodeIndex("Turret_Yaw") == -1, "unbound animator has no node indices");
    Expect(animator.GetWorldMatrices().empty(), "unbound animator has no world matrices");
}

// ---------------------------------------------------------------------------
// 3. 真实 GLB：采样 / 运行时覆盖 / 挂点矩阵
// ---------------------------------------------------------------------------
void TestSniperGlbBridge() {
    const std::string path = std::string(TD_ASSET_DIR) + "/models/tower_sniper_sami_longbow_pbr.glb";
    cgltf_options options{};
    cgltf_data* raw = nullptr;
    if (cgltf_parse_file(&options, path.c_str(), &raw) != cgltf_result_success || raw == nullptr) {
        Expect(false, "sniper glb parses headlessly");
        return;
    }
    std::unique_ptr<cgltf_data, void (*)(cgltf_data*)> data(raw, cgltf_free);
    Expect(cgltf_load_buffers(&options, raw, path.c_str()) == cgltf_result_success,
           "sniper glb buffers load");

    GltfNodeAnimator animator;
    animator.Bind(raw);
    Expect(!animator.GetWorldMatrices().empty(), "animator binds node transforms");
    Expect(animator.FindNodeIndex("Turret_Yaw") >= 0 &&
           animator.FindNodeIndex("Bow_Pitch_Roll") >= 0 &&
           animator.FindNodeIndex("Base_Static") >= 0 &&
           animator.FindNodeIndex("Socket_Muzzle") >= 0,
           "sniper rig exposes Turret_Yaw / Bow_Pitch_Roll / Base_Static / Socket_Muzzle");

    const float dur = AnimDuration(raw, "Attack_Single");
    Expect(dur > 1e-3f, "Attack track has a real duration");

    TowerNodeOverrides ov{};
    glm::mat4 idleMuzzle(1.0f);
    animator.Evaluate(TowerAnimSelection{"Idle", 0.3f, true}, ov, glm::mat4(1.0f));
    Expect(animator.TryGetNodeWorldMatrix("Socket_Muzzle", idleMuzzle),
           "Socket_Muzzle world matrix is queryable");
    Expect(AllFinite(idleMuzzle), "Socket_Muzzle matrix is finite");
    {
        glm::mat4 missing(1.0f);
        Expect(!animator.TryGetNodeWorldMatrix("Socket_DoesNotExist", missing),
               "unknown socket name is rejected");
    }

    // 3a. Attack 轨道真的驱动了骨架
    glm::mat4 attackA(1.0f), attackB(1.0f);
    animator.Evaluate(TowerAnimSelection{"Attack_Single", dur * 0.10f, false}, ov, glm::mat4(1.0f));
    animator.TryGetNodeWorldMatrix("Socket_Muzzle", attackA);
    animator.Evaluate(TowerAnimSelection{"Attack_Single", dur * 0.60f, false}, ov, glm::mat4(1.0f));
    animator.TryGetNodeWorldMatrix("Socket_Muzzle", attackB);
    Expect(!SameMatrix(attackA, attackB, 1e-4f), "Attack track animates the rig over time");
    Expect(!SameMatrix(idleMuzzle, attackA, 1e-4f), "Idle and Attack produce different poses");

    // 3b. loop 回绕 与 非 loop 钳制
    glm::mat4 loopWrapped(1.0f), loopBase(1.0f), clampEnd(1.0f), clampFar(1.0f);
    animator.Evaluate(TowerAnimSelection{"Attack_Single", 0.10f, true}, ov, glm::mat4(1.0f));
    animator.TryGetNodeWorldMatrix("Socket_Muzzle", loopBase);
    animator.Evaluate(TowerAnimSelection{"Attack_Single", dur + 0.10f, true}, ov, glm::mat4(1.0f));
    animator.TryGetNodeWorldMatrix("Socket_Muzzle", loopWrapped);
    Expect(SameMatrix(loopBase, loopWrapped, 1e-3f), "looping sample wraps back to the same phase");
    animator.Evaluate(TowerAnimSelection{"Attack_Single", dur, false}, ov, glm::mat4(1.0f));
    animator.TryGetNodeWorldMatrix("Socket_Muzzle", clampEnd);
    animator.Evaluate(TowerAnimSelection{"Attack_Single", dur + 10.0f, false}, ov, glm::mat4(1.0f));
    animator.TryGetNodeWorldMatrix("Socket_Muzzle", clampFar);
    Expect(SameMatrix(clampEnd, clampFar, 1e-4f), "non-looping sample clamps to the last key");

    // 3c. 缺轨回退：循环选择回退 Idle；非循环选择绝不播放任何轨道（基础姿势）
    {
        glm::mat4 fallbackLoop(1.0f);
        animator.Evaluate(TowerAnimSelection{"Nope_Track", 0.30f, true}, ov, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", fallbackLoop);
        glm::mat4 idlePose(1.0f);
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, ov, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", idlePose);
        Expect(SameMatrix(fallbackLoop, idlePose, 1e-4f),
               "a missing looping track falls back to Idle");

        glm::mat4 missingNonLoop(1.0f);
        animator.Evaluate(TowerAnimSelection{"Nope_Track", 0.30f, false}, ov, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", missingNonLoop);
        Expect(!SameMatrix(missingNonLoop, idlePose, 1e-4f),
               "a missing non-looping track stays on the base pose instead of Idle");
    }

    // 3d. Turret_Yaw 运行时接管：绕自身 Y 轴旋转 90°，挂点水平半径不变且相互垂直
    {
        glm::mat4 yawMat(1.0f), muzzle0(1.0f), muzzle1(1.0f);
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, TowerNodeOverrides{}, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Turret_Yaw", yawMat);
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", muzzle0);

        TowerNodeOverrides yawed{};
        yawed.turretYawRad = 1.5707963267948966f;
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, yawed, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", muzzle1);

        const glm::vec3 pivot(yawMat[3]);
        const glm::vec3 r0 = glm::vec3(muzzle0[3]) - pivot;
        const glm::vec3 r1 = glm::vec3(muzzle1[3]) - pivot;
        const float radius0 = std::sqrt(r0.x * r0.x + r0.z * r0.z);
        const float radius1 = std::sqrt(r1.x * r1.x + r1.z * r1.z);
        Expect(radius0 > 0.01f, "muzzle sits off the yaw axis so the rotation is observable");
        Expect(std::abs(radius0 - radius1) < 1e-3f, "Turret_Yaw keeps the muzzle radius");
        Expect(std::abs(r0.y - r1.y) < 1e-3f, "Turret_Yaw keeps the muzzle height");
        Expect(std::abs(r0.x * r1.x + r0.z * r1.z) < 1e-3f, "Turret_Yaw rotates the muzzle by 90 degrees");
    }

    // 3e. Bow_Pitch_Roll 运行时接管：横滚改变枪口位置
    {
        glm::mat4 flat(1.0f), rolled(1.0f);
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, TowerNodeOverrides{}, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", flat);
        TowerNodeOverrides roll{};
        roll.bowRollRad = 0.7853981633974483f;
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, roll, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", rolled);
        Expect(!SameMatrix(flat, rolled, 1e-4f), "Bow_Pitch_Roll override moves the muzzle");
    }

    // 3f. Base_Static 隐藏（幻影战马）
    {
        const int baseIdx = animator.FindNodeIndex("Base_Static");
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, TowerNodeOverrides{}, glm::mat4(1.0f));
        Expect(animator.IsNodeVisible(static_cast<size_t>(baseIdx)), "Base_Static visible by default");
        TowerNodeOverrides hidden{};
        hidden.hideBaseStatic = true;
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, hidden, glm::mat4(1.0f));
        Expect(!animator.IsNodeVisible(static_cast<size_t>(baseIdx)), "hideBaseStatic removes Base_Static");
    }

    // 3g. 根矩阵参与合成：整体平移直接加到挂点世界位置
    {
        glm::mat4 plain(1.0f), shifted(1.0f);
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, TowerNodeOverrides{}, glm::mat4(1.0f));
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", plain);
        const glm::mat4 root = glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, -1.0f, 2.5f));
        animator.Evaluate(TowerAnimSelection{"Idle", 0.30f, true}, TowerNodeOverrides{}, root);
        animator.TryGetNodeWorldMatrix("Socket_Muzzle", shifted);
        const glm::vec3 delta = glm::vec3(shifted[3]) - glm::vec3(plain[3]);
        Expect(std::abs(delta.x - 3.0f) < 1e-3f &&
               std::abs(delta.y + 1.0f) < 1e-3f &&
               std::abs(delta.z - 2.5f) < 1e-3f,
               "root world matrix composes into socket world positions");
    }
}

// ---------------------------------------------------------------------------
// 4. 阶段 2A：12 个新版资产的 30 轨精确命中 + 重装护盾节点 + 敌人 TAA 代际截断
// ---------------------------------------------------------------------------
void TestAllClassAssetsExactTracks() {
    struct AssetExpectation {
        const char* file;
        const char* tracks[6];
    };
    const AssetExpectation kAssets[] = {
        {"tower_sniper_sami_longbow_pbr.glb",
         {"Idle", "Attack_Single", "Attack_Triple", "Attack_Charged", "Skill", nullptr}},
        {"tower_caster_mech_accord_pbr.glb", {"Idle", "Attack", "Skill", nullptr}},
        {"tower_guard_susanoo_arm_pbr.glb", {"Idle", "Attack", "Skill_Start", "Skill_End", nullptr}},
        {"tower_defender_shu_bean_pbr.glb", {"Idle", "Attack", "Skill_Start", nullptr}},
        {"tower_vanguard_crystal_knight_pbr.glb", {"Idle", "Attack", "Skill", nullptr}},
        {"tower_medic_bio_crystal_pbr.glb", {"Idle", "Attack", "Skill_Start", nullptr}},
        {"tower_supporter_prayer_bell_pbr.glb", {"Idle", "Attack", "Skill", nullptr}},
        {"tower_specialist_folding_fan_pbr.glb",
         {"Idle", "Attack_Push", "Attack_Pull", "Skill_Push", "Skill_Pull", nullptr}},
        {"drone_carlton_pbr.glb", {"Idle", "Attack", nullptr}},
    };

    int assetCount = 0;
    for (const AssetExpectation& expectation : kAssets) {
        const std::string path = std::string(TD_ASSET_DIR) + "/models/" + expectation.file;
        cgltf_options options{};
        cgltf_data* raw = nullptr;
        if (cgltf_parse_file(&options, path.c_str(), &raw) != cgltf_result_success || raw == nullptr) {
            char message[192];
            std::snprintf(message, sizeof(message), "[2A] asset parses: %s", expectation.file);
            Expect(false, message);
            continue;
        }
        std::unique_ptr<cgltf_data, void (*)(cgltf_data*)> data(raw, cgltf_free);
        if (cgltf_load_buffers(&options, raw, path.c_str()) != cgltf_result_success) {
            char message[192];
            std::snprintf(message, sizeof(message), "[2A] asset buffers load: %s", expectation.file);
            Expect(false, message);
            continue;
        }
        ++assetCount;

        GltfNodeAnimator animator;
        animator.Bind(raw);
        for (int t = 0; t < 6 && expectation.tracks[t] != nullptr; ++t) {
            char message[224];
            std::snprintf(message, sizeof(message), "[2A] %s exposes track '%s'", expectation.file,
                          expectation.tracks[t]);
            Expect(animator.HasAnimation(expectation.tracks[t]), message);
        }

        // 重装：护盾缩放必须绑定父节点 Shu_BarrierHalo_Root，同时放大 CoreLine 与 Glass（防脱节）
        if (std::strstr(expectation.file, "defender") != nullptr) {
            Expect(animator.HasShieldNode(), "[2A] defender exposes a translucent shield node");
            std::vector<std::string> nodeNames;
            nodeNames.reserve(raw->nodes_count);
            for (cgltf_size ni = 0; ni < raw->nodes_count; ++ni) {
                nodeNames.emplace_back(raw->nodes[ni].name ? raw->nodes[ni].name : "");
            }
            const int resolvedShield = FindTowerShieldNode(nodeNames);
            Expect(resolvedShield >= 0 && nodeNames[static_cast<std::size_t>(resolvedShield)] == "Shu_BarrierHalo_Root",
                   "[2D-1a] FindTowerShieldNode binds Shu_BarrierHalo_Root instead of CoreLine child");

            glm::mat4 flatGlass(1.0f), expandedGlass(1.0f);
            glm::mat4 flatCore(1.0f), expandedCore(1.0f);
            animator.Evaluate(TowerAnimSelection{"Idle", 0.3f, true}, TowerNodeOverrides{}, glm::mat4(1.0f));
            animator.TryGetNodeWorldMatrix("Shu_BarrierHalo_Glass", flatGlass);
            animator.TryGetNodeWorldMatrix("Shu_BarrierHalo_CoreLine", flatCore);
            TowerNodeOverrides shield{};
            shield.shieldScale = 1.85f;
            animator.Evaluate(TowerAnimSelection{"Idle", 0.3f, true}, shield, glm::mat4(1.0f));
            animator.TryGetNodeWorldMatrix("Shu_BarrierHalo_Glass", expandedGlass);
            animator.TryGetNodeWorldMatrix("Shu_BarrierHalo_CoreLine", expandedCore);
            const float flatGlassScale = glm::length(glm::vec3(flatGlass[0]));
            const float expandedGlassScale = glm::length(glm::vec3(expandedGlass[0]));
            const float flatCoreScale = glm::length(glm::vec3(flatCore[0]));
            const float expandedCoreScale = glm::length(glm::vec3(expandedCore[0]));
            Expect(expandedGlassScale > flatGlassScale * 1.80f &&
                   expandedCoreScale > flatCoreScale * 1.80f,
                   "[2D-1a] shieldScale expands both Shu_BarrierHalo_Glass and Shu_BarrierHalo_CoreLine together");
        }
    }
    Expect(assetCount == 9, "[2A] every class asset parses (8 towers + caster drone)");

    // 敌人 TAA：teleportGeneration 变化必须截断速度缓冲
    td::EnemyVisualHistory history;
    glm::mat4 frame0(1.0f);
    Expect(!td::SyncEnemyVisualHistory(history, 0, frame0),
           "[2A] no teleport on the first frame means no history reset");
    const glm::mat4 teleported = glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f));
    Expect(td::SyncEnemyVisualHistory(history, 1, teleported),
           "[2A] a generation bump reports a teleport");
    Expect(SameMatrix(history.prevWorld, teleported, 1e-5f),
           "[2A] the teleport snaps prevWorld onto currWorld, killing the smear");
    Expect(!td::SyncEnemyVisualHistory(history, 1, teleported),
           "[2A] the same generation does not reset twice");

    // 姿态平滑工具：角度逼近不越界、标量逼近单调
    const float yawOut = td::MoveTowardsAngle(0.0f, 1.5707963f, 0.1f);
    Expect(std::abs(yawOut - 0.1f) < 1e-4f, "[2A] angle smoothing respects the per-frame delta");
    Expect(std::abs(td::MoveTowardsScalar(1.0f, 1.85f, 0.2f) - 1.2f) < 1e-4f,
           "[2A] scalar smoothing respects the per-frame delta");
}

} // namespace

int main() {
    TestTrackRouting();
    TestUnboundAnimator();
    TestSniperGlbBridge();
    TestAllClassAssetsExactTracks();

    if (failures == 0) {
        std::cout << "tower_anim_bridge_test: track routing, TRS sampling and node overrides passed.\n";
        return 0;
    }
    return 1;
}
