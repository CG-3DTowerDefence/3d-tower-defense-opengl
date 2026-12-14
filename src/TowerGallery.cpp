#include "TowerGallery.h"

#include "TowerRenderSnapshot.h"
#include "TowerRigPose.h"
#include "UiTheme.h"

#include <imgui.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string_view>
#include <utility>

namespace {

struct GalleryEntry {
    const char* filename;
    const char* label;
    bool small;
};

constexpr std::array<GalleryEntry, 12> kEntries{{
    {"tower_vanguard_crystal_knight_pbr.glb", "Vanguard · 水晶骑士", false},
    {"tower_guard_susanoo_arm_pbr.glb", "Guard · 须佐之臂", false},
    {"tower_defender_shu_bean_pbr.glb", "Defender · 蜀黍豆", false},
    {"tower_sniper_sami_longbow_pbr.glb", "Sniper · 萨米长弓", false},
    {"tower_caster_mech_accord_pbr.glb", "Caster · 机械手风琴", false},
    {"tower_medic_bio_crystal_pbr.glb", "Medic · 生体水晶", false},
    {"tower_supporter_prayer_bell_pbr.glb", "Supporter · 祈愿铃", false},
    {"tower_specialist_folding_fan_pbr.glb", "Specialist · 九骨折扇", false},
    {"drone_carlton_pbr.glb", "Drone · 卡尔顿无人机", true},
    {"proj_sniper_arrow_single.glb", "Arrow · 单发", true},
    {"proj_sniper_arrow_triple.glb", "Arrow · 三连", true},
    {"proj_sniper_arrow_charged.glb", "Arrow · 蓄力", true},
}};

void CacheSocketParts(TowerGallery::Item& item) {
    auto& sockets = item.sockets;
    const auto& names = item.rig.NodeNames();
    const auto find = [&names](std::string_view name) {
        const auto it = std::find(names.begin(), names.end(), name);
        return it == names.end() ? -1 : static_cast<int>(it - names.begin());
    };
    sockets.muzzle = find("Socket_Muzzle");
    sockets.nock = find("Socket_Nock");
    sockets.stringUpper = find("Socket_StringAnchor_Upper");
    sockets.stringLower = find("Socket_StringAnchor_Lower");
    sockets.bladeBase = find("Socket_Blade_Base");
    sockets.bladeTip = find("Socket_Blade_Tip");
    sockets.core = find("Socket_VFX_Core");
    sockets.vfxBase = find("Socket_VFX_Base");
    sockets.hitCenter = find("Socket_HitCenter");
    sockets.shockwave = find("Socket_VFX_Shockwave");
    sockets.impact = find("Socket_VFX_Impact");
    sockets.aura = find("Socket_VFX_Aura");
    sockets.sideBladeL = find("Socket_SideBlade_L_Tip");
    sockets.sideBladeR = find("Socket_SideBlade_R_Tip");
    sockets.crystal = find("BioCrystal_InnerNucleus");
    for (std::size_t i = 0; i < sockets.droneDocks.size(); ++i) {
        sockets.droneDocks[i] = find("Socket_Drone_Dock_" + std::to_string(i + 1));
    }
    for (std::size_t i = 0; i < sockets.crown.size(); ++i) {
        sockets.crown[i] = find("Socket_CrownEmitter_" + std::to_string(i + 1));
    }
    const auto& nodes = item.rig.PartNodes();
    item.socketGlowParts.resize(nodes.size());
    item.bowStringParts.resize(nodes.size());
    item.bakedRibbonParts.resize(nodes.size());
    for (std::size_t i = 0; i < sockets.clothTop.size(); ++i) {
        const std::string prefix = "Ribbon_" + std::to_string(i + 1) + "_";
        sockets.clothTop[i] = find(prefix + "ClothTop");
        sockets.clothBottom[i] = find(prefix + "ClothBottom");
        if (sockets.clothTop[i] < 0 || sockets.clothBottom[i] < 0) continue;
        const int cloth = find(prefix + "ClothMesh");
        const int pendant = find(prefix + "Pendant");
        for (std::size_t part = 0; part < nodes.size(); ++part) {
            if (nodes[part] >= 0 && (nodes[part] == cloth || nodes[part] == pendant)) {
                item.bakedRibbonParts[part] = static_cast<std::uint8_t>(1U << i);
            }
        }
    }
    for (std::size_t part = 0; part < nodes.size(); ++part) {
        if (nodes[part] < 0) continue;
        const auto& name = names[static_cast<std::size_t>(nodes[part])];
        item.bowStringParts[part] = sockets.HasBowString() && name == "Bow_String_Mesh";
        switch (item.cls) {
            case td::TowerClass::Sniper:
                item.socketGlowParts[part] = name == "Bow_Hull_Mesh" ||
                    name.find("Bow_Cam_") == 0 || name == "Bow_Reticle_Spin";
                break;
            case td::TowerClass::Caster:
                item.socketGlowParts[part] = name == "Core_Crystal_Spin" ||
                    name == "Astrolabe_Inner_Spin" || name == "Astrolabe_Outer_Spin";
                break;
            case td::TowerClass::Guard:
                item.socketGlowParts[part] = name == "Katana_Mesh" ||
                    name == "UpperArm_SpiritShell" || name == "Forearm_SpiritShell";
                break;
            case td::TowerClass::Defender:
                item.socketGlowParts[part] = name == "Shu_BarrierHalo_CoreLine" ||
                    name == "Shu_BarrierHalo_Glass";
                break;
            case td::TowerClass::Supporter:
                item.socketGlowParts[part] = name.find("Bell_") == 0 || name.find("Supporter_ResonanceRing_") == 0;
                break;
            case td::TowerClass::Specialist:
                item.socketGlowParts[part] = name.find("Fan_Holo") == 0 || name.find("Fan_Rib_") == 0;
                break;
            default: break;
        }
    }
}

} // namespace


