#pragma once

#include "IRenderModule.h"

#include "LevelMap.h"
#include "RenderTargets.h"
#include "Shader.h"

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <array>
#include <filesystem>
#include <memory>

enum class PortalRenderMode : int {
    EnergyVortex = 0,
    TruePerspective = 1,
};

inline constexpr int kDefaultPortalOffscreenBudget = 8;

struct PortalSettings {
    PortalRenderMode mode = PortalRenderMode::TruePerspective;
    bool obliqueClip = true;
    // Refresh only camera-facing apertures (back sides reuse their last layer or the
    // energy-vortex fallback). Disable to restore full 360-degree flipped updates.
    bool cullBackface = true;
    int resolution = 512;         // 256 or 512
    int previewSlot = 0;          // 0..SlotCount()-1
    int offscreenBudget = kDefaultPortalOffscreenBudget; // nearest visible doors refreshed every frame
};

struct PortalVirtualCamera {
    glm::mat4 view{1.0F};
    glm::mat4 projection{1.0F};
    glm::vec3 eye{0.0F};
    bool valid = false;
};

// Offscreen portal views live in a single GL_TEXTURE_2D_ARRAY sized to the current
// level's door count (up to 8 pairs / 16 doors). One array layer per door keeps the
// per-door GPU cost identical to the original 4-slot implementation while letting a
// 0-door level own zero portal VRAM and an 8-pair level own 16 crisp layers.
class PortalRenderer : public IRenderModule {
public:
    const char* Name() const override { return "PortalRenderer"; }
    void OnResetHistory() override;
    void OnLevelRebuilt(const Game& game) override;

    static constexpr int kMaxSlots = kMaxPortalDoors; // 8 pairs x 2 ends
    static constexpr int kOffscreenBudget = kDefaultPortalOffscreenBudget;

    explicit PortalRenderer(const std::filesystem::path& shaderDir);
    ~PortalRenderer();
    PortalRenderer(const PortalRenderer&) = delete;
    PortalRenderer& operator=(const PortalRenderer&) = delete;

    static glm::mat4 PortalFrame(const MapGrid& grid, TileCoord cell, Facing facing);
    static PortalVirtualCamera ComputeVirtualCamera(const glm::mat4& mainView,
                                                    const glm::mat4& mainUnjitteredProj,
                                                    const glm::vec3& mainEye,
                                                    const glm::mat4& srcPortal,
                                                    const glm::mat4& dstPortal,
                                                    bool obliqueClip);

    // Allocates/reallocates exactly one array layer per door (0 doors releases every GPU object).
    void EnsureSlots(int doorCount, int resolution);
    int SlotCount() const { return m_slotCount; }
    int Resolution() const { return m_resolution; }
    bool SlotReady(int slot) const;
    void MarkSlotReady(int slot);

    bool BeginSlot(int slot);
    void EndSlot() const;
    void DrawSurface(int slot, const glm::mat4& portalModel, const glm::vec3& color,
                     const glm::mat4& viewProj, const glm::mat4& unjitteredViewProj,
                     float animTime, const PortalSettings& settings) const;

    GLuint SlotColorTexture(int slot) const;
    GLuint PreviewTexture(int slot);

private:
    void ReleaseSlots();

    Shader m_surfaceShader;
    Shader m_previewShader;
    GLuint m_colorArray = 0;
    GLuint m_depthArray = 0;
    GLuint m_fbo = 0;
    int m_slotCount = 0;
    int m_resolution = 0;
    std::array<bool, kMaxSlots> m_slotReady{};
    std::unique_ptr<Texture2D> m_previewColor;
    std::unique_ptr<Framebuffer> m_previewFbo;
    GLuint m_quadVao = 0;
    GLuint m_quadVbo = 0;
    GLuint m_fullscreenVao = 0;
};
