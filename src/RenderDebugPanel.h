#pragma once
#include "CinematicCamera.h"
#include "GpuTimer.h"
#include "LevelMap.h"
#include "RenderPipeline.h"

#include <optional>

struct GLFWwindow;
class HiZPyramid;
class PbrRenderer;
class PortalRenderer;
class SpotShadowAtlas;

class RenderDebugPanel {
public:
    explicit RenderDebugPanel(GLFWwindow* window);
    ~RenderDebugPanel();
    RenderDebugPanel(const RenderDebugPanel&) = delete;
    RenderDebugPanel& operator=(const RenderDebugPanel&) = delete;

    void Toggle() { m_visible = !m_visible; }
    void SetVisible(bool visible) { m_visible = visible; }
    void SetExpertMode(bool expert, int selectTab = -1) {
        if (m_expertMode != expert) {
            m_expertMode = expert;
            m_layoutModeChanged = true;
        }
        m_requestedTab = selectTab;
    }
    void SelectDebugViewByIndex(RenderSettings& settings, int index);
    void BeginFrame() const;
    bool CapturesMouse() const;
    bool CapturesKeyboard() const;
    bool ShowsPreviews() const { return m_visible && m_expanded; }
    void Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
              const ShadowMap& shadowMap, const SpotShadowAtlas& spotShadows, const PbrRenderer& pbr,
              int activeLights, int activeParticles, int activeDecals,
              const GpuDrivenStats& gpuStats, const HiZPyramid* hiz, const Vxgi& voxels, GLuint cloudShadow,
              int activeLtcLights, int vfxParticles, int vfxEffects, const CinematicCamera& cinematic,
              CinematicControls& cinematicControls, LevelId currentLevel, std::optional<LevelId>& requestedLevel,
              PortalRenderer* portals = nullptr);

private:
    bool m_visible = false;
    bool m_expanded = true;
    bool m_expertMode = false;
    bool m_layoutModeChanged = true;
    glm::vec2 m_lastDisplaySize{0.0F};
    int m_previewMode = 0;
    int m_requestedTab = -1;
    std::optional<AaMode> m_savedAaMode;
};