bool TowerGallery::Load(const std::filesystem::path& modelsDirectory) {
    m_items.clear();
    m_items.reserve(kEntries.size());
    int towerIndex = 0;
    int smallIndex = 0;
    for (const auto& entry : kEntries) {
        const auto path = modelsDirectory / entry.filename;
        Item item;
        item.label = entry.label;
        item.filename = entry.filename;
        item.small = entry.small;
        std::string error;
        if (!item.rig.Load(path, error)) {
            std::cerr << "Gallery model disabled (" << entry.filename << "): " << error << '\n';
            continue;
        }
        item.mesh = std::make_unique<StaticMesh>(item.rig.Geometry(), modelsDirectory);
        item.idleClip = item.rig.FindAnimation("Idle");
        item.attackClip = item.rig.FindAnimation("Attack");
        item.world.resize(static_cast<std::size_t>(item.rig.NodeCount()), glm::mat4{1.0F});
        if (entry.small) {
            const float x = (static_cast<float>(smallIndex) - 1.5F) * 1.65F;
            item.basePosition = {x, 4.26F, 2.75F};
            item.scale = entry.filename == std::string_view{"drone_carlton_pbr.glb"} ? 2.0F : 1.3F;
            ++smallIndex;
        } else {
            const int column = towerIndex % 4;
            const int row = towerIndex / 4;
            item.basePosition = {(static_cast<float>(column) - 1.5F) * 2.00F, 4.26F,
                                 (static_cast<float>(row) - 0.5F) * 2.10F};
            item.scale = 1.12F;
            ++towerIndex;
        }
        item.yaw = 0.0F;
        item.rig.RestWorld(item.world);
        item.restWorld = item.world;
        if (!entry.small) {
            static constexpr std::array<td::TowerClass, 8> kOrder{{
                td::TowerClass::Vanguard, td::TowerClass::Guard, td::TowerClass::Defender,
                td::TowerClass::Sniper, td::TowerClass::Caster, td::TowerClass::Medic,
                td::TowerClass::Supporter, td::TowerClass::Specialist}};
            const int slot = std::clamp(towerIndex - 1, 0, 7);
            item.cls = kOrder[static_cast<std::size_t>(slot)];
            CacheSocketParts(item);
            item.combat = {};
            item.combat.cls = item.cls;
            item.combat.id = static_cast<td::EntityId>(m_items.size() + 1U);
            item.combat.maxSp = 100.0F;
            const auto& names = item.rig.NodeNames();
            for (std::size_t ni = 0; ni < names.size(); ++ni) {
                const std::string& name = names[ni];
                if (name == "Turret_Yaw") {
                    item.turretNode = static_cast<int>(ni);
                } else if (name == "Bow_Pitch_Roll") {
                    item.bowNode = static_cast<int>(ni);
                }
            }
            item.shieldNode = FindTowerShieldNode(names);
        }
        const auto& parents = item.rig.Parents();
        const auto& nodes = item.rig.NodeNames();
        const auto& partNodes = item.rig.PartNodes();
        if (!item.small && item.cls == td::TowerClass::Vanguard) {
            item.steedBaseParts.resize(partNodes.size());
            for (std::size_t part = 0; part < partNodes.size(); ++part) {
                for (int node = partNodes[part]; node >= 0; node = parents[static_cast<std::size_t>(node)]) {
                    if (nodes[static_cast<std::size_t>(node)] == "Base_Static") {
                        item.steedBaseParts[part] = true;
                        break;
                    }
                }
            }
        }
        if (!item.small && item.cls == td::TowerClass::Caster) {
            constexpr std::array<std::string_view, 3> docks{
                "Socket_Drone_Dock_1", "Socket_Drone_Dock_2", "Socket_Drone_Dock_3"};
            item.droneDockPartBits.resize(partNodes.size());
            for (std::size_t part = 0; part < partNodes.size(); ++part) {
                for (int node = partNodes[part]; node >= 0; node = parents[static_cast<std::size_t>(node)]) {
                    const auto dock = std::find(docks.begin(), docks.end(), nodes[static_cast<std::size_t>(node)]);
                    if (dock != docks.end()) {
                        item.droneDockPartBits[part] = static_cast<std::uint8_t>(1U << (dock - docks.begin()));
                        break;
                    }
                }
            }
        }
        if (item.filename == "drone_carlton_pbr.glb") {
            const auto& names = item.rig.NodeNames();
            for (std::size_t ni = 0; ni < names.size(); ++ni) {
                if (names[ni] == "Drone_Carlton_Root_Socket_Muzzle") {
                    item.sockets.droneMuzzle = static_cast<int>(ni);
                } else if (names[ni] == "Drone_Carlton_Root_Socket_Halo") {
                    item.sockets.droneHalo = static_cast<int>(ni);
                }
            }
            const auto& parts = item.rig.Geometry().Parts();
            item.droneGlassParts.resize(parts.size());
            for (std::size_t part = 0; part < parts.size(); ++part) {
                const auto& factors = parts[part].factors;
                // Keep the cloak and eyes solid. The violet emissive accents form the glass layer.
                item.droneGlassParts[part] = factors.baseColor.a < 0.99F ||
                    factors.emissiveColor.b > 1.4F * factors.emissiveColor.r;
            }
        }
        m_items.push_back(std::move(item));
    }
    m_center = {0.0F, 4.85F, 0.0F};
    m_platformCenter = {0.0F, 4.17F, 0.0F};
    m_platformSize = {8.4F, 0.16F, 6.2F};
    std::cout << "Tower gallery loaded " << m_items.size() << " / " << kEntries.size() << " models\n";
    return !m_items.empty();
}

