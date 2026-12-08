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

struct PortalSettings {
    PortalRenderMode mode = PortalRenderMode::TruePerspective;
    bool obliqueClip = true;
    int resolution = 512; // 256 or 512
    int previewSlot = 0;  // 0..3
};

struct PortalVirtualCamera {
    glm::mat4 view{1.0F};
    glm::mat4 projection{1.0F};
    glm::vec3 eye{0.0F};
    bool valid = false;
};

class PortalRenderer : public IRenderModule {
public:
    const char* Name() const override { return "PortalRenderer"; }
    void OnResetHistory() override { m_slots = {}; m_resolution = 0; }

    static constexpr int kMaxSlots = 4; // 2 pairs x 2 ends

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

    void EnsureResolution(int resolution);
    void BeginSlot(int slot);
    void EndSlot() const;
    void DrawSurface(int slot, const glm::mat4& portalModel, const glm::vec3& color,
                     const glm::mat4& viewProj, const glm::mat4& unjitteredViewProj,
                     float animTime, const PortalSettings& settings) const;

    GLuint SlotColorTexture(int slot) const;
    GLuint PreviewTexture(int slot);
    int Resolution() const { return m_resolution; }

private:
    struct SlotTarget {
        explicit SlotTarget(int res);
        Texture2D color;
        Texture2D depth;
        Framebuffer framebuffer;
    };

    Shader m_surfaceShader;
    Shader m_previewShader;
    std::array<std::unique_ptr<SlotTarget>, kMaxSlots> m_slots;
    std::unique_ptr<Texture2D> m_previewColor;
    std::unique_ptr<Framebuffer> m_previewFbo;
    GLuint m_quadVao = 0;
    GLuint m_quadVbo = 0;
    GLuint m_fullscreenVao = 0;
    int m_resolution = 0;
};
