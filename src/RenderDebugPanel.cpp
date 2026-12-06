#include "RenderDebugPanel.h"
#include "PbrRenderer.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <stdexcept>

namespace {

void DrawShadowPreview(const ShadowMap& shadowMap, bool renderedShadows, int& previewMode) {
    if (!renderedShadows) {
        ImGui::TextDisabled("Shadow depth not rendered");
        return;
    }
    ImGui::Text("Shadow depth map (%d x %d per layer)", ShadowMap::kResolution, ShadowMap::kResolution);
    if (shadowMap.PassCount() == 1) {
        const float side = std::min(185.0F, ImGui::GetContentRegionAvail().x);
        ImGui::Image(static_cast<ImTextureID>(shadowMap.DepthTexture()), {side, side}, {0, 1}, {1, 0});
        return;
    }

    ImGui::Combo("Layers", &previewMode, "All (2x2)\0Layer 0\0Layer 1\0Layer 2\0Layer 3\0");
    const float width = ImGui::GetContentRegionAvail().x;
    const auto drawLayer = [&](int layer, float side) {
        ImGui::BeginGroup();
        ImGui::Text("Layer %d   %.1f units", layer, shadowMap.CascadeSplits()[layer]);
        ImGui::Image(static_cast<ImTextureID>(shadowMap.CascadePreview(layer)), {side, side}, {0, 1}, {1, 0});
        ImGui::EndGroup();
    };
    if (previewMode == 0) {
        const float side = std::min(142.0F, (width - ImGui::GetStyle().ItemSpacing.x) * 0.5F);
        for (int layer = 0; layer < kCascadeCount; ++layer) {
            if (layer % 2 != 0) {
                ImGui::SameLine();
            }
            drawLayer(layer, side);
        }
    } else {
        drawLayer(previewMode - 1, std::min(208.0F, width));
    }
}

void DrawShadowControls(ShadowSettings& settings, const ShadowMap& shadowMap, int& previewMode) {
    if (!ImGui::CollapsingHeader("Shadows (Step 2B)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 144.0F));
    const bool renderedShadows = settings.enabled;
    ImGui::Checkbox("Enable Shadows", &settings.enabled);
    int mode = settings.cascaded ? 1 : 0;
    if (ImGui::Combo("Shadow Mode", &mode, "Single (2A)\0CSM (4 Cascades)\0")) {
        settings.cascaded = mode == 1;
    }

    if (ImGui::BeginTabBar("Shadow debug tabs")) {
        if (ImGui::BeginTabItem("Light & Filter")) {
            ImGui::SliderFloat("Light Azimuth", &settings.azimuth, -180.0F, 180.0F, "%.1f deg",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Light Elevation", &settings.elevation, 10.0F, 85.0F, "%.1f deg",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Bias", &settings.bias, 0.0F, 0.003F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Slope Bias", &settings.slopeBias, 0.0F, 0.006F, "%.5f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Combo("Filter Mode", &settings.pcfMode, "Hard\0PCF 3x3\0PCF 5x5\0PCSS\0");
            if (settings.pcfMode == 3) {
                ImGui::SliderFloat("Light Size", &settings.lightSize, 0.005F, 0.30F, "%.3f",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("Max Filter Radius", &settings.maxFilterRadius, 0.04F, 1.20F, "%.2f units",
                                   ImGuiSliderFlags_AlwaysClamp);
            } else if (settings.pcfMode != 0) {
                if (settings.cascaded) {
                    ImGui::SliderFloat("PCF Radius", &settings.worldPcfRadius, 0.002F, 0.10F, "%.3f units",
                                       ImGuiSliderFlags_AlwaysClamp);
                } else {
                    ImGui::SliderFloat("PCF Radius", &settings.pcfRadius, 0.25F, 4.0F, "%.2f texels",
                                       ImGuiSliderFlags_AlwaysClamp);
                }
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Cascades")) {
            ImGui::BeginDisabled(!settings.cascaded);
            auto& cascades = settings.cascades;
            ImGui::SliderFloat("Cascade Lambda", &cascades.lambda, 0.0F, 1.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Shadow Max Distance", &cascades.maxDistance, 12.0F, 64.0F, "%.1f units",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Stabilize (Sphere + Texel Snap)", &cascades.stabilize);
            ImGui::Checkbox("Cascade Blend", &cascades.blend);
            ImGui::Checkbox("Visualize Cascades", &cascades.visualize);
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Depth Preview")) {
            DrawShadowPreview(shadowMap, renderedShadows, previewMode);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopItemWidth();
}

void DrawPbrControls(PbrSettings& settings, const IblEnvironment& ibl) {
    if (!ImGui::CollapsingHeader("PBR & IBL (Step 3)")) {
        return;
    }
    ImGui::PushItemWidth(std::max(95.0F, ImGui::GetContentRegionAvail().x - 158.0F));
    int shading = settings.enabled ? 1 : 0;
    if (ImGui::Combo("Shading Mode", &shading, "Legacy\0PBR\0")) {
        settings.enabled = shading == 1;
    }
    ImGui::Checkbox("Enable IBL Diffuse", &settings.diffuse);
    ImGui::Checkbox("Enable IBL Specular", &settings.specular);
    ImGui::Checkbox("Show Skybox", &settings.skybox);
    ImGui::Checkbox("Show PBR Calibration Spheres", &settings.calibration);
    ImGui::SliderFloat("Sun Intensity", &settings.sunIntensity, 0.0F, 8.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("IBL Intensity", &settings.iblIntensity, 0.0F, 3.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Normal Map Strength", &settings.normalStrength, 0.0F, 2.0F, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Combo("Debug View", &settings.debugView,
                 "Final Lit\0Albedo\0World Normal\0Metallic\0Roughness\0AO\0Emissive\0");
    ImGui::Text("Environment source: %s", ibl.ExternalHdr() ? "HDR file" : "Procedural HDR sky");
    if (const auto elapsed = ibl.PrecomputeMilliseconds()) {
        ImGui::Text("Startup IBL GPU time: %.1f ms", *elapsed);
    } else {
        ImGui::TextDisabled("Waiting for IBL GPU timestamp...");
    }
    ImGui::TextUnformatted("BRDF integration LUT (R/G)");
    ImGui::Image(static_cast<ImTextureID>(ibl.BrdfTexture()), {136, 136}, {0, 1}, {1, 0});
    ImGui::PopItemWidth();
}

void DrawCalibrationWindow(GLuint texture) {
    ImGui::SetNextWindowPos({410, 66}, ImGuiCond_FirstUseEver);
    const float initialSide = std::min(520.0F, ImGui::GetIO().DisplaySize.y * 0.70F);
    ImGui::SetNextWindowSize({initialSide, initialSide}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("PBR Calibration Spheres")) {
        ImGui::TextUnformatted("Roughness 0.05 (left) to 1.0 (right)");
        ImGui::TextUnformatted("Metallic 0.0 (bottom) to 1.0 (top)");
        const auto available = ImGui::GetContentRegionAvail();
        const float side = std::max(1.0F, std::min(available.x, available.y));
        ImGui::Image(static_cast<ImTextureID>(texture), {side, side}, {0, 1}, {1, 0});
    }
    ImGui::End();
}

} // namespace

RenderDebugPanel::RenderDebugPanel(GLFWwindow* window) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (!ImGui_ImplGlfw_InitForOpenGL(window, true)) {
        ImGui::DestroyContext();
        throw std::runtime_error("Could not initialize the Dear ImGui GLFW backend.");
    }
    if (!ImGui_ImplOpenGL3_Init("#version 450 core")) {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        throw std::runtime_error("Could not initialize the Dear ImGui OpenGL backend.");
    }
}

RenderDebugPanel::~RenderDebugPanel() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void RenderDebugPanel::BeginFrame() const {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

bool RenderDebugPanel::CapturesMouse() const {
    return m_visible && ImGui::GetIO().WantCaptureMouse;
}

bool RenderDebugPanel::CapturesKeyboard() const {
    return m_visible && ImGui::GetIO().WantCaptureKeyboard;
}

void RenderDebugPanel::Draw(RenderSettings& settings, const RenderPipeline& pipeline, const GpuTimer& timer,
                            const ShadowMap& shadowMap, const PbrRenderer& pbr) {
    if (m_visible) {
        const float maxHeight = std::clamp(ImGui::GetIO().DisplaySize.y - 72.0F, 160.0F, 700.0F);
        ImGui::SetNextWindowPos({12, 60}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize({376, std::min(432.0F, maxHeight)}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints({270, 160}, {900, maxHeight});
        m_expanded = ImGui::Begin("Rendering Debug (F1)");
        if (m_expanded) {
            const bool renderedOffscreen = settings.offscreen;
            ImGui::Checkbox("Use Offscreen HDR", &settings.offscreen);
            ImGui::BeginDisabled(!settings.offscreen);
            int toneMapping = settings.aces ? 1 : 0;
            if (ImGui::Combo("Tone Mapping", &toneMapping, "None\0ACES Filmic\0")) {
                settings.aces = toneMapping == 1;
            }
            ImGui::SliderFloat("Exposure", &settings.exposure, 0.10F, 4.0F, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            ImGui::Checkbox("Wireframe (opaque)", &settings.wireframe);
            DrawShadowControls(settings.shadows, shadowMap, m_previewMode);
            DrawPbrControls(settings.pbr, pbr.Ibl());

            ImGui::SeparatorText("Buffers");
            const glm::ivec2 extent = pipeline.Size();
            if (renderedOffscreen && pipeline.ColorTexture() && pipeline.DepthPreviewTexture()) {
                ImGui::Text("%d x %d framebuffer pixels", extent.x, extent.y);
                const float available = 0.5F * (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x);
                const float aspect = static_cast<float>(extent.x) / extent.y;
                const float width = std::clamp(155.0F * aspect, 1.0F, std::max(1.0F, available));
                const ImVec2 size{width, width / aspect};
                ImGui::BeginGroup();
                ImGui::TextUnformatted("Color (linear HDR)");
                ImGui::Image(static_cast<ImTextureID>(pipeline.ColorTexture()), size, {0, 1}, {1, 0});
                ImGui::EndGroup();
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::TextUnformatted("Depth (linear distance)");
                ImGui::Image(static_cast<ImTextureID>(pipeline.DepthPreviewTexture()), size, {0, 1}, {1, 0});
                ImGui::EndGroup();
            } else {
                ImGui::TextDisabled(renderedOffscreen ? "Waiting for offscreen buffers..." : "Direct mode");
            }

            ImGui::SeparatorText("GPU timing");
            ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
            if (const auto& sample = timer.Latest()) {
                ImGui::SameLine();
                if (sample->shadowLayers > 0) {
                    ImGui::Text("ShadowPass %.3f ms (%d layer%s)", sample->shadow, sample->shadowLayers,
                                sample->shadowLayers == 1 ? "" : "s");
                } else {
                    ImGui::TextDisabled("ShadowPass off");
                }
                ImGui::Text("Opaque %.3f ms    Transparent %.3f ms", sample->opaque, sample->transparent);
                if (sample->offscreen) {
                    ImGui::Text("Present %.3f ms    Overlay/HUD %.3f ms", sample->present, sample->overlay);
                } else {
                    ImGui::Text("Present n/a    Overlay/HUD %.3f ms", sample->overlay);
                }
                ImGui::Text("Total GPU %.3f ms", sample->total);
            } else {
                ImGui::TextDisabled("Waiting for GPU timestamps...");
            }
        }
        ImGui::End();
        if (m_expanded && settings.pbr.calibration && pbr.CalibrationTexture() != 0) {
            DrawCalibrationWindow(pbr.CalibrationTexture());
        }
    }
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