void TowerGallery::SetAnimation(bool attack) {
    m_attack = attack;
    m_time = 0.0F;
    for (auto& item : m_items) {
        const int clip = attack ? item.attackClip : item.idleClip;
        if (clip < 0) item.rig.RestWorld(item.world);
    }
}

const TowerGallery::Item* TowerGallery::FindClassItem(td::TowerClass cls) const {
    for (const Item& item : m_items) {
        if (!item.small && item.cls == cls) {
            return &item;
        }
    }
    return nullptr;
}

const TowerGallery::Item* TowerGallery::FindDroneItem() const {
    const auto found = std::find_if(m_items.begin(), m_items.end(), [](const Item& item) {
        return item.filename == "drone_carlton_pbr.glb";
    });
    return found == m_items.end() ? nullptr : &*found;
}

const TowerGallery::Item* TowerGallery::FindArrowItem(td::SniperArrowKind kind) const {
    constexpr std::array<std::string_view, 3> files{
        "proj_sniper_arrow_single.glb", "proj_sniper_arrow_triple.glb", "proj_sniper_arrow_charged.glb"};
    const auto index = static_cast<std::size_t>(kind);
    if (index >= files.size()) return nullptr;
    const auto found = std::find_if(m_items.begin(), m_items.end(), [&](const Item& item) {
        return item.filename == files[index];
    });
    return found == m_items.end() ? nullptr : &*found;
}

