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

    void SetSuppressed(bool hidden) {
        m_suppressed = hidden;
        ResetPhotoControls();
    }
    void ResetPhotoControls() {
        m_photoView = -1;
        m_photoEnhanced.reset();
    }
    // Apply transient overrides to a frame copy only. The label belongs in the window title.
    const char* ApplyPhotoControls(RenderSettings& frame, bool hasWater);
    void SetEditorActive(bool active) { m_editorActive = active; }
    void SetPlaytestActive(bool active) { m_playtestActive = active; }
    void Toggle() { m_visible = !m_visible; }
    void BeginFrame();
    void EndFrame();
    bool CapturesMouse() const;
    bool CapturesKeyboard() const;
    bool WantsTextInput() const;
    bool ShowsPreviews() const { return m_visible && !m_suppressed && m_expanded; }
    bool ShowsOrientationGizmo() const { return m_showOrientationGizmo; }
    void Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
              const ShadowMap& shadowMap, const SpotShadowAtlas& spotShadows, const PbrRenderer& pbr,
              int activeLights, int activeParticles, int activeDecals,
              const GpuDrivenStats& gpuStats, const HiZPyramid* hiz, const Vxgi& voxels, GLuint cloudShadow,
              int activeLtcLights, int vfxParticles, int vfxEffects, const CinematicCamera& cinematic,
              CinematicControls& cinematicControls, const std::vector<LevelFile>& levels, std::string_view activeKey,
              const char* activeName, std::optional<std::size_t>& requestedLevel, bool& editorToggle,
              PortalRenderer* portals = nullptr, const char* reloadError = nullptr, float errorOpacity = 0.0F,
              const glm::mat4* cameraView = nullptr, float gizmoLeftOffset = 0.0F,
              bool* returnToEditor = nullptr, const char* toastText = nullptr,
              float toastOpacity = 0.0F, bool toastIsError = false, float editorGizmoBottomMargin = 22.0F);

private:
    GLFWwindow* m_window = nullptr;
    bool m_visible = false;
    bool m_editorActive = false;
    bool m_playtestActive = false;
    bool m_suppressed = false;
    bool m_expanded = true;
    bool m_expertMode = false;
    bool m_showOrientationGizmo = false;
    bool m_layoutModeChanged = true;
    bool m_compactTheme = false;
    int m_uiScaleIndex = 1; // 0:90%, 1:100%, 2:115%, 3:130%
    glm::vec2 m_lastDisplaySize{0.0F};
    int m_previewMode = 0;
    std::optional<AaMode> m_savedAaMode;
    std::size_t m_photoEffect = 0;
    int m_photoView = -1; // Follow the original F1 view until a shortcut is used.
    std::optional<bool> m_photoEnhanced;
};
