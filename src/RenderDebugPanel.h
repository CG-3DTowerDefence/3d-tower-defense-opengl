#pragma once
#include "CinematicCamera.h"
#include "GpuTimer.h"
#include "LevelJson.h"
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

    void SetSuppressed(bool hidden) { m_suppressed = hidden; }
    void SetEditorActive(bool active) { m_editorActive = active; }
    void Toggle() { m_visible = !m_visible; }
    void BeginFrame() const;
    bool CapturesMouse() const;
    bool CapturesKeyboard() const;
    bool WantsTextInput() const;
    bool ShowsPreviews() const { return m_visible && !m_suppressed && m_expanded; }
    void Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
              const ShadowMap& shadowMap, const SpotShadowAtlas& spotShadows, const PbrRenderer& pbr,
              int activeLights, int activeParticles, int activeDecals,
              const GpuDrivenStats& gpuStats, const HiZPyramid* hiz, const Vxgi& voxels, GLuint cloudShadow,
              int activeLtcLights, int vfxParticles, int vfxEffects, const CinematicCamera& cinematic,
              CinematicControls& cinematicControls, const std::vector<LevelFile>& levels, std::string_view activeKey,
              const char* activeName, std::optional<std::size_t>& requestedLevel, bool& editorToggle,
              PortalRenderer* portals = nullptr, const char* reloadError = nullptr, float errorOpacity = 0.0F);

private:
    bool m_visible = false;
    bool m_editorActive = false;
    bool m_suppressed = false;
    bool m_expanded = true;
    bool m_expertMode = false;
    bool m_layoutModeChanged = true;
    glm::vec2 m_lastDisplaySize{0.0F};
    int m_previewMode = 0;
    std::optional<AaMode> m_savedAaMode;
};
