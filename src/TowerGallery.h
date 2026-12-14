#pragma once

#include "PbrMaterial.h"
#include "Shader.h"
#include "StaticMesh.h"
#include "StaticRig.h"
#include "TowerCombatTypes.h"
#include "TowerRigPose.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// Read-only tower model showroom: 8 node-animated tower GLBs plus 4 small
// attachment/projectile GLBs, rendered with the normal PBR / shadow path.
class TowerGallery {
public:
    struct Item {
        struct SocketNodes {
            int muzzle = -1;
            int nock = -1;
            int stringUpper = -1;
            int stringLower = -1;
            int bladeBase = -1;
            int bladeTip = -1;
            int core = -1;
            int vfxBase = -1;
            int hitCenter = -1;
            int shockwave = -1;
            int impact = -1;
            int aura = -1;
            int sideBladeL = -1;
            int sideBladeR = -1;
            int crystal = -1;
            int droneMuzzle = -1;
            int droneHalo = -1;
            std::array<int, 3> droneDocks{{-1, -1, -1}};
            std::array<int, 4> crown{{-1, -1, -1, -1}};
            std::array<int, 6> clothTop{{-1, -1, -1, -1, -1, -1}};
            std::array<int, 6> clothBottom{{-1, -1, -1, -1, -1, -1}};
            bool HasBowString() const { return nock >= 0 && stringUpper >= 0 && stringLower >= 0; }
        } sockets;
        std::string label;
        std::string filename;
        StaticRig rig;
        std::unique_ptr<StaticMesh> mesh;
        glm::vec3 basePosition{0.0F};
        float scale = 1.0F;
        bool small = false;
        int idleClip = -1;
        int attackClip = -1;
        float yaw = 0.0F;
        std::vector<glm::mat4> world;
        std::vector<glm::mat4> restWorld;
        std::vector<bool> steedBaseParts;
        std::vector<std::uint8_t> droneDockPartBits;
        std::vector<bool> droneGlassParts;
        std::vector<bool> socketGlowParts;
        std::vector<bool> bowStringParts;
        std::vector<std::uint8_t> bakedRibbonParts;
        // 阶段 2A：8 职业展示台（只读驱动，Legacy5 游玩路径不受影响）
        td::TowerClass cls = td::TowerClass::Sniper;
        td::TowerCombatState combat{};
        TowerRigRuntime runtime{};
        float curYawRad = 0.0f;
        float curRollRad = 0.0f;
        float curShieldScale = 1.0f;
        int turretNode = -1;
        int bowNode = -1;
        int shieldNode = -1;
    };

    bool Load(const std::filesystem::path& modelsDirectory);
    void Update(float deltaSeconds);

    bool Active() const { return m_active; }
    void SetActive(bool active) { m_active = active; }
    void SetAnimation(bool attack);
    bool Attack() const { return m_attack; }
    void SetSpeed(float speed) { m_speed = speed; }
    float Speed() const { return m_speed; }
    void SetTurntable(bool enabled) { m_turntable = enabled; }
    bool Turntable() const { return m_turntable; }
    int ClipCount() const { return 2; }

    // 阶段 2A：8 职业展示台开关与三个调试触发
    bool M1Demo() const { return m_m1Demo; }
    void SetM1Demo(bool enabled);
    void GrantAllSp();
    void CycleModes();
    void ActivateAllSkills();

    glm::vec3 Center() const { return m_center; }
    glm::vec3 PlatformCenter() const { return m_platformCenter; }
    glm::vec3 PlatformSize() const { return m_platformSize; }
    const std::vector<Item>& Items() const { return m_items; }
    // 主战场按职业借用同一份只读资产（与 F10 展示场共用，显存只存一份）
    const Item* FindClassItem(td::TowerClass cls) const;
    const Item* FindDroneItem() const;
    const Item* FindArrowItem(td::SniperArrowKind kind) const;
    float Time() const { return m_time; }

    void Draw(const Shader& shader, const MaterialLibrary& materials, bool pbr) const;
    void DrawTransparent(const Shader& shader, const MaterialLibrary& materials, bool pbr) const;
    void DrawShadow(const Shader& depth, const MaterialLibrary& materials) const;
    void DrawUI();

private:
    std::vector<Item> m_items;
    glm::vec3 m_center{0.0F, 4.7F, 0.0F};
    glm::vec3 m_platformCenter{0.0F, 4.17F, 0.0F};
    glm::vec3 m_platformSize{8.4F, 0.16F, 6.2F};
    bool m_active = false;
    bool m_attack = false;
    bool m_turntable = false;
    bool m_m1Demo = false;
    int m_modeCycle = 0;
    float m_speed = 1.0F;
    float m_time = 0.0F;
    float m_yaw = 0.0F;
};