void TowerGallery::SetM1Demo(bool enabled) {
    if (enabled == m_m1Demo) {
        return;
    }
    m_m1Demo = enabled;
    for (auto& item : m_items) {
        if (item.small) continue;
        item.combat = {};
        item.combat.cls = item.cls;
        item.combat.state = td::TowerState::Idle;
        item.combat.maxSp = 100.0F;
        item.combat.sp = 0.0F;
        item.curYawRad = 0.0F;
        item.curRollRad = 0.0F;
        item.curShieldScale = 1.0F;
    }
}

void TowerGallery::GrantAllSp() {
    for (auto& item : m_items) {
        if (!item.small) {
            item.combat.sp = item.combat.maxSp;
        }
    }
}

void TowerGallery::CycleModes() {
    ++m_modeCycle;
    const int cycle = m_modeCycle % 6;
    for (auto& item : m_items) {
        if (item.small) continue;
        td::TowerMode target = td::TowerMode::Default;
        switch (item.cls) {
            case td::TowerClass::Sniper:
                target = (cycle % 3 == 0) ? td::TowerMode::Sniper_Precision
                       : (cycle % 3 == 1) ? td::TowerMode::Sniper_Fan
                                          : td::TowerMode::Sniper_Pierce;
                break;
            case td::TowerClass::Caster:
                target = (cycle % 2 == 0) ? td::TowerMode::Caster_Focus : td::TowerMode::Caster_Disperse;
                break;
            case td::TowerClass::Supporter:
                target = (cycle % 2 == 0) ? td::TowerMode::Supporter_Silence
                                          : td::TowerMode::Supporter_Weightless;
                break;
            case td::TowerClass::Specialist:
                target = (cycle % 2 == 0) ? td::TowerMode::Specialist_Push
                                          : td::TowerMode::Specialist_Pull;
                break;
            case td::TowerClass::Guard:
            case td::TowerClass::Defender:
            case td::TowerClass::Vanguard:
            case td::TowerClass::Medic:
            case td::TowerClass::Count:
                continue; // 不可切换职业
        }
        td::TrySwitchTowerMode(item.combat, target);
    }
}

void TowerGallery::ActivateAllSkills() {
    for (auto& item : m_items) {
        if (item.small) continue;
        item.combat.sp = item.combat.maxSp;
        td::TryActivateSkill(item.combat);
    }
}

