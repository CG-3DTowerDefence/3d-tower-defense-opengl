#pragma once
#include "TowerCombatTypes.h"
#include "TowerRenderSnapshot.h"

#include <cgltf.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string_view>
#include <vector>

namespace td {


// ============================================================================
// C++ 运行时节点覆盖参数（由渲染/表现层每帧填入，严禁写回无头逻辑）
// ============================================================================
struct TowerNodeOverrides {
    float turretYawRad   = 0.0f;  // 全 8 塔 Turret_Yaw（弧度）
    float bowRollRad     = 0.0f;  // #01 狙击 Bow_Pitch_Roll（扇射插值至 pi/2）
    float shieldScale    = 1.0f;  // #04 重装技能期六边形护盾外扩倍率
    bool  hideBaseStatic = false; // #05 先锋幻影战马隐藏 Base_Static
};

struct LocalTRS {
    glm::vec3 t{ 0.0f };
    glm::quat r{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 s{ 1.0f };
};

// 轻量单实例姿态求值器（零蒙皮纯节点 TRS）
class GltfNodeAnimator {
public:
    void Bind(const cgltf_data* data) {
        data_ = data;
        const size_t n = data ? data->nodes_count : 0;
        baseTRS_.resize(n);
        curTRS_.resize(n);
        worldMats_.assign(n, glm::mat4(1.0f));
        visible_.assign(n, uint8_t{ 1 });

        idxTurretYaw_   = -1;
        idxBowRoll_     = -1;
        idxBaseStatic_  = -1;
        idxShield_      = -1;

        for (size_t i = 0; i < n; ++i) {
            const cgltf_node& node = data->nodes[i];
            LocalTRS trs{};
            if (node.has_translation) {
                trs.t = { node.translation[0], node.translation[1], node.translation[2] };
            }
            if (node.has_rotation) {
                // glTF 四元数顺序为 (x, y, z, w)，glm::quat 构造顺序为 (w, x, y, z)
                trs.r = glm::quat(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
            }
            if (node.has_scale) {
                trs.s = { node.scale[0], node.scale[1], node.scale[2] };
            }
            baseTRS_[i] = trs;

            if (node.name) {
                const std::string_view name(node.name);
                if (name == "Turret_Yaw")          idxTurretYaw_  = static_cast<int>(i);
                else if (name == "Bow_Pitch_Roll") idxBowRoll_    = static_cast<int>(i);
                else if (name == "Base_Static")    idxBaseStatic_ = static_cast<int>(i);
                // 重装护盾：优先绑定父节点 (*Barrier*Root* / *Shield*Root*) 同步放大线框与半透玻璃环
                else if (name.find("Barrier") != std::string_view::npos ||
                         name.find("Shield") != std::string_view::npos) {
                    const bool isRoot = name.find("Root") != std::string_view::npos;
                    if (isRoot || idxShield_ < 0) {
                        idxShield_ = static_cast<int>(i);
                    }
                }
            }
            // BLEND 材质兜底：任何使用半透材质的网格都可能是护盾/晶幕外壳
            if (idxShield_ < 0 && node.mesh != nullptr) {
                bool isBlendMesh = false;
                for (std::size_t p = 0; p < node.mesh->primitives_count; ++p) {
                    const cgltf_material* mat = node.mesh->primitives[p].material;
                    if (mat != nullptr && mat->alpha_mode == cgltf_alpha_mode_blend) {
                        isBlendMesh = true;
                        break;
                    }
                }
                if (isBlendMesh) {
                    idxShield_ = static_cast<int>(i);
                }
            }
        }
    }

    // 采样指定轨道 + 叠加 C++ 运行时覆盖 + 合成全节点世界矩阵
    void Evaluate(
        const TowerAnimSelection& sel,
        const TowerNodeOverrides& ov,
        const glm::mat4& rootWorld)
    {
        if (!data_ || data_->nodes_count == 0) return;

        // 1. 重置为基础姿态与可见性
        curTRS_ = baseTRS_;
        std::fill(visible_.begin(), visible_.end(), uint8_t{ 1 });

        // 2. 采样匹配的 NLA 轨道
        if (const cgltf_animation* anim = ResolveTrack(sel)) {
            SampleAnimation(*anim, sel.sampleTimeSec, sel.loop);
        }

        // 3. 叠加 C++ 运行时节点覆盖（不依赖 Blender K 帧）
        if (idxTurretYaw_ >= 0) {
            const glm::quat yawQ = glm::angleAxis(ov.turretYawRad, glm::vec3(0.0f, 1.0f, 0.0f));
            curTRS_[idxTurretYaw_].r = yawQ * baseTRS_[idxTurretYaw_].r;
        }
        if (idxBowRoll_ >= 0) {
            // 叠加模式：保留 Blender 弓身后座俯仰 K 帧，只在其上叠加运行时横滚。
            const glm::quat rollQ = glm::angleAxis(ov.bowRollRad, glm::vec3(0.0f, 0.0f, 1.0f));
            curTRS_[idxBowRoll_].r = rollQ * curTRS_[idxBowRoll_].r;
        }
        if (idxBaseStatic_ >= 0 && ov.hideBaseStatic) {
            visible_[idxBaseStatic_] = 0;
        }
        // 重装大招：六边形护盾外扩（医疗晶幕永远传 1.0，不受影响）
        if (idxShield_ >= 0 && std::fabs(ov.shieldScale - 1.0F) > 1e-4F) {
            curTRS_[idxShield_].s *= ov.shieldScale;
        }

        // 4. 自顶向下合成层级世界矩阵与继承可见性
        for (size_t i = 0; i < data_->nodes_count; ++i) {
            if (data_->nodes[i].parent == nullptr) {
                ComposeHierarchy(i, rootWorld, true);
            }
        }
    }

    const std::vector<glm::mat4>& GetWorldMatrices() const { return worldMats_; }
    bool IsNodeVisible(size_t nodeIdx) const { return nodeIdx < visible_.size() && visible_[nodeIdx] != 0; }
    // 只读探测：资产是否真的导出了某条 NLA 轨道（供精确命中验收）
    bool HasAnimation(const char* name) const { return FindAnimation(name) != nullptr; }
    bool HasShieldNode() const { return idxShield_ >= 0; }

    // 按名称查询挂点世界矩阵（Socket_Muzzle / Socket_Nock / Socket_Blade_Tip 等）
    bool TryGetNodeWorldMatrix(std::string_view nodeName, glm::mat4& outMat) const {
        if (!data_) return false;
        for (size_t i = 0; i < data_->nodes_count; ++i) {
            if (data_->nodes[i].name && nodeName == data_->nodes[i].name) {
                outMat = worldMats_[i];
                return true;
            }
        }
        return false;
    }

    // 诊断用：按名称取节点下标（找不到返回 -1）
    int FindNodeIndex(std::string_view nodeName) const {        if (!data_) return -1;
        for (size_t i = 0; i < data_->nodes_count; ++i) {
            if (data_->nodes[i].name && nodeName == data_->nodes[i].name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

private:
    const cgltf_animation* FindAnimation(const char* name) const {
        if (!data_ || !name) return nullptr;
        for (size_t i = 0; i < data_->animations_count; ++i) {
            if (data_->animations[i].name && std::strcmp(data_->animations[i].name, name) == 0) {
                return &data_->animations[i];
            }
        }
        return nullptr;
    }

    // 轨道解析：优先精确名；资产尚未导出全部 30 条轨道时按语义回退，
    // 避免整塔退化成静止基础姿势。
    //  - 循环轨道（Idle 类）回退 "Idle"
    //  - 非循环轨道（攻击/技能）回退通用 "Attack"，
    //    因此近卫技能期的 Combat 定格绝不会误播抱刀 Idle
    const cgltf_animation* ResolveTrack(const TowerAnimSelection& sel) const {
        if (const cgltf_animation* exact = FindAnimation(sel.trackName)) return exact;
        return sel.loop ? FindAnimation("Idle") : FindAnimation("Attack");
    }

    void SampleAnimation(const cgltf_animation& anim, float timeSec, bool loop) {
        for (size_t c = 0; c < anim.channels_count; ++c) {
            const cgltf_animation_channel& ch = anim.channels[c];
            if (!ch.target_node || !ch.sampler || !ch.sampler->input || !ch.sampler->output) continue;

            const size_t nodeIdx = static_cast<size_t>(ch.target_node - data_->nodes);
            if (nodeIdx >= curTRS_.size()) continue;

            const cgltf_accessor* inAcc  = ch.sampler->input;
            const cgltf_accessor* outAcc = ch.sampler->output;
            const size_t count = inAcc->count;
            if (count == 0) continue;

            float tMax = 0.0f;
            cgltf_accessor_read_float(inAcc, count - 1, &tMax, 1);

            float t = timeSec;
            if (loop && tMax > 1e-5f) {
                t = std::fmod(t, tMax);
                if (t < 0.0f) t += tMax;
            } else {
                t = std::clamp(t, 0.0f, tMax);
            }

            // 定位关键帧区间 [k0, k1]
            size_t k0 = 0, k1 = 0;
            float alpha = 0.0f;
            if (count > 1) {
                float tPrev = 0.0f;
                cgltf_accessor_read_float(inAcc, 0, &tPrev, 1);
                if (t <= tPrev) {
                    k0 = k1 = 0;
                } else {
                    for (size_t k = 1; k < count; ++k) {
                        float tCur = 0.0f;
                        cgltf_accessor_read_float(inAcc, k, &tCur, 1);
                        if (t <= tCur || k == count - 1) {
                            k0 = k - 1;
                            k1 = k;
                            const float span = tCur - tPrev;
                            alpha = (span > 1e-6f) ? std::clamp((t - tPrev) / span, 0.0f, 1.0f) : 0.0f;
                            break;
                        }
                        tPrev = tCur;
                    }
                }
            }
            if (ch.sampler->interpolation == cgltf_interpolation_type_step) {
                alpha = 0.0f;
            }

            if (ch.target_path == cgltf_animation_path_type_translation) {
                float v0[3]{}, v1[3]{};
                cgltf_accessor_read_float(outAcc, k0, v0, 3);
                cgltf_accessor_read_float(outAcc, k1, v1, 3);
                curTRS_[nodeIdx].t = glm::mix(glm::vec3(v0[0], v0[1], v0[2]),
                                              glm::vec3(v1[0], v1[1], v1[2]), alpha);
            } else if (ch.target_path == cgltf_animation_path_type_scale) {
                float v0[3]{}, v1[3]{};
                cgltf_accessor_read_float(outAcc, k0, v0, 3);
                cgltf_accessor_read_float(outAcc, k1, v1, 3);
                curTRS_[nodeIdx].s = glm::mix(glm::vec3(v0[0], v0[1], v0[2]),
                                              glm::vec3(v1[0], v1[1], v1[2]), alpha);
            } else if (ch.target_path == cgltf_animation_path_type_rotation) {
                float q0[4]{}, q1[4]{};
                cgltf_accessor_read_float(outAcc, k0, q0, 4);
                cgltf_accessor_read_float(outAcc, k1, q1, 4);
                const glm::quat a(q0[3], q0[0], q0[1], q0[2]);
                const glm::quat b(q1[3], q1[0], q1[1], q1[2]);
                curTRS_[nodeIdx].r = glm::slerp(a, b, alpha);
            }
        }
    }

    void ComposeHierarchy(size_t idx, const glm::mat4& parentWorld, bool parentVisible) {
        const bool vis = parentVisible && (visible_[idx] != 0);
        visible_[idx] = vis ? 1 : 0;

        const LocalTRS& trs = curTRS_[idx];
        const glm::mat4 local =
            glm::translate(glm::mat4(1.0f), trs.t) *
            glm::mat4_cast(trs.r) *
            glm::scale(glm::mat4(1.0f), trs.s);
        worldMats_[idx] = parentWorld * local;

        const cgltf_node& node = data_->nodes[idx];
        for (size_t c = 0; c < node.children_count; ++c) {
            const size_t childIdx = static_cast<size_t>(node.children[c] - data_->nodes);
            ComposeHierarchy(childIdx, worldMats_[idx], vis);
        }
    }

    const cgltf_data*       data_ = nullptr;
    std::vector<LocalTRS>   baseTRS_;
    std::vector<LocalTRS>   curTRS_;
    std::vector<glm::mat4>  worldMats_;
    std::vector<uint8_t>    visible_;

    int idxTurretYaw_  = -1;
    int idxBowRoll_    = -1;
    int idxBaseStatic_ = -1;
    int idxShield_     = -1;
};

} // namespace td