void TowerGallery::Update(float deltaSeconds) {
    m_time += std::max(0.0F, deltaSeconds) * std::max(0.0F, m_speed);
    if (m_turntable) m_yaw += deltaSeconds * 0.35F;
    if (m_m1Demo) {
        const float dt = std::max(0.0F, deltaSeconds) * std::max(0.0F, m_speed);
        for (auto& item : m_items) {
            item.yaw = m_yaw;
            if (item.small) continue;
            // 只读推进 8 职业状态机，共享求值器采样 + 三项运行时接管
            td::StepTower(item.combat, dt, /*hasValidTarget=*/true, /*winterActive=*/false);
            TowerRigRuntime& runtime = item.runtime;
            runtime.curYawRad = item.curYawRad;
            runtime.curRollRad = item.curRollRad;
            runtime.curShieldScale = item.curShieldScale;
            EvaluateTowerRigPose(item.rig, item.idleClip, item.turretNode, item.bowNode,
                                 item.shieldNode, item.cls, item.combat,
                                 /*specialistLockYaw=*/false, dt, runtime, item.world);
            item.curYawRad = runtime.curYawRad;
            item.curRollRad = runtime.curRollRad;
            item.curShieldScale = runtime.curShieldScale;
        }
        return;
    }
    for (auto& item : m_items) {
        item.yaw = m_yaw;
        const int clip = m_attack ? item.attackClip : item.idleClip;
        if (clip >= 0 && item.rig.NodeCount() > 0) {
            item.rig.SampleWorld(clip, m_time, item.world);
        } else {
            item.rig.RestWorld(item.world);
        }
    }
}

void TowerGallery::Draw(const Shader& shader, const MaterialLibrary& materials, bool pbr) const {
    for (const auto& item : m_items) {
        if (!item.mesh) continue;
        const glm::mat4 base = glm::scale(
            glm::rotate(glm::translate(glm::mat4{1.0F}, item.basePosition), item.yaw, {0.0F, 1.0F, 0.0F}),
            glm::vec3{item.scale});
        const auto& parts = item.rig.Geometry().Parts();
        for (int part = 0; part < item.mesh->PartCount(); ++part) {
            if (parts[static_cast<std::size_t>(part)].factors.baseColor.a < 0.99F) continue;
            const int node = item.rig.PartNodes()[static_cast<std::size_t>(part)];
            const glm::mat4 model = node >= 0 && node < item.rig.NodeCount()
                ? base * item.world[static_cast<std::size_t>(node)]
                : base;
            shader.SetMat4("uModel", model);
            shader.SetMat4("uPrevModel", model);
            shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
            shader.SetVec4("uTint", glm::vec4{1.0F});
            shader.SetFloat("uEmission", 0.0F);
            shader.SetFloat("uLightenLift", 0.0F);
            shader.SetFloat("uPrevLightenLift", 0.0F);
            item.mesh->DrawSubPart(part, shader, materials, pbr);
        }
    }
}

void TowerGallery::DrawTransparent(const Shader& shader, const MaterialLibrary& materials, bool pbr) const {
    for (const auto& item : m_items) {
        if (!item.mesh) continue;
        const glm::mat4 base = glm::scale(
            glm::rotate(glm::translate(glm::mat4{1.0F}, item.basePosition), item.yaw, {0.0F, 1.0F, 0.0F}),
            glm::vec3{item.scale});
        const auto& parts = item.rig.Geometry().Parts();
        for (int part = 0; part < item.mesh->PartCount(); ++part) {
            if (parts[static_cast<std::size_t>(part)].factors.baseColor.a >= 0.99F) continue;
            const int node = item.rig.PartNodes()[static_cast<std::size_t>(part)];
            const glm::mat4 model = node >= 0 && node < item.rig.NodeCount()
                ? base * item.world[static_cast<std::size_t>(node)]
                : base;
            shader.SetMat4("uModel", model);
            shader.SetMat4("uPrevModel", model);
            shader.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
            shader.SetVec4("uTint", glm::vec4{1.0F});
            shader.SetFloat("uEmission", 0.0F);
            item.mesh->DrawSubPart(part, shader, materials, pbr);
        }
    }
}

void TowerGallery::DrawShadow(const Shader& depth, const MaterialLibrary& materials) const {
    for (const auto& item : m_items) {
        if (!item.mesh) continue;
        const glm::mat4 base = glm::scale(
            glm::rotate(glm::translate(glm::mat4{1.0F}, item.basePosition), item.yaw, {0.0F, 1.0F, 0.0F}),
            glm::vec3{item.scale});
        const auto& parts = item.rig.Geometry().Parts();
        for (int part = 0; part < item.mesh->PartCount(); ++part) {
            if (parts[static_cast<std::size_t>(part)].factors.baseColor.a < 0.99F) continue;
            const int node = item.rig.PartNodes()[static_cast<std::size_t>(part)];
            const glm::mat4 model = node >= 0 && node < item.rig.NodeCount()
                ? base * item.world[static_cast<std::size_t>(node)]
                : base;
            depth.SetMat4("uModel", model);
            depth.SetMat4("uPrevModel", model);
            depth.SetMat3("uNormalMatrix", glm::inverseTranspose(glm::mat3(model)));
            item.mesh->DrawSubPart(part, depth, materials, false);
        }
    }
}

void TowerGallery::DrawUI() {
    const auto display = ImGui::GetIO().DisplaySize;
    const float width = std::min(std::max(640.0F, display.x - 80.0F),
                                 std::max(860.0F, display.x * 0.52F));
    ImGui::SetNextWindowPos({display.x * 0.5F, 68.0F}, ImGuiCond_Always, {0.5F, 0.0F});
    ImGui::SetNextWindowSize({width, 0.0F}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{12.0F, 9.0F});
    if (ImGui::Begin("塔模型预览###TowerGallery", nullptr,
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove)) {
        ImGui::TextColored(UiTheme::kAccentCyan, "8 塔 + 4 小部件 · 节点动画预览");
        ImGui::SameLine(0.0F, 14.0F);
        ImGui::TextDisabled("F10 关闭 · 鼠标可环绕查看");
        const bool idle = !m_attack;
        const float fontSize = ImGui::GetFontSize();
        const float buttonWidth = std::max(110.0F, fontSize * 5.3F);
        const float sliderWidth = std::max(140.0F, fontSize * 7.2F);
        if (idle) UiTheme::PushCyanActiveButton();
        if (ImGui::Button("Idle 待机", {buttonWidth, 0.0F})) SetAnimation(false);
        if (idle) UiTheme::PopAccentButton();
        ImGui::SameLine();
        if (!idle) UiTheme::PushAmberButton();
        if (ImGui::Button("Attack 攻击", {buttonWidth, 0.0F})) SetAnimation(true);
        if (!idle) UiTheme::PopAccentButton();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(sliderWidth);
        ImGui::SliderFloat("速度", &m_speed, 0.0F, 2.0F, "%.2fx");
        ImGui::SameLine();
        ImGui::Checkbox("转台", &m_turntable);
        ImGui::Separator();
        if (ImGui::BeginTable("##galleryNames", 3,
                              ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings)) {
            for (const auto& item : m_items) {
                ImGui::TableNextColumn();
                ImGui::BulletText("%s", item.label.c_str());
            }
            ImGui::EndTable();
        }
        if (m_items.empty()) {
            ImGui::TextColored(UiTheme::kDangerRed, "未加载到模型，请检查 assets/models/*.glb");
        }
        ImGui::Separator();
        if (ImGui::CollapsingHeader("8 职业 2A 展示台##m1demo")) {
            ImGui::Checkbox("启用 8 职业状态机驱动", &m_m1Demo);
            if (m_m1Demo) SetM1Demo(true); else SetM1Demo(false);
            ImGui::SameLine();
            if (ImGui::Button("全员满 SP", {buttonWidth, 0.0F})) GrantAllSp();
            ImGui::SameLine();
            if (ImGui::Button("模式轮切", {buttonWidth, 0.0F})) CycleModes();
            ImGui::SameLine();
            UiTheme::PushAmberButton();
            if (ImGui::Button("全员开大", {buttonWidth, 0.0F})) ActivateAllSkills();
            UiTheme::PopAccentButton();
            ImGui::TextDisabled("只读驱动：近卫拔刀/收刀 · 狙击横弓 90° · 重装护盾 1.85x");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}
